import Foundation

enum AntigravityCLIError: LocalizedError {
    case binaryNotFound
    case authenticationRequired
    case timedOut
    case commandFailed(String)
    case invalidPayload(String)

    var errorDescription: String? {
        switch self {
        case .binaryNotFound:
            return "未找到 Antigravity CLI（agy）。请先安装 agy（~/.local/bin/agy），或在 ⚙️ 设置中指定路径。"
        case .authenticationRequired:
            return "Antigravity 未登录或会话已过期，请在终端运行 `agy` 完成登录，或重启 Antigravity 2.0 桌面端。"
        case .timedOut:
            return "Antigravity 配额查询超时（35s），请稍后重试。"
        case .commandFailed(let msg):
            return "Antigravity 配额查询失败：\(msg)"
        case .invalidPayload(let msg):
            return "Antigravity 配额响应解析失败：\(msg)"
        }
    }
}

/// 官方 `agy -p /usage --output-format json` 与 `/credits` 的非交互客户端。
/// 特性：
/// - 零 token 消耗（`num_turns: 0`, `total_tokens: 0`）
/// - 强制注入 `AGY_CLI_DISABLE_AUTO_UPDATE=true` 避免后台刷新触发自动更新
/// - 隔离临时工作目录 + 阻断 `open` / `BROWSER` 防止后台刷新意外弹浏览器登录页
/// - 异步管道读取 + 1 MiB 输出上限 + 硬超时终止子进程，绝不死锁
final class AntigravityCLIClient {

    private let store: KeychainStore
    private let fileManager = FileManager.default

    private var cachedVersionKey: String?
    private var cachedVersion: String?

    init(store: KeychainStore) {
        self.store = store
    }

    // MARK: - 发现 `agy` 可执行文件

    func resolveBinaryPath() -> String? {
        let env = ProcessInfo.processInfo.environment

        // 1) 设置中保存的自定义路径
        if let custom = store.loadCustomAgyPath(), !custom.isEmpty {
            let expanded = (custom as NSString).expandingTildeInPath
            return isExecutable(expanded) ? expanded : nil
        }

        // 2) 环境变量显式指定
        for key in ["GGUSAGE_AGY_PATH", "ANTIGRAVITY_CLI_PATH"] {
            if let override = env[key], !override.isEmpty {
                let expanded = (override as NSString).expandingTildeInPath
                return isExecutable(expanded) ? expanded : nil
            }
        }

        // 3) 常见安装路径 + PATH 查找
        let home = NSHomeDirectory()
        var candidates = [
            home + "/.local/bin/agy",
            "/opt/homebrew/bin/agy",
            "/usr/local/bin/agy",
            "/Applications/Gemini.app/Contents/Resources/bin/agy",
            home + "/Applications/Gemini.app/Contents/Resources/bin/agy",
            "/Applications/Antigravity.app/Contents/Resources/bin/agy",
            home + "/Applications/Antigravity.app/Contents/Resources/bin/agy",
        ]
        if let pathEnv = env["PATH"] {
            for dir in pathEnv.split(separator: ":") {
                candidates.append(String(dir) + "/agy")
            }
        }
        for path in candidates where isExecutable(path) {
            return path
        }
        return nil
    }

    private func isExecutable(_ path: String) -> Bool {
        var isDir: ObjCBool = false
        guard fileManager.fileExists(atPath: path, isDirectory: &isDir), !isDir.boolValue else {
            return false
        }
        return fileManager.isExecutableFile(atPath: path)
    }

    // MARK: - 查询版本（带缓存）

