import Foundation
import SQLite3

/// Antigravity 2.0 桌面端 & CLI 本地对话数据库只读 Token 解析器。
/// 扫描目录：
/// - 桌面端：`~/.gemini/antigravity/conversations/*.db`（首选，支持 `GEMINI_CLI_HOME` 覆盖 `~/.gemini`）
/// - CLI 端：`~/.gemini/antigravity-cli/conversations/*.db`
///
/// 安全保证：
/// - 仅使用 `SQLITE_OPEN_READONLY` 只读打开；对于 macOS 上干净关闭后缺失 `-wal`/`-shm` 的 WAL 数据库，
///   在确认无 `-wal` 文件的前提下使用 `immutable=1` 只读打开，绝不修改原文件、绝不生成 sidecar。
/// - 纯 Swift 最小 Protobuf wire-format 解码（零第三方依赖），解析 `steps.metadata` 与 `gen_metadata.data`
///   并按 `response_id`/`message_id` 去重，确保每个生成轮次只统计一次。
final class AntigravityLocalHistory {

    private let fileManager = FileManager.default
    private let maxFilesPerRoot = 400
    private let maxRowsPerTable = 10_000

    private enum Origin {
        case desktop
        case cli
    }

    private struct UsageEvent {
        var timestamp: Date
        var timestampRank: Int
        var model: String
        var inputTokens: UInt64
        var outputTokens: UInt64
        var thinkingTokens: UInt64
        var cacheReadTokens: UInt64
        var cacheCreationTokens: UInt64
        var identityKeys: [String]
    }

    var geminiHomeURL: URL {
        if let env = ProcessInfo.processInfo.environment["GEMINI_CLI_HOME"], !env.isEmpty {
            return URL(fileURLWithPath: (env as NSString).expandingTildeInPath, isDirectory: true)
        }
        return URL(fileURLWithPath: NSHomeDirectory(), isDirectory: true)
            .appendingPathComponent(".gemini", isDirectory: true)
    }

    var desktopConversationsDir: URL {
        geminiHomeURL.appendingPathComponent("antigravity/conversations", isDirectory: true)
    }

    var cliConversationsDir: URL {
        geminiHomeURL.appendingPathComponent("antigravity-cli/conversations", isDirectory: true)
    }

    func scan(now: Date = Date()) -> AntigravityLocalHistorySnapshot {
        let cal = Calendar.current
        let startOfToday = cal.startOfDay(for: now)
        let sevenDaysAgo = now.addingTimeInterval(-7 * 86400)

        let desktopResult = scanRoot(desktopConversationsDir, origin: .desktop)
        let cliResult = scanRoot(cliConversationsDir, origin: .cli)

        var desktopToday = AntigravityTokenTotals()
        var desktop7d = AntigravityTokenTotals()
        var desktopAll = AntigravityTokenTotals()
        var desktopModels7d: [String: AntigravityTokenTotals] = [:]
        var desktopModelsAll: [String: AntigravityTokenTotals] = [:]

        for ev in desktopResult.events {
            let t = totalsFromEvent(ev)
            desktopAll.add(t)
            desktopModelsAll[ev.model, default: AntigravityTokenTotals()].add(t)
            if ev.timestamp >= sevenDaysAgo {
                desktop7d.add(t)
                desktopModels7d[ev.model, default: AntigravityTokenTotals()].add(t)
            }
            if ev.timestamp >= startOfToday {
                desktopToday.add(t)
            }
        }

        var cliToday = AntigravityTokenTotals()
        var cli7d = AntigravityTokenTotals()
        var cliAll = AntigravityTokenTotals()
        var allModels7d = desktopModels7d
        var allModelsAll = desktopModelsAll

        for ev in cliResult.events {
            let t = totalsFromEvent(ev)
            cliAll.add(t)
            allModelsAll[ev.model, default: AntigravityTokenTotals()].add(t)
            if ev.timestamp >= sevenDaysAgo {
                cli7d.add(t)
                allModels7d[ev.model, default: AntigravityTokenTotals()].add(t)
            }
            if ev.timestamp >= startOfToday {
                cliToday.add(t)
            }
        }

        return AntigravityLocalHistorySnapshot(
            desktopSessionCount: desktopResult.dbCount,
            cliSessionCount: cliResult.dbCount,
            desktopToday: desktopToday,
            desktopLast7Days: desktop7d,
            desktopAllTime: desktopAll,
            cliToday: cliToday,
            cliLast7Days: cli7d,
            cliAllTime: cliAll,
            topModelsDesktop7Days: sortedTopModels(desktopModels7d),
            topModelsAll7Days: sortedTopModels(allModels7d),
            topModelsDesktopAllTime: sortedTopModels(desktopModelsAll),
            topModelsAllAllTime: sortedTopModels(allModelsAll),
            scannedAt: now
        )
    }

