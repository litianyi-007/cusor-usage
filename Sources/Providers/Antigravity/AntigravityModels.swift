import Foundation

// MARK: - Antigravity 2.0 订阅配额模型（来源：官方 `agy -p /usage --output-format json`）

enum AntigravityWindowKind: String {
    case fiveHour = "5h"
    case weekly = "weekly"
    case other = "other"

    var shortLabel: String {
        switch self {
        case .fiveHour: return "5h 窗口"
        case .weekly: return "每周配额"
        case .other: return "配额"
        }
    }

    var sortRank: Int {
        switch self {
        case .fiveHour: return 0
        case .weekly: return 1
        case .other: return 2
        }
    }
}

struct AntigravityQuotaBucket: Identifiable {
    let id: String
    let name: String
    let windowKind: AntigravityWindowKind
    let remainingFraction: Double?
    let disabled: Bool
    let resetTime: Date?
    let description: String?

    var usageKnown: Bool { !disabled && remainingFraction != nil }

    var remainingPercent: Double {
        guard let frac = remainingFraction else { return 0 }
        return Formatting.clampPercent(frac * 100.0)
    }

    var usedPercent: Double {
        guard let frac = remainingFraction else { return 0 }
        return Formatting.clampPercent((1.0 - frac) * 100.0)
    }

    var countdownText: String? {
        Formatting.countdown(until: resetTime)
    }
}

struct AntigravityQuotaGroup: Identifiable {
    let id: String
    let rawName: String
    let displayTitle: String
    let description: String?
    let modelsSummary: String?
    let buckets: [AntigravityQuotaBucket]

    var fiveHourBucket: AntigravityQuotaBucket? {
        buckets.first { $0.windowKind == .fiveHour }
    }

    var weeklyBucket: AntigravityQuotaBucket? {
        buckets.first { $0.windowKind == .weekly }
    }

    /// 该分组下所有已知窗口均为 0% 消耗（如仅用 Gemini 时 Claude & GPT 保持 100% 剩余）
    var isUntouched: Bool {
        let known = buckets.filter(\.usageKnown)
        guard !known.isEmpty else { return false }
        return known.allSatisfy { $0.usedPercent < 0.05 }
    }
}

struct AntigravityCreditsInfo {
    let remainingCredits: Double
    let upgradeURI: String?
}

// MARK: - Antigravity 2.0 桌面端本地 Token 消耗统计（来源：~/.gemini/antigravity/conversations/*.db）

struct AntigravityTokenTotals {
    var inputTokens: UInt64 = 0
    var outputTokens: UInt64 = 0
    var thinkingTokens: UInt64 = 0
    var cacheReadTokens: UInt64 = 0
    var cacheCreationTokens: UInt64 = 0
    var turns: Int = 0

    /// 总上下文吞吐（新输入 + 缓存命中 + 缓存写入 + 总输出）
    var totalTokens: UInt64 {
        inputTokens &+ cacheReadTokens &+ cacheCreationTokens &+ outputTokens
    }

    /// 非缓存净消耗（新输入 + 输出）
    var freshTokens: UInt64 {
        inputTokens &+ outputTokens
    }

    mutating func add(_ other: AntigravityTokenTotals) {
        inputTokens &+= other.inputTokens
        outputTokens &+= other.outputTokens
        thinkingTokens &+= other.thinkingTokens
        cacheReadTokens &+= other.cacheReadTokens
        cacheCreationTokens &+= other.cacheCreationTokens
        turns += other.turns
    }
}

struct AntigravityModelTokenRow: Identifiable {
    var id: String { model }
    let model: String
    let totals: AntigravityTokenTotals
}

struct AntigravityLocalHistorySnapshot {
    let desktopSessionCount: Int
    let cliSessionCount: Int
    let desktopToday: AntigravityTokenTotals
    let desktopLast7Days: AntigravityTokenTotals
    let desktopAllTime: AntigravityTokenTotals
    let cliToday: AntigravityTokenTotals
    let cliLast7Days: AntigravityTokenTotals
    let cliAllTime: AntigravityTokenTotals
    let topModelsDesktop7Days: [AntigravityModelTokenRow]
    let topModelsAll7Days: [AntigravityModelTokenRow]
    let topModelsDesktopAllTime: [AntigravityModelTokenRow]
    let topModelsAllAllTime: [AntigravityModelTokenRow]
    let scannedAt: Date

    func today(includeCLI: Bool) -> AntigravityTokenTotals {
        var t = desktopToday
        if includeCLI { t.add(cliToday) }
        return t
    }

    func last7Days(includeCLI: Bool) -> AntigravityTokenTotals {
        var t = desktopLast7Days
        if includeCLI { t.add(cliLast7Days) }
        return t
    }

    func allTime(includeCLI: Bool) -> AntigravityTokenTotals {
        var t = desktopAllTime
        if includeCLI { t.add(cliAllTime) }
        return t
    }

    func topModels7Days(includeCLI: Bool) -> [AntigravityModelTokenRow] {
        includeCLI ? topModelsAll7Days : topModelsDesktop7Days
    }

    func topModelsAllTime(includeCLI: Bool) -> [AntigravityModelTokenRow] {
        includeCLI ? topModelsAllAllTime : topModelsDesktopAllTime
    }

    var hasAnyData: Bool {
        desktopAllTime.turns > 0 || cliAllTime.turns > 0
    }
}

// MARK: - Antigravity 2.0 统一快照

struct AntigravityQuotaSnapshot {
    let groups: [AntigravityQuotaGroup]
    let summaryDescription: String?
    let credits: AntigravityCreditsInfo?
    let cliPath: String
    let cliVersion: String?
    let fetchedAt: Date

    /// 所有启用且有已知剩余比例的 5h 窗口中，已用占比最高者
    var highestFiveHourUsed: Double? {
        groups
            .flatMap(\.buckets)
            .filter { $0.usageKnown && $0.windowKind == .fiveHour }
            .map(\.usedPercent)
            .max()
    }

    /// 所有启用且有已知剩余比例的周窗口中，已用占比最高者
    var highestWeeklyUsed: Double? {
        groups
            .flatMap(\.buckets)
            .filter { $0.usageKnown && $0.windowKind == .weekly }
            .map(\.usedPercent)
            .max()
    }

    /// 状态栏紧凑百分比（5h%/周%，如 "3%/1%"；若仅有周限额如 Starter 则显示 "1%"）
    var compactPercentTitle: String? {
        switch (highestFiveHourUsed, highestWeeklyUsed) {
        case let (h?, w?):
            return "\(Formatting.percent0(h))/\(Formatting.percent0(w))"
        case let (h?, nil):
            return Formatting.percent0(h)
        case let (nil, w?):
            return Formatting.percent0(w)
        case (nil, nil):
            return nil
        }
    }
}
