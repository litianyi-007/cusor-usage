#pragma once

#include "Core/Formatting.h"

#include <algorithm>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace gg {

enum class AntigravityWindowKind {
    FiveHour = 0,
    Weekly = 1,
    Other = 2
};

inline std::string windowShortLabel(AntigravityWindowKind k) {
    switch (k) {
        case AntigravityWindowKind::FiveHour: return "5h 窗口";
        case AntigravityWindowKind::Weekly: return "每周配额";
        case AntigravityWindowKind::Other: return "配额";
    }
    return "配额";
}

struct AntigravityQuotaBucket {
    std::string id;
    std::string name;
    AntigravityWindowKind windowKind = AntigravityWindowKind::Other;
    std::optional<double> remainingFraction;
    bool disabled = false;
    std::optional<int64_t> resetTimeUnix;
    std::optional<std::string> description;

    bool usageKnown() const { return !disabled && remainingFraction.has_value(); }

    double remainingPercent() const {
        if (!remainingFraction) return 0.0;
        return Formatting::clampPercent(*remainingFraction * 100.0);
    }

    double usedPercent() const {
        if (!remainingFraction) return 0.0;
        return Formatting::clampPercent((1.0 - *remainingFraction) * 100.0);
    }

    std::optional<std::string> countdownText() const {
        return Formatting::countdown(resetTimeUnix);
    }
};

struct AntigravityQuotaGroup {
    std::string id;
    std::string rawName;
    std::string displayTitle;
    std::optional<std::string> description;
    std::optional<std::string> modelsSummary;
    std::vector<AntigravityQuotaBucket> buckets;

    bool isUntouched() const {
        bool anyKnown = false;
        for (const auto& b : buckets) {
            if (b.usageKnown()) {
                anyKnown = true;
                if (b.usedPercent() >= 0.05) return false;
            }
        }
        return anyKnown;
    }
};

struct AntigravityCreditsInfo {
    double remainingCredits = 0.0;
    std::optional<std::string> upgradeURI;
};

struct AntigravityTokenTotals {
    uint64_t inputTokens = 0;
    uint64_t outputTokens = 0;
    uint64_t thinkingTokens = 0;
    uint64_t cacheReadTokens = 0;
    uint64_t cacheCreationTokens = 0;
    int turns = 0;

    uint64_t totalTokens() const {
        return inputTokens + cacheReadTokens + cacheCreationTokens + outputTokens;
    }

    uint64_t freshTokens() const {
        return inputTokens + outputTokens;
    }

    void add(const AntigravityTokenTotals& o) {
        inputTokens += o.inputTokens;
        outputTokens += o.outputTokens;
        thinkingTokens += o.thinkingTokens;
        cacheReadTokens += o.cacheReadTokens;
        cacheCreationTokens += o.cacheCreationTokens;
        turns += o.turns;
    }
};

struct AntigravityModelTokenRow {
    std::string model;
    AntigravityTokenTotals totals;
};

struct AntigravityLocalHistorySnapshot {
    int desktopSessionCount = 0;
    int cliSessionCount = 0;
    AntigravityTokenTotals desktopToday;
    AntigravityTokenTotals desktopLast7Days;
    AntigravityTokenTotals desktopAllTime;
    AntigravityTokenTotals cliToday;
    AntigravityTokenTotals cliLast7Days;
    AntigravityTokenTotals cliAllTime;
    std::vector<AntigravityModelTokenRow> topModelsDesktop7Days;
    std::vector<AntigravityModelTokenRow> topModelsAll7Days;
    std::vector<AntigravityModelTokenRow> topModelsDesktopAllTime;
    std::vector<AntigravityModelTokenRow> topModelsAllAllTime;
    // Hourly buckets for last 12 hours (index 11 = current hour) for live token sparkline
    std::vector<uint64_t> desktopHourly12;
    std::vector<uint64_t> allHourly12;
    int64_t scannedAtUnix = 0;