    private func totalsFromEvent(_ ev: UsageEvent) -> AntigravityTokenTotals {
        AntigravityTokenTotals(
            inputTokens: ev.inputTokens,
            outputTokens: ev.outputTokens,
            thinkingTokens: ev.thinkingTokens,
            cacheReadTokens: ev.cacheReadTokens,
            cacheCreationTokens: ev.cacheCreationTokens,
            turns: 1
        )
    }

    private func sortedTopModels(_ map: [String: AntigravityTokenTotals]) -> [AntigravityModelTokenRow] {
        map.map { AntigravityModelTokenRow(model: $0.key, totals: $0.value) }
            .sorted { $0.totals.totalTokens > $1.totals.totalTokens }
            .prefix(8)
            .map { $0 }
    }

    // MARK: - 目录扫描

    private func scanRoot(_ dir: URL, origin: Origin) -> (dbCount: Int, events: [UsageEvent]) {
        guard let entries = try? fileManager.contentsOfDirectory(
            at: dir,
            includingPropertiesForKeys: [.contentModificationDateKey, .isRegularFileKey],
            options: [.skipsHiddenFiles]
        ) else {
            return (0, [])
        }

        // 按修改时间倒序，优先扫描最新会话
        let dbFiles = entries
            .filter { $0.pathExtension.lowercased() == "db" }
            .sorted { lhs, rhs in
                let d1 = (try? lhs.resourceValues(forKeys: [.contentModificationDateKey]).contentModificationDate) ?? .distantPast
                let d2 = (try? rhs.resourceValues(forKeys: [.contentModificationDateKey]).contentModificationDate) ?? .distantPast
                return d1 > d2
            }
            .prefix(maxFilesPerRoot)

        var validDBCount = 0
        var allEvents: [UsageEvent] = []
        for url in dbFiles {
            if let parsed = parseDatabase(at: url) {
                validDBCount += 1
                allEvents.append(contentsOf: parsed)
            }
        }
        return (validDBCount, allEvents)
    }

    // MARK: - SQLite 只读打开（兼容无 sidecar 的 WAL 库）

    private func openReadOnlySQLite(at url: URL) -> OpaquePointer? {
        var db: OpaquePointer?
        if sqlite3_open_v2(url.path, &db, SQLITE_OPEN_READONLY, nil) == SQLITE_OK, let opened = db {
            sqlite3_busy_timeout(opened, 500)
            if verifyReadable(opened) {
                return opened
            }
            sqlite3_close(opened)
            db = nil
        } else if let opened = db {
            sqlite3_close(opened)
            db = nil
        }

        // 仅在不存在 -wal 文件时，回退到 immutable=1 只读模式（干净关闭的 WAL 数据库）
        let walPath = url.path + "-wal"
        guard !fileManager.fileExists(atPath: walPath) else { return nil }

        var allowed = CharacterSet.urlPathAllowed
        allowed.remove(charactersIn: "?#&")
        guard let encoded = url.path.addingPercentEncoding(withAllowedCharacters: allowed) else {
            return nil
        }
        let uri = "file:\(encoded)?immutable=1"
        if sqlite3_open_v2(uri, &db, SQLITE_OPEN_READONLY | SQLITE_OPEN_URI, nil) == SQLITE_OK, let opened = db {
            if verifyReadable(opened) {
                return opened
            }
            sqlite3_close(opened)
        }
        return nil
    }

    private func verifyReadable(_ db: OpaquePointer) -> Bool {
        var stmt: OpaquePointer?
        defer { sqlite3_finalize(stmt) }
        guard sqlite3_prepare_v2(db, "SELECT 1 FROM sqlite_master LIMIT 1", -1, &stmt, nil) == SQLITE_OK else {
            return false
        }
        let step = sqlite3_step(stmt)
        return step == SQLITE_ROW || step == SQLITE_DONE
    }

    private func tableExists(_ db: OpaquePointer, name: String) -> Bool {
        var stmt: OpaquePointer?
        defer { sqlite3_finalize(stmt) }
        guard sqlite3_prepare_v2(db, "SELECT 1 FROM sqlite_master WHERE type = 'table' AND name = ? LIMIT 1", -1, &stmt, nil) == SQLITE_OK else {
            return false
        }
        sqlite3_bind_text(stmt, 1, name, -1, unsafeBitCast(-1, to: sqlite3_destructor_type.self))
        return sqlite3_step(stmt) == SQLITE_ROW
    }

