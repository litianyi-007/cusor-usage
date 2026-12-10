#pragma once

#include "Core/ConfigStore.h"
#include "Providers/Cursor/CursorAPI.h"
#include "Providers/Cursor/CursorAuth.h"

#include <cstdint>
#include <optional>
#include <string>
#include <unordered_set>
#include <utility>
#include <vector>

namespace gg {

struct CursorModelSpend {
    std::string name;
    double cents = 0.0;
};

struct CursorPoolBreakdown {
    double cursorCents = 0.0;
    double otherCents = 0.0;
    std::vector<CursorModelSpend> topModels;
    uint64_t totalInputTokens = 0;
    uint64_t totalOutputTokens = 0;

    double totalCents() const { return cursorCents + otherCents; }
    uint64_t totalTokens() const { return totalInputTokens + totalOutputTokens; }
};

struct CursorSnapshot {
    PeriodUsage usage;
    std::optional<std::string> planName;
    std::optional<std::string> email;
    std::optional<std::string> membership;
    CursorTokenSource tokenSource = CursorTokenSource::None;
    std::optional<CursorPoolBreakdown> breakdown;
    /// Input + output tokens for the local day, from a ranged usage query. Empty until that query returns.
    std::optional<uint64_t> todayTokens;
    int64_t fetchedAtUnix = 0;

    std::optional<double> autoPercent() const {
        return usage.planUsage ? usage.planUsage->autoPercentUsed : std::nullopt;
    }
    std::optional<double> apiPercent() const {
        return usage.planUsage ? usage.planUsage->apiPercentUsed : std::nullopt;
    }

    std::optional<std::string> compactPercentTitle() const;
    std::string subtitle() const;
};

class CursorProvider {
public:
    explicit CursorProvider(const ConfigStore& store) : auth_(store) {}

    const CursorAPI& api() const { return api_; }
    const CursorAuth& auth() const { return auth_; }

    static bool isCursorPoolModel(const std::string& name, std::optional<int> tier,
                                  const std::unordered_set<std::string>& autoBucket);
    static std::optional<CursorPoolBreakdown> computeBreakdown(
        const PeriodUsage& usage, const AggregatedUsageEventsResponse& agg);

private:
    CursorAPI api_;
    CursorAuth auth_;
};

} // namespace gg
