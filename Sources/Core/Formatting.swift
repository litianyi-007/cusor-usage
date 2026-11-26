import Foundation

/// 全应用统一的数值、金额、Token、时间与倒计时格式化器
enum Formatting {

    /// 美分 → 美元文本（例如 5889 → "$58.89"）
    static func cents(_ v: Double) -> String {
        let f = NumberFormatter()
        f.numberStyle = .currency
        f.currencyCode = "USD"
        f.maximumFractionDigits = 2
        return f.string(from: NSNumber(value: v / 100.0)) ?? String(format: "$%.2f", v / 100.0)
    }

    /// Token 数量紧凑格式（例如 2_100_844 → "2.1M", 87_133 → "87.1K", 942 → "942"）
    static func tokens(_ count: UInt64) -> String {
        if count >= 1_000_000_000 {
            return String(format: "%.2fB", Double(count) / 1_000_000_000.0)
        }
        if count >= 10_000_000 {
            return String(format: "%.1fM", Double(count) / 1_000_000.0)
        }
        if count >= 1_000_000 {
            return String(format: "%.2fM", Double(count) / 1_000_000.0)
        }
        if count >= 100_000 {
            return String(format: "%.0fK", Double(count) / 1_000.0)
        }
        if count >= 1_000 {
            return String(format: "%.1fK", Double(count) / 1_000.0)
        }
        return "\(count)"
    }

    /// 百分比文本（保留 1 位小数，如 "3.4%"）
    static func percent1(_ value: Double) -> String {
        String(format: "%.1f%%", clampPercent(value))
    }

    /// 百分比文本（整数，如 "3%"）
    static func percent0(_ value: Double) -> String {
        String(format: "%.0f%%", clampPercent(value))
    }

    static func clampPercent(_ value: Double) -> Double {
        guard value.isFinite else { return 0 }
        return min(max(value, 0), 100)
    }

    /// Unix 毫秒字符串 → yyyy-MM-dd
    static func msDate(_ s: String?) -> String {
        guard let s, let ms = Double(s), ms > 0 else { return "—" }
        let f = DateFormatter()
        f.dateFormat = "yyyy-MM-dd"
        return f.string(from: Date(timeIntervalSince1970: ms / 1000))
    }

    /// Unix 毫秒字符串 → 距离现在的天数
    static func daysUntil(_ s: String?) -> Int? {
        guard let s, let ms = Double(s), ms > 0 else { return nil }
        let days = (ms / 1000 - Date().timeIntervalSince1970) / 86400
        return max(0, Int(days.rounded()))
    }

    /// 时:分:秒
    static func timeText(_ d: Date) -> String {
        let f = DateFormatter()
        f.dateFormat = "HH:mm:ss"
        return f.string(from: d)
    }

    /// ISO-8601 字符串解析（支持带/不带小数秒）
    static func parseISO8601(_ raw: String?) -> Date? {
        guard let raw else { return nil }
        let trimmed = raw.trimmingCharacters(in: .whitespacesAndNewlines)
        guard !trimmed.isEmpty else { return nil }

        let withFrac = ISO8601DateFormatter()
        withFrac.formatOptions = [.withInternetDateTime, .withFractionalSeconds]
        if let d = withFrac.date(from: trimmed) {
            return validResetDate(d)
        }
        let plain = ISO8601DateFormatter()
        plain.formatOptions = [.withInternetDateTime]
        if let d = plain.date(from: trimmed) {
            return validResetDate(d)
        }
        if let epoch = Double(trimmed), epoch > 946_684_800 {
            return Date(timeIntervalSince1970: epoch)
        }
        return nil
    }

    /// 过滤掉 1970-01-01 等哨兵时间（Antigravity 对未触碰的池返回 Unix epoch 0）
    private static func validResetDate(_ date: Date) -> Date? {
        // 2000-01-01 之前视为无有效重置时间
        date.timeIntervalSince1970 > 946_684_800 ? date : nil
    }

    /// 距今倒计时（中文紧凑格式，如 "4小时45分" / "6天23小时" / "即将重置"）
    static func countdown(until date: Date?, now: Date = Date()) -> String? {
        guard let date else { return nil }
        let diff = Int(date.timeIntervalSince(now))
        if diff <= 0 { return "即将重置" }
        let days = diff / 86400
        let hours = (diff % 86400) / 3600
        let mins = (diff % 3600) / 60
        if days > 0 {
            return hours > 0 ? "\(days)天\(hours)小时" : "\(days)天"
        }
        if hours > 0 {
            return mins > 0 ? "\(hours)小时\(mins)分" : "\(hours)小时"
        }
        return "\(max(1, mins))分钟"
    }

    /// 绝对时间紧凑格式（例如 "11-26 20:05"）
    static func shortDateTime(_ date: Date?) -> String? {
        guard let date else { return nil }
        let f = DateFormatter()
        f.dateFormat = "MM-dd HH:mm"
        return f.string(from: date)
    }
}