    // MARK: - 单库解析

    private func parseDatabase(at url: URL) -> [UsageEvent]? {
        guard let db = openReadOnlySQLite(at: url) else { return nil }
        defer { sqlite3_close(db) }

        // 只处理包含 gen_metadata 表的对话库（跳过 conversation_summaries.db 等无关库）
        guard tableExists(db, name: "gen_metadata") else { return nil }

        let fallbackDate = (try? url.resourceValues(forKeys: [.contentModificationDateKey]).contentModificationDate) ?? Date()
        let trajectoryDate = readTrajectoryTimestamp(db)

        // 先扫描 gen_metadata 获取权威模型显示名（如 "Gemini 4 Neon (XHigh)"）及用量
        let genRows = readGenMetadataRows(db)
        let defaultModel = genRows.last(where: { $0.model != nil })?.model

        var mergedEvents: [UsageEvent] = []
        var identityToIndex: [String: Int] = [:]

        func upsert(
            usage: ParsedModelUsage,
            model: String?,
            timestamp: Date?,
            timestampRank: Int
        ) {
            guard usage.hasTokens else { return }
            let effOutput = max(usage.totalOutputTokens, usage.visibleOutputTokens &+ usage.reasoningTokens)
            let resolvedModel = model
                ?? usage.modelId.map(Self.modelNameFromId)
                ?? defaultModel
                ?? "Gemini"
            let resolvedDate = timestamp ?? trajectoryDate ?? fallbackDate
            let resolvedRank = timestamp != nil ? timestampRank : (trajectoryDate != nil ? 1 : 0)
            let keys = usage.identityKeys

            // 命中已有轮次 ID：合并取最大值与更高精度时间戳，避免 steps + gen_metadata 重复统计
            for key in keys {
                if let idx = identityToIndex[key] {
                    mergedEvents[idx].inputTokens = max(mergedEvents[idx].inputTokens, usage.inputTokens)
                    mergedEvents[idx].outputTokens = max(mergedEvents[idx].outputTokens, effOutput)
                    mergedEvents[idx].thinkingTokens = max(mergedEvents[idx].thinkingTokens, usage.reasoningTokens)
                    mergedEvents[idx].cacheReadTokens = max(mergedEvents[idx].cacheReadTokens, usage.cacheReadTokens)
                    mergedEvents[idx].cacheCreationTokens = max(mergedEvents[idx].cacheCreationTokens, usage.cacheCreationTokens)
                    if resolvedRank > mergedEvents[idx].timestampRank {
                        mergedEvents[idx].timestamp = resolvedDate
                        mergedEvents[idx].timestampRank = resolvedRank
                    }
                    // 优先保留更人类可读的模型名（如含空格和括号的 "Gemini 4 Neon (XHigh)"）
                    if Self.isPreferredModelName(resolvedModel, over: mergedEvents[idx].model) {
                        mergedEvents[idx].model = resolvedModel
                    }
                    for k in keys { identityToIndex[k] = idx }
                    return
                }
            }

            let ev = UsageEvent(
                timestamp: resolvedDate,
                timestampRank: resolvedRank,
                model: resolvedModel,
                inputTokens: usage.inputTokens,
                outputTokens: effOutput,
                thinkingTokens: usage.reasoningTokens,
                cacheReadTokens: usage.cacheReadTokens,
                cacheCreationTokens: usage.cacheCreationTokens,
                identityKeys: keys
            )
            let newIdx = mergedEvents.count
            mergedEvents.append(ev)
            for k in keys { identityToIndex[k] = newIdx }
        }

        // 1) steps.metadata：提供准确的每步时间戳与用量
        if tableExists(db, name: "steps") {
            let stepRows = readStepRows(db)
            for row in stepRows {
                let model = row.model ?? row.modelId.map(Self.modelNameFromId)
                if let u = row.usage {
                    upsert(usage: u, model: model, timestamp: row.timestamp, timestampRank: 3)
                }
                for retry in row.retryUsages {
                    upsert(usage: retry, model: model, timestamp: row.timestamp, timestampRank: 3)
                }
            }
        }

        // 2) gen_metadata.data：补充精准模型显示名与未出现在 steps 中的生成记录
        var activeModel: String?
        for row in genRows {
            let rowModel = row.model ?? row.modelId.map(Self.modelNameFromId)
            if let rowModel { activeModel = rowModel }
            let model = activeModel
            if let u = row.usage {
                upsert(usage: u, model: model, timestamp: row.timestamp, timestampRank: 3)
            }
            for retry in row.retryUsages {
                upsert(usage: retry, model: model, timestamp: row.timestamp, timestampRank: 3)
            }
        }

        return mergedEvents
    }