    func detectVersion(binaryPath: String) async -> String? {
        let attrs = try? fileManager.attributesOfItem(atPath: binaryPath)
        let mtime = (attrs?[.modificationDate] as? Date)?.timeIntervalSince1970 ?? 0
        let size = (attrs?[.size] as? NSNumber)?.int64Value ?? 0
        let key = "\(binaryPath)|\(size)|\(Int(mtime))"
        if key == cachedVersionKey, let v = cachedVersion {
            return v
        }
        do {
            let res = try await runCommand(
                binaryPath: binaryPath,
                arguments: ["--version"],
                timeout: 5
            )
            let text = String(data: res.stdout, encoding: .utf8)?
                .trimmingCharacters(in: .whitespacesAndNewlines)
            if let text, !text.isEmpty {
                cachedVersionKey = key
                cachedVersion = text
                return text
            }
        } catch {
            Diagnostics.diagnose("AntigravityCLIClient.detectVersion 失败: \(error.localizedDescription)")
        }
        return nil
    }

    // MARK: - 拉取订阅配额（/usage）

    func fetchQuotaSummary() async throws -> AntigravityQuotaSnapshot {
        guard let binary = resolveBinaryPath() else {
            throw AntigravityCLIError.binaryNotFound
        }
        let version = await detectVersion(binaryPath: binary)
        let result = try await runCommand(
            binaryPath: binary,
            arguments: ["-p", "/usage", "--output-format", "json", "--print-timeout", "30s"],
            timeout: 35
        )
        return try parseUsageOutput(
            stdout: result.stdout,
            stderr: result.stderr,
            exitCode: result.exitCode,
            binaryPath: binary,
            version: version
        )
    }

    // MARK: - 拉取 AI Credits（/credits）

    func fetchCredits() async -> AntigravityCreditsInfo? {
        guard let binary = resolveBinaryPath() else { return nil }
        do {
            let result = try await runCommand(
                binaryPath: binary,
                arguments: ["-p", "/credits", "--output-format", "json", "--print-timeout", "25s"],
                timeout: 28
            )
            guard result.exitCode == 0,
                  let jsonData = extractJSONObject(from: result.stdout) else {
                return nil
            }
            let envelope = try JSONDecoder().decode(AgyCreditsEnvelope.self, from: jsonData)
            guard envelope.status?.uppercased() == "SUCCESS",
                  let data = envelope.command?.data else {
                return nil
            }
            return AntigravityCreditsInfo(
                remainingCredits: data.remainingCredits ?? 0,
                upgradeURI: data.upgradeURI
            )
        } catch {
            Diagnostics.diagnose("AntigravityCLIClient.fetchCredits 失败: \(error.localizedDescription)")
            return nil
        }
    }

    // MARK: - JSON 解析

