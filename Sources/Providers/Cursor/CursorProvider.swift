import Foundation

/// Cursor (Grok) 两个用量池的拆分结果与 Top 模型
struct CursorPoolBreakdown {
    let cursorCents: Double
    let otherCents: Double
    let topModels: [(name: String, cents: Double)]
    let totalInputTokens: UInt64
    let totalOutputTokens: UInt64

    var totalCents: Double { cursorCents + otherCents }
    var totalTokens: UInt64 { totalInputTokens + totalOutputTokens }
}

/// Cursor 统一快照模型
struct CursorSnapshot {
    var usage: PeriodUsage
    var planName: String?
    var email: String?
    var membership: String?
    var tokenSource: CursorTokenSource
    var breakdown: CursorPoolBreakdown?
    var fetchedAt: Date

    var autoPercent: Double? { usage.planUsage?.autoPercentUsed }
    var apiPercent: Double? { usage.planUsage?.apiPercentUsed }

    /// 紧凑百分比标题（如 "7%/45%"）
    var compactPercentTitle: String? {
        guard let auto = autoPercent, let api = apiPercent else { return nil }
        return "\(Formatting.percent0(auto))/\(Formatting.percent0(api))"
    }

    var subtitle: String {
        var parts: [String] = []
        if let m = membership, !m.isEmpty {
            let cap = m.capitalized
            if planName?.caseInsensitiveCompare(cap) != .orderedSame {
                parts.append(cap)
            }
        }
        if let p = planName, !p.isEmpty { parts.append(p) }
        if let e = email, !e.isEmpty { parts.append(e) }
        if parts.isEmpty { parts.append(tokenSource.displayText) }
        return parts.joined(separator: " · ")
    }
}

/// Cursor Provider：封装 token 解析、硬超时拉取与服务端 tier 双池拆分（单一事实来源）
final class CursorProvider {

    let api = CursorAPI()
    let auth: CursorAuth

    init(store: KeychainStore) {
        self.auth = CursorAuth(store: store)
    }

    /// 模型池归属（权威标准 = 服务端 `tier` 字段）：
    /// - `tier == 2` → Cursor Models（第一方：Grok / Composer）
    /// - `tier == 1` → Other Models（第三方：Claude / GPT）
    /// - 兜底：`autoBucketModels` 清单 → 名称前缀启发式
    static func isCursorPoolModel(_ name: String, tier: Int?, autoBucket: Set<String>) -> Bool {
        if let tier { return tier == 2 }
        if autoBucket.contains(name) { return true }
        let lower = name.lowercased()
        let prefixes = ["cursor-", "composer", "vega", "grok"]
        return prefixes.contains { lower.hasPrefix($0) }
    }

    static func computeBreakdown(usage: PeriodUsage, agg: AggregatedUsageEventsResponse) -> CursorPoolBreakdown? {
        guard let rows = agg.aggregations, !rows.isEmpty else { return nil }
        let autoSet = Set(usage.autoBucketModels ?? [])
        var cursorCents = 0.0
        var otherCents = 0.0
        var top: [(name: String, cents: Double)] = []
        var aggInput: UInt64 = 0
        var aggOutput: UInt64 = 0

        for row in rows {
            let name = row.modelLabel
            let cents = row.totalCents ?? 0
            if isCursorPoolModel(name, tier: row.tier, autoBucket: autoSet) {
                cursorCents += cents
            } else {
                otherCents += cents
            }
            top.append((name, cents))
            aggInput &+= UInt64(row.inputTokens ?? "") ?? 0
            aggOutput &+= UInt64(row.outputTokens ?? "") ?? 0
        }
        top.sort { $0.cents > $1.cents }

        let totalIn = UInt64(agg.totalInputTokens ?? "") ?? aggInput
        let totalOut = UInt64(agg.totalOutputTokens ?? "") ?? aggOutput
        return CursorPoolBreakdown(
            cursorCents: cursorCents,
            otherCents: otherCents,
            topModels: Array(top.prefix(5)),
            totalInputTokens: totalIn,
            totalOutputTokens: totalOut
        )
    }

    /// 带 25s 硬超时拉取主周期用量
    func fetchPeriodUsageWithTimeout(token: String) async throws -> PeriodUsage {
        try await withThrowingTaskGroup(of: PeriodUsage.self) { group in
            group.addTask { try await self.api.fetchPeriodUsage(token: token) }
            group.addTask {
                try await Task.sleep(nanoseconds: 25_000_000_000)
                throw CursorAPIError.timeout
            }
            let first = try await group.next()!
            group.cancelAll()
            return first
        }
    }
}