    private static func isPreferredModelName(_ candidate: String, over existing: String) -> Bool {
        if existing == "Gemini" || existing.hasPrefix("model_placeholder_") || existing.hasPrefix("antigravity-model-") {
            return !candidate.hasPrefix("model_placeholder_") && !candidate.hasPrefix("antigravity-model-")
        }
        // 带括号档位的人类可读名（例如 "Gemini 4 Neon (XHigh)"）优先于短 ID
        if candidate.contains(" ") && !existing.contains(" ") {
            return true
        }
        return false
    }

    // MARK: - SQL 查询

    private func readTrajectoryTimestamp(_ db: OpaquePointer) -> Date? {
        guard tableExists(db, name: "trajectory_metadata_blob") else { return nil }
        var stmt: OpaquePointer?
        defer { sqlite3_finalize(stmt) }
        guard sqlite3_prepare_v2(db, "SELECT data FROM trajectory_metadata_blob ORDER BY rowid ASC LIMIT 1", -1, &stmt, nil) == SQLITE_OK else {
            return nil
        }
        guard sqlite3_step(stmt) == SQLITE_ROW, let blob = readBlob(stmt, column: 0) else { return nil }
        let fields = ProtoWire.decode(blob)
        guard let tsBytes = ProtoWire.firstBytes(fields, number: 2) else { return nil }
        return ProtoWire.parseTimestamp(tsBytes)
    }

    private struct ParsedGenRow {
        let model: String?
        let modelId: UInt64?
        let timestamp: Date?
        let usage: ParsedModelUsage?
        let retryUsages: [ParsedModelUsage]
    }

    private func readGenMetadataRows(_ db: OpaquePointer) -> [ParsedGenRow] {
        var stmt: OpaquePointer?
        defer { sqlite3_finalize(stmt) }
        guard sqlite3_prepare_v2(db, "SELECT data FROM gen_metadata ORDER BY idx ASC LIMIT ?", -1, &stmt, nil) == SQLITE_OK else {
            return []
        }
        sqlite3_bind_int(stmt, 1, Int32(maxRowsPerTable))

        var rows: [ParsedGenRow] = []
        while sqlite3_step(stmt) == SQLITE_ROW {
            guard let blob = readBlob(stmt, column: 0) else { continue }
            let root = ProtoWire.decode(blob)
            guard let chatModel = ProtoWire.firstBytes(root, number: 1) else { continue }
            let cm = ProtoWire.decode(chatModel)

            let usage = ProtoWire.firstBytes(cm, number: 4).map(ParsedModelUsage.decode)
            let retries = ProtoWire.allBytes(cm, number: 17).compactMap { retryBlob -> ParsedModelUsage? in
                let rf = ProtoWire.decode(retryBlob)
                return ProtoWire.firstBytes(rf, number: 2).map(ParsedModelUsage.decode)
            }
            var ts: Date?
            if let genInfo = ProtoWire.firstBytes(cm, number: 9) {
                let gif = ProtoWire.decode(genInfo)
                if let tsBytes = ProtoWire.firstBytes(gif, number: 4) {
                    ts = ProtoWire.parseTimestamp(tsBytes)
                }
            }
            // #21 是官方显示名（如 "Gemini 4 Neon (XHigh)"），#19 是机器 ID
            let model = ProtoWire.lastText(cm, number: 21) ?? ProtoWire.lastText(cm, number: 19)
            let modelId = ProtoWire.lastVarint(cm, number: 3).flatMap { $0 == 0 ? nil : $0 }

            rows.append(ParsedGenRow(
                model: model,
                modelId: modelId,
                timestamp: ts,
                usage: usage,
                retryUsages: retries
            ))
        }
        return rows
    }

    private struct ParsedStepRow {
        let model: String?
        let modelId: UInt64?
        let timestamp: Date?
        let usage: ParsedModelUsage?
        let retryUsages: [ParsedModelUsage]
    }

