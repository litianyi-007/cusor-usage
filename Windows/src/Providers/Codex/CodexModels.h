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
