#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace gg {

struct PlanUsage {
    std::optional<double> totalSpend;
    std::optional<double> includedSpend;
    std::optional<double> bonusSpend;
    std::optional<double> remaining;
    std::optional<double> limit;
    std::optional<bool> remainingBonus;
    std::optional<std::string> bonusTooltip;
    std::optional<double> autoPercentUsed;
    std::optional<double> apiPercentUsed;
    std::optional<double> totalPercentUsed;
};

struct SpendLimitUsage {
    std::optional<double> pooledLimit;
    std::optional<double> pooledUsed;
    std::optional<double> pooledRemaining;
    std::optional<double> individualLimit;
    std::optional<double> individualUsed;
    std::optional<double> individualRemaining;
    std::optional<std::string> limitType;
};

struct PeriodUsage {
    std::optional<std::string> billingCycleStart;
    std::optional<std::string> billingCycleEnd;
    std::optional<PlanUsage> planUsage;
    std::optional<SpendLimitUsage> spendLimitUsage;
    std::optional<std::string> displayMessage;
    std::optional<bool> enabled;
    std::vector<std::string> autoBucketModels;
};

struct PlanInfo {
    std::optional<std::string> planName;
    std::optional<double> includedAmountCents;
    std::optional<std::string> price;
    std::optional<std::string> billingCycleEnd;
    std::optional<std::string> planOwner;
};

struct AggregationRow {
    std::optional<std::string> modelIntent;
    std::optional<std::string> model;
    std::optional<std::string> inputTokens;
    std::optional<std::string> outputTokens;
    std::optional<std::string> cacheWriteTokens;
    std::optional<std::string> cacheReadTokens;
    std::optional<double> totalCents;
    std::optional<int> tier;

    std::string modelLabel() const;
};

struct AggregatedUsageEventsResponse {
    std::vector<AggregationRow> aggregations;
    std::optional<std::string> totalInputTokens;
    std::optional<std::string> totalOutputTokens;
    std::optional<double> totalCostCents;
};

template <typename T>
struct ApiResult {
    std::optional<T> value;
    std::string error;
    bool ok() const { return value.has_value(); }
};

/// Native WinHTTP Connect RPC v1 (JSON over HTTPS) client for api2.cursor.sh
class CursorAPI {
public:
    ApiResult<PeriodUsage> fetchPeriodUsage(const std::string& token, int timeoutMs = 25000) const;
    std::optional<PlanInfo> fetchPlanInfo(const std::string& token, int timeoutMs = 15000) const;
    std::optional<AggregatedUsageEventsResponse> fetchAggregatedUsageEvents(
        const std::string& token, int timeoutMs = 20000,
        std::optional<int64_t> startMs = std::nullopt,
        std::optional<int64_t> endMs = std::nullopt) const;

private:
    struct HttpResponse {
        int statusCode = 0;
        std::string body;
        std::string transportError;
    };

    HttpResponse postConnectJson(const std::wstring& path, const std::string& token, int timeoutMs,
                                 std::string_view body = "{}") const;
};

} // namespace gg