    private func readStepRows(_ db: OpaquePointer) -> [ParsedStepRow] {
        var stmt: OpaquePointer?
        defer { sqlite3_finalize(stmt) }
        guard sqlite3_prepare_v2(db, "SELECT metadata FROM steps WHERE metadata IS NOT NULL ORDER BY idx ASC LIMIT ?", -1, &stmt, nil) == SQLITE_OK else {
            return []
        }
        sqlite3_bind_int(stmt, 1, Int32(maxRowsPerTable))

        var rows: [ParsedStepRow] = []
        while sqlite3_step(stmt) == SQLITE_ROW {
            guard let blob = readBlob(stmt, column: 0) else { continue }
            let fs = ProtoWire.decode(blob)
            let usage = ProtoWire.firstBytes(fs, number: 9).map(ParsedModelUsage.decode)
            let retries = ProtoWire.allBytes(fs, number: 28).compactMap { retryBlob -> ParsedModelUsage? in
                let rf = ProtoWire.decode(retryBlob)
                return ProtoWire.firstBytes(rf, number: 2).map(ParsedModelUsage.decode)
            }
            guard usage != nil || !retries.isEmpty else { continue }

            var model: String?
            var modelId: UInt64?
            if let modelInfo = ProtoWire.firstBytes(fs, number: 24) {
                let mif = ProtoWire.decode(modelInfo)
                model = ProtoWire.lastText(mif, number: 12) ?? ProtoWire.lastText(mif, number: 8)
                modelId = ProtoWire.lastVarint(mif, number: 1).flatMap { $0 == 0 ? nil : $0 }
            }
            let tsBytes = ProtoWire.firstBytes(fs, number: 8) ?? ProtoWire.firstBytes(fs, number: 1)
            let ts = tsBytes.flatMap(ProtoWire.parseTimestamp)

            rows.append(ParsedStepRow(
                model: model,
                modelId: modelId,
                timestamp: ts,
                usage: usage,
                retryUsages: retries
            ))
        }
        return rows
    }

    private func readBlob(_ stmt: OpaquePointer?, column: Int32) -> Data? {
        guard let ptr = sqlite3_column_blob(stmt, column) else { return nil }
        let len = Int(sqlite3_column_bytes(stmt, column))
        guard len > 0, len <= 16_777_216 else { return nil }
        return Data(bytes: ptr, count: len)
    }

    // MARK: - ModelUsage Protobuf 结构

    private struct ParsedModelUsage {
        let modelId: UInt64?
        let inputTokens: UInt64
        let totalOutputTokens: UInt64
        let cacheCreationTokens: UInt64
        let cacheReadTokens: UInt64
        let reasoningTokens: UInt64
        let visibleOutputTokens: UInt64
        let messageId: String?
        let responseId: String?
        let providerMessageId: String?

        var hasTokens: Bool {
            inputTokens > 0 || totalOutputTokens > 0 || cacheCreationTokens > 0
                || cacheReadTokens > 0 || reasoningTokens > 0 || visibleOutputTokens > 0
        }

        var identityKeys: [String] {
            var keys: [String] = []
            if let r = responseId, !r.isEmpty { keys.append("resp:\(r)") }
            if let p = providerMessageId, !p.isEmpty { keys.append("prov:\(p)") }
            if let m = messageId, !m.isEmpty { keys.append("msg:\(m)") }
            return keys
        }

        static func decode(_ blob: Data) -> ParsedModelUsage {
            let fs = ProtoWire.decode(blob)
            return ParsedModelUsage(
                modelId: ProtoWire.lastVarint(fs, number: 1).flatMap { $0 == 0 ? nil : $0 },
                inputTokens: ProtoWire.lastVarint(fs, number: 2) ?? 0,
                totalOutputTokens: ProtoWire.lastVarint(fs, number: 3) ?? 0,
                cacheCreationTokens: ProtoWire.lastVarint(fs, number: 4) ?? 0,
                cacheReadTokens: ProtoWire.lastVarint(fs, number: 5) ?? 0,
                reasoningTokens: ProtoWire.lastVarint(fs, number: 9) ?? 0,
                visibleOutputTokens: ProtoWire.lastVarint(fs, number: 10) ?? 0,
                messageId: ProtoWire.lastText(fs, number: 7),
                responseId: ProtoWire.lastText(fs, number: 11),
                providerMessageId: ProtoWire.lastText(fs, number: 12)
            )
        }
    }