    private func parseUsageOutput(
        stdout: Data,
        stderr: Data,
        exitCode: Int32,
        binaryPath: String,
        version: String?
    ) throws -> AntigravityQuotaSnapshot {
        let stderrText = String(data: stderr, encoding: .utf8) ?? ""
        let stdoutText = String(data: stdout, encoding: .utf8) ?? ""
        let combinedLower = (stdoutText + "\n" + stderrText).lowercased()

        if combinedLower.contains("authentication required")
            || combinedLower.contains("not logged in")
            || combinedLower.contains("not signed in")
            || combinedLower.contains("select login method")
            || combinedLower.contains("unauthenticated")
        {
            throw AntigravityCLIError.authenticationRequired
        }

        guard let jsonData = extractJSONObject(from: stdout) else {
            if exitCode != 0 {
                throw AntigravityCLIError.commandFailed("退出码 \(exitCode)")
            }
            throw AntigravityCLIError.invalidPayload("未找到 JSON 响应体")
        }

        let envelope: AgyUsageEnvelope
        do {
            envelope = try JSONDecoder().decode(AgyUsageEnvelope.self, from: jsonData)
        } catch {
            throw AntigravityCLIError.invalidPayload("字段结构不匹配")
        }

        if let err = envelope.error, !err.isEmpty {
            if err.lowercased().contains("auth") || err.lowercased().contains("login") {
                throw AntigravityCLIError.authenticationRequired
            }
            throw AntigravityCLIError.commandFailed(String(err.prefix(120)))
        }

        guard envelope.status?.uppercased() == "SUCCESS",
              let rawGroups = envelope.command?.data?.groups,
              !rawGroups.isEmpty else {
            throw AntigravityCLIError.invalidPayload("响应中缺少有效的配额分组")
        }

        // 若 proto3 省略了 0 值的 remaining_fraction，可从 response TSV 中辅助识别 0%
        let zeroPercentKeys = parseZeroPercentBucketsFromTSV(envelope.response)

        let parsedGroups: [AntigravityQuotaGroup] = rawGroups.enumerated().map { idx, g in
            let rawName = g.name?.trimmingCharacters(in: .whitespacesAndNewlines) ?? "Quota \(idx + 1)"
            let displayTitle = Self.normalizeGroupTitle(rawName)
            let modelsSummary = Self.extractModelsSummary(from: g.description)

            let buckets: [AntigravityQuotaBucket] = (g.buckets ?? []).map { b in
                let bid = b.id ?? UUID().uuidString
                let bname = b.name ?? bid
                let kind = Self.classifyWindowKind(window: b.window, id: bid, name: bname)
                let disabled = b.disabled ?? false
                let resetDate = Formatting.parseISO8601(b.resetTime)

                var fraction = b.remainingFraction
                if fraction == nil, !disabled {
                    // proto3 JSON 省略 0.0 时：TSV 显示 0% 或存在未来重置时间说明已耗尽
                    let tsvKey = "\(rawName.lowercased())|\(bname.lowercased())"
                    if zeroPercentKeys.contains(tsvKey) || (resetDate != nil && resetDate! > Date()) {
                        fraction = 0.0
                    }
                }

                return AntigravityQuotaBucket(
                    id: bid,
                    name: bname,
                    windowKind: kind,
                    remainingFraction: fraction,
                    disabled: disabled,
                    resetTime: resetDate,
                    description: b.description
                )
            }
            .filter { !$0.disabled }
            .sorted { $0.windowKind.sortRank < $1.windowKind.sortRank }

            return AntigravityQuotaGroup(
                id: rawName.lowercased().replacingOccurrences(of: " ", with: "-"),
                rawName: rawName,
                displayTitle: displayTitle,
                description: g.description,
                modelsSummary: modelsSummary,
                buckets: buckets
            )
        }
        .filter { !$0.buckets.isEmpty }
        .sorted { Self.groupSortRank($0.displayTitle) < Self.groupSortRank($1.displayTitle) }

        guard !parsedGroups.isEmpty else {
            throw AntigravityCLIError.invalidPayload("所有配额桶均为空或已禁用")
        }

        return AntigravityQuotaSnapshot(
            groups: parsedGroups,
            summaryDescription: envelope.command?.data?.description,
            credits: nil,
            cliPath: binaryPath,
            cliVersion: version,
            fetchedAt: Date()
        )
    }

    private func parseZeroPercentBucketsFromTSV(_ response: String?) -> Set<String> {
        guard let response else { return [] }
        var out = Set<String>()
        for line in response.split(separator: "\n") {
            let cols = line.split(separator: "\t").map { $0.trimmingCharacters(in: .whitespaces) }
            if cols.count >= 3, cols[2] == "0%" {
                out.insert("\(cols[0].lowercased())|\(cols[1].lowercased())")
            }
        }
        return out
    }

    /// 容错提取首个完整 JSON 对象（避免 CLI 前置日志/警告干扰解析）
    private func extractJSONObject(from data: Data) -> Data? {
        if (try? JSONSerialization.jsonObject(with: data)) != nil {
            return data
        }
        guard let text = String(data: data, encoding: .utf8),
              let start = text.firstIndex(of: "{"),
              let end = text.lastIndex(of: "}"),
              start < end else {
            return nil
        }
        return Data(text[start...end].utf8)
    }

    private static func normalizeGroupTitle(_ raw: String) -> String {
        let lower = raw.lowercased()
        // 带版本号的独立配额组（例如 "Gemini 4 Argon"）保留原名
        if lower.contains("gemini"), !raw.contains(where: \.isNumber) {
            return "Gemini Models"
        }
        if lower.contains("claude") || lower.contains("gpt") {
            return "Claude & GPT"
        }
        return raw
    }

