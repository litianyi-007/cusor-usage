#pragma once

#include "Core/Formatting.h"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace gg {

struct CodexQuotaWindow {
    std::string label;                  // e.g. "5h 窗口", "每周配额"
    double usedPercent = 0.0;           // 0..100
    int64_t windowSeconds = 0;          // 18000 = 5h, 604800 = weekly
    std::optional<int64_t> resetAtUnix;
    std::optional<int64_t> resetAfterSec;

    double remainingPercent() const {
        return Formatting::clampPercent(100.0 - usedPercent);
    }

    std::optional<std::string> countdownText() const {
        if (resetAtUnix && *resetAtUnix > 946'684'800LL) {
            return Formatting::countdown(resetAtUnix);
        }
        if (resetAfterSec && *resetAfterSec > 0) {
            return Formatting::countdown(Formatting::nowUnixSec() + *resetAfterSec);
        }
        return std::nullopt;
    }
};

struct CodexCreditsInfo {
    bool hasCredits = false;
    bool unlimited = false;
    bool overageLimitReached = false;
    std::string balance = "0";
    int resetCreditsAvailable = 0;
    int resetCreditsApplicable = 0;
};

struct CodexSubscriptionInfo {
    bool hasActiveSubscription = false;
    std::string billingPeriod; // "monthly", "yearly", etc.
    std::optional<int64_t> renewsAtUnix;
    std::optional<int64_t> expiresAtUnix;
    std::optional<int64_t> cancelsAtUnix;
    bool isDelinquent = false;

    std::optional<int64_t> primaryDateUnix() const {
        if (cancelsAtUnix) return cancelsAtUnix;
        int64_t now = Formatting::nowUnixSec();
        if (renewsAtUnix && *renewsAtUnix > now) return renewsAtUnix;
        if (expiresAtUnix) return expiresAtUnix;
        return renewsAtUnix;
    }

    bool hasRenewalDate() const { return primaryDateUnix().has_value(); }

    std::string billingPeriodLabel() const {
        std::string l = Formatting::toLower(billingPeriod);
        if (l == "monthly") return "月付";
        if (l == "yearly" || l == "annual") return "年付";
        return "订阅";
    }

    /// Left summary text, e.g. "月付自动续费 · 2027-01-07" or "已取消续费 · 2026-12-08 到期"
    std::string leftLabel() const {
        auto target = primaryDateUnix();
        if (!target) return {};
        std::string dateStr = Formatting::localDateYMD(*target);
        if (isDelinquent) return "订阅扣款异常 · " + dateStr;
        if (cancelsAtUnix) return "已取消续费 · " + dateStr + " 到期";
        return billingPeriodLabel() + "自动续费 · " + dateStr;
    }

    /// Right countdown text, e.g. "30 天后续费" / "1 天后到期" / "今天续费"
    std::string rightCountdown(bool* outUrgent = nullptr) const {
        auto target = primaryDateUnix();
        if (!target) return {};
        int64_t diff = *target - Formatting::nowUnixSec();
        bool isCancelOrDelinq = cancelsAtUnix.has_value() || isDelinquent;
        const char* verb = isCancelOrDelinq ? "到期" : "续费";
        if (diff <= 0) {
            if (outUrgent) *outUrgent = true;
            return isCancelOrDelinq ? "已到期" : "即将续费";
        }
        int days = static_cast<int>((diff + 43200) / 86400);
        if (outUrgent) *outUrgent = (isCancelOrDelinq || days <= 3);
        if (days <= 0) {
            int hrs = std::max(1, static_cast<int>((diff + 1800) / 3600));
            return std::to_string(hrs) + " 小时后" + verb;
        }
        return std::to_string(days) + " 天后" + verb;
    }
};

struct CodexModelAvailability {
    std::string model;
    bool available = true;
};

struct CodexModelTokenRow {
    std::string model;
    uint64_t totalTokens = 0;
    int sessions = 0;
};

struct CodexLocalHistorySnapshot {
    int totalSessions = 0;
    int todaySessions = 0;
    int last7DaysSessions = 0;
    uint64_t todayTokens = 0;
    uint64_t last7DaysTokens = 0;
    uint64_t allTimeTokens = 0;
    std::vector<CodexModelTokenRow> topModels7Days;
    std::vector<CodexModelTokenRow> topModelsAllTime;
    int64_t scannedAtUnix = 0;

    bool hasAnyData() const { return totalSessions > 0 && allTimeTokens > 0; }
};

struct CodexSnapshot {
    std::optional<std::string> email;
    std::optional<std::string> planType;    // e.g. "prolite", "plus", "pro", "team"
    bool allowed = true;
    bool limitReached = false;
    bool fromLocalFallback = false;

    std::optional<CodexQuotaWindow> primaryWindow;
    std::optional<CodexQuotaWindow> secondaryWindow;
    std::optional<CodexQuotaWindow> codeReviewWindow;
    std::vector<CodexQuotaWindow> extraWindows;

    CodexCreditsInfo credits;
    std::optional<CodexSubscriptionInfo> subscription;
    std::vector<CodexModelAvailability> modelAvailability;
    int64_t fetchedAtUnix = 0;

    std::string planDisplayName() const;
    std::string subtitle() const;

    /// Most constrained window's remaining percent (0..100), preferring primary window
    std::optional<double> primaryRemainingPercent() const {
        if (primaryWindow) return primaryWindow->remainingPercent();
        if (secondaryWindow) return secondaryWindow->remainingPercent();
        return std::nullopt;
    }

    std::optional<double> highestUsedPercent() const {
        std::optional<double> best;
        auto consider = [&](const std::optional<CodexQuotaWindow>& w) {
            if (w && (!best || w->usedPercent > *best)) best = w->usedPercent;
        };
        consider(primaryWindow);
        consider(secondaryWindow);
        return best;
    }

    /// Compact remaining text for HUD pill & tray (e.g. "余14%" or "余80%/14%")
    std::optional<std::string> compactRemainingTitle() const;
};

} // namespace gg