    AntigravityTokenTotals today(bool includeCli) const {
        auto t = desktopToday;
        if (includeCli) t.add(cliToday);
        return t;
    }
    AntigravityTokenTotals last7Days(bool includeCli) const {
        auto t = desktopLast7Days;
        if (includeCli) t.add(cliLast7Days);
        return t;
    }
    AntigravityTokenTotals allTime(bool includeCli) const {
        auto t = desktopAllTime;
        if (includeCli) t.add(cliAllTime);
        return t;
    }
    const std::vector<AntigravityModelTokenRow>& topModels7Days(bool includeCli) const {
        return includeCli ? topModelsAll7Days : topModelsDesktop7Days;
    }
    const std::vector<AntigravityModelTokenRow>& topModelsAllTime(bool includeCli) const {
        return includeCli ? topModelsAllAllTime : topModelsDesktopAllTime;
    }
    const std::vector<uint64_t>& hourly12(bool includeCli) const {
        return includeCli ? allHourly12 : desktopHourly12;
    }
    bool hasAnyData() const {
        return desktopAllTime.turns > 0 || cliAllTime.turns > 0;
    }
};

struct AntigravityQuotaSnapshot {
    std::vector<AntigravityQuotaGroup> groups;
    std::optional<std::string> summaryDescription;
    std::optional<AntigravityCreditsInfo> credits;
    std::string cliPath;
    std::optional<std::string> cliVersion;
    int64_t fetchedAtUnix = 0;

    /// Strictly locates the first-party Gemini group (never Claude / GPT / third-party pools).
    const AntigravityQuotaGroup* primaryGeminiGroup() const {
        for (const auto& g : groups) {
            if (g.displayTitle == "Gemini Models") return &g;
        }
        for (const auto& g : groups) {
            std::string lower = Formatting::toLower(g.displayTitle);
            if (lower.find("gemini") != std::string::npos &&
                lower.find("claude") == std::string::npos &&
                lower.find("gpt") == std::string::npos) {
                return &g;
            }
        }
        return nullptr;
    }

    std::optional<double> geminiFiveHourUsed() const {
        const auto* g = primaryGeminiGroup();
        if (!g) return std::nullopt;
        for (const auto& b : g->buckets) {
            if (b.usageKnown() && b.windowKind == AntigravityWindowKind::FiveHour) {
                return b.usedPercent();
            }
        }
        return std::nullopt;
    }

    std::optional<double> geminiWeeklyUsed() const {
        const auto* g = primaryGeminiGroup();
        if (!g) return std::nullopt;
        for (const auto& b : g->buckets) {
            if (b.usageKnown() && b.windowKind == AntigravityWindowKind::Weekly) {
                return b.usedPercent();
            }
        }
        return std::nullopt;
    }

    std::optional<double> highestFiveHourUsed() const {
        std::optional<double> best;
        for (const auto& g : groups) {
            for (const auto& b : g.buckets) {
                if (b.usageKnown() && b.windowKind == AntigravityWindowKind::FiveHour) {
                    if (!best || b.usedPercent() > *best) best = b.usedPercent();
                }
            }
        }
        return best;
    }

    std::optional<double> highestWeeklyUsed() const {
        std::optional<double> best;
        for (const auto& g : groups) {
            for (const auto& b : g.buckets) {
                if (b.usageKnown() && b.windowKind == AntigravityWindowKind::Weekly) {
                    if (!best || b.usedPercent() > *best) best = b.usedPercent();
                }
            }
        }
        return best;
    }

    /// Collapsed floating pill / tray summary: strictly first-party Gemini 5h/weekly only.
    std::optional<std::string> compactPercentTitle() const {
        auto h = geminiFiveHourUsed();
        auto w = geminiWeeklyUsed();
        if (h && w) return Formatting::percent0(*h) + "/" + Formatting::percent0(*w);
        if (h) return Formatting::percent0(*h);
        if (w) return Formatting::percent0(*w);
        return std::nullopt;
    }
};

} // namespace gg