    private static func groupSortRank(_ title: String) -> Int {
        if title == "Gemini Models" { return 0 }
        if title.lowercased().contains("gemini") { return 1 }
        if title == "Claude & GPT" { return 2 }
        return 3
    }

    private static func classifyWindowKind(window: String?, id: String, name: String) -> AntigravityWindowKind {
        let candidates = [window ?? "", id, name]
            .map { $0.trimmingCharacters(in: .whitespacesAndNewlines).lowercased() }
        if candidates.contains(where: { $0 == "5h" || $0.contains("5h") || $0.contains("5-hour") || $0.contains("five hour") || $0.contains("session") }) {
            return .fiveHour
        }
        if candidates.contains(where: { $0 == "weekly" || $0.contains("weekly") || $0.contains("week") }) {
            return .weekly
        }
        return .other
    }

    private static func extractModelsSummary(from description: String?) -> String? {
        guard let description else { return nil }
        let prefix = "Models within this group:"
        if let range = description.range(of: prefix, options: .caseInsensitive) {
            let rest = description[range.upperBound...].trimmingCharacters(in: .whitespacesAndNewlines)
            return rest.isEmpty ? nil : rest
        }
        return nil
    }

    // MARK: - 安全子进程执行（防弹浏览器 + 防自动更新 + 防管道死锁 + 硬超时）

    private struct CommandOutput {
        let stdout: Data
        let stderr: Data
        let exitCode: Int32
    }

    private func runCommand(
        binaryPath: String,
        arguments: [String],
        timeout: TimeInterval
    ) async throws -> CommandOutput {
        let tempRoot = fileManager.temporaryDirectory
            .appendingPathComponent("ggusage-agy-\(UUID().uuidString)", isDirectory: true)
        let stubBinDir = tempRoot.appendingPathComponent("bin", isDirectory: true)
        try fileManager.createDirectory(
            at: stubBinDir,
            withIntermediateDirectories: true,
            attributes: [.posixPermissions: 0o700]
        )
        try? fileManager.setAttributes([.posixPermissions: 0o700], ofItemAtPath: tempRoot.path)
        defer { try? fileManager.removeItem(at: tempRoot) }

        // 放置只返回失败的 open 占位脚本，防止后台未登录时意外弹浏览器
        let stubOpen = stubBinDir.appendingPathComponent("open")
        try Data("#!/bin/sh\nexit 1\n".utf8).write(to: stubOpen)
        try? fileManager.setAttributes([.posixPermissions: 0o755], ofItemAtPath: stubOpen.path)

        let proc = Process()
        proc.executableURL = URL(fileURLWithPath: binaryPath)
        proc.arguments = arguments
        proc.currentDirectoryURL = tempRoot

        var env = ProcessInfo.processInfo.environment
        let existingPath = env["PATH"] ?? "/usr/bin:/bin:/usr/sbin:/sbin"
        env["PATH"] = "\(stubBinDir.path):\(existingPath)"
        env["BROWSER"] = "/usr/bin/false"
        env["AGY_CLI_DISABLE_AUTO_UPDATE"] = "true"
        env["NO_COLOR"] = "1"
        proc.environment = env

        let stdoutPipe = Pipe()
        let stderrPipe = Pipe()
        proc.standardInput = FileHandle.nullDevice
        proc.standardOutput = stdoutPipe
        proc.standardError = stderrPipe

        let maxBytes = 1_048_576 // 1 MiB 上限
        let outBuffer = LockedDataBuffer(limit: maxBytes)
        let errBuffer = LockedDataBuffer(limit: 65_536)

        stdoutPipe.fileHandleForReading.readabilityHandler = { handle in
            let chunk = handle.availableData
            guard !chunk.isEmpty else { return }
            outBuffer.append(chunk)
        }
        stderrPipe.fileHandleForReading.readabilityHandler = { handle in
            let chunk = handle.availableData
            guard !chunk.isEmpty else { return }
            errBuffer.append(chunk)
        }

        return try await withCheckedThrowingContinuation { continuation in
            let finishFlag = LockedFlag()

            let finish: @Sendable (Result<Int32, Error>) -> Void = { result in
                guard finishFlag.tryMarkDone() else { return }

                stdoutPipe.fileHandleForReading.readabilityHandler = nil
                stderrPipe.fileHandleForReading.readabilityHandler = nil

                let tailOut = stdoutPipe.fileHandleForReading.readDataToEndOfFile()
                let tailErr = stderrPipe.fileHandleForReading.readDataToEndOfFile()
                if !tailOut.isEmpty { outBuffer.append(tailOut) }
                if !tailErr.isEmpty { errBuffer.append(tailErr) }

                switch result {
                case .success(let code):
                    continuation.resume(returning: CommandOutput(
                        stdout: outBuffer.snapshot(),
                        stderr: errBuffer.snapshot(),
                        exitCode: code
                    ))
                case .failure(let err):
                    continuation.resume(throwing: err)
                }
            }

            proc.terminationHandler = { p in
                finish(.success(p.terminationStatus))
            }

            do {
                try proc.run()
            } catch {
                finish(.failure(AntigravityCLIError.commandFailed(error.localizedDescription)))
                return
            }

            DispatchQueue.global(qos: .utility).asyncAfter(deadline: .now() + timeout) {
                if !finishFlag.isDone && proc.isRunning {
                    proc.terminate()
                    DispatchQueue.global(qos: .utility).asyncAfter(deadline: .now() + 1.0) {
                        if proc.isRunning {
                            kill(proc.processIdentifier, SIGKILL)
                        }
                    }
                    finish(.failure(AntigravityCLIError.timedOut))
                }
            }
        }
    }
}