    private static func modelNameFromId(_ id: UInt64) -> String {
        switch id {
        case 246: return "Gemini 2.5 Pro"
        case 312: return "Gemini 2.5 Flash"
        case 313, 329: return "Gemini 2.5 Flash Thinking"
        case 330: return "Gemini 2.5 Flash Lite"
        case 281, 282: return "Claude 4 Sonnet"
        case 290, 291: return "Claude 4 Opus"
        case 333, 334: return "Claude 4.5 Sonnet"
        case 340, 341: return "Claude 4.5 Haiku"
        case 342: return "GPT-OSS 120B (Medium)"
        case 1318: return "Gemini 3.8 Flash (High)"
        case 1319: return "Gemini 3.8 Flash (Medium)"
        case 1320: return "Gemini 3.8 Flash (Low)"
        case 1298: return "Gemini 3.7 Flash (High)"
        case 1299: return "Gemini 3.7 Flash (Medium)"
        case 1300: return "Gemini 3.7 Flash (Low)"
        case 1071: return "Gemini 3.6 Flash (High)"
        case 1072: return "Gemini 3.6 Flash (Medium)"
        case 1073: return "Gemini 3.6 Flash (Low)"
        default:
            return id >= 1000 ? "model_placeholder_m\(id - 1000)" : "antigravity-model-\(id)"
        }
    }
}

// MARK: - 极简零依赖 Protobuf Wire-Format 解码器

private enum ProtoWire {
    enum Value {
        case varint(UInt64)
        case bytes(Data)
        case fixed
    }

    struct Field {
        let number: UInt32
        let value: Value
    }

    static func decode(_ data: Data) -> [Field] {
        var fields: [Field] = []
        var offset = data.startIndex
        let end = data.endIndex

        while offset < end {
            guard let tag = readVarint(data, offset: &offset) else { break }
            let number = UInt32(truncatingIfNeeded: tag >> 3)
            guard number > 0 else { break }
            let wireType = tag & 0x07

            switch wireType {
            case 0:
                guard let v = readVarint(data, offset: &offset) else { return fields }
                fields.append(Field(number: number, value: .varint(v)))
            case 1:
                guard offset + 8 <= end else { return fields }
                offset += 8
                fields.append(Field(number: number, value: .fixed))
            case 2:
                guard let len64 = readVarint(data, offset: &offset),
                      len64 <= UInt64(end - offset) else { return fields }
                let len = Int(len64)
                let slice = data[offset..<(offset + len)]
                offset += len
                fields.append(Field(number: number, value: .bytes(Data(slice))))
            case 5:
                guard offset + 4 <= end else { return fields }
                offset += 4
                fields.append(Field(number: number, value: .fixed))
            default:
                return fields
            }
        }
        return fields
    }

    private static func readVarint(_ data: Data, offset: inout Data.Index) -> UInt64? {
        var result: UInt64 = 0
        var shift: UInt64 = 0
        while offset < data.endIndex && shift < 64 {
            let byte = data[offset]
            offset += 1
            let payload = UInt64(byte & 0x7F)
            if shift == 63 && payload > 1 { return nil }
            result |= payload << shift
            if (byte & 0x80) == 0 {
                return result
            }
            shift += 7
        }
        return nil
    }

    static func lastVarint(_ fields: [Field], number: UInt32) -> UInt64? {
        for f in fields.reversed() where f.number == number {
            if case .varint(let v) = f.value { return v }
        }
        return nil
    }

    static func firstBytes(_ fields: [Field], number: UInt32) -> Data? {
        for f in fields where f.number == number {
            if case .bytes(let b) = f.value { return b }
        }
        return nil
    }

    static func allBytes(_ fields: [Field], number: UInt32) -> [Data] {
        fields.compactMap { f -> Data? in
            guard f.number == number, case .bytes(let b) = f.value else { return nil }
            return b
        }
    }

    static func lastText(_ fields: [Field], number: UInt32) -> String? {
        for f in fields.reversed() where f.number == number {
            if case .bytes(let b) = f.value,
               let s = String(data: b, encoding: .utf8)?.trimmingCharacters(in: .whitespacesAndNewlines),
               !s.isEmpty {
                return s
            }
        }
        return nil
    }

    static func parseTimestamp(_ blob: Data) -> Date? {
        let fs = decode(blob)
        guard let seconds = lastVarint(fs, number: 1),
              seconds > 1_577_836_800, // 2020-01-01
              seconds < 2_524_608_000  // 2050-01-01
        else { return nil }
        let nanos = min(lastVarint(fs, number: 2) ?? 0, 999_999_999)
        return Date(timeIntervalSince1970: Double(seconds) + Double(nanos) / 1_000_000_000.0)
    }
}