private final class LockedDataBuffer: @unchecked Sendable {
    private let lock = NSLock()
    private let limit: Int
    private var data = Data()

    init(limit: Int) {
        self.limit = limit
    }

    func append(_ chunk: Data) {
        lock.lock()
        if data.count < limit {
            data.append(chunk.prefix(limit - data.count))
        }
        lock.unlock()
    }

    func snapshot() -> Data {
        lock.lock()
        let copy = data
        lock.unlock()
        return copy
    }
}

private final class LockedFlag: @unchecked Sendable {
    private let lock = NSLock()
    private var done = false

    var isDone: Bool {
        lock.lock()
        let v = done
        lock.unlock()
        return v
    }

    func tryMarkDone() -> Bool {
        lock.lock()
        defer { lock.unlock() }
        if done { return false }
        done = true
        return true
    }
}

// MARK: - Raw JSON Decodables

private struct AgyUsageEnvelope: Decodable {
    let status: String?
    let response: String?
    let error: String?
    let command: AgyUsageCommand?
}

private struct AgyUsageCommand: Decodable {
    let name: String?
    let data: AgyUsageData?
}

private struct AgyUsageData: Decodable {
    let description: String?
    let groups: [AgyUsageGroup]?
}

private struct AgyUsageGroup: Decodable {
    let name: String?
    let description: String?
    let buckets: [AgyUsageBucket]?
}

private struct AgyUsageBucket: Decodable {
    let id: String?
    let name: String?
    let description: String?
    let window: String?
    let remainingFraction: Double?
    let resetTime: String?
    let disabled: Bool?

    enum CodingKeys: String, CodingKey {
        case id, name, description, window, disabled
        case remainingFraction = "remaining_fraction"
        case resetTime = "reset_time"
    }
}

private struct AgyCreditsEnvelope: Decodable {
    let status: String?
    let error: String?
    let command: AgyCreditsCommand?
}

private struct AgyCreditsCommand: Decodable {
    let name: String?
    let data: AgyCreditsData?
}

private struct AgyCreditsData: Decodable {
    let remainingCredits: Double?
    let upgradeURI: String?

    enum CodingKeys: String, CodingKey {
        case remainingCredits = "remaining_credits"
        case upgradeURI = "upgrade_uri"
    }
}
