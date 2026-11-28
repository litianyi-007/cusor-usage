#pragma once

#include "Core/ConfigStore.h"
#include "Providers/Antigravity/AntigravityCLIClient.h"
#include "Providers/Antigravity/AntigravityLocalHistory.h"

namespace gg {

class AntigravityProvider {
public:
    explicit AntigravityProvider(const ConfigStore& store) : cli_(store) {}

    AntigravityLocalHistorySnapshot scanLocalHistory() { return history_.scan(); }
    ApiResult<AntigravityQuotaSnapshot> fetchQuotaSummary(const std::string& customOverride = {}) {
        return cli_.fetchQuotaSummary(customOverride);
    }
    std::optional<AntigravityCreditsInfo> fetchCredits(const std::string& customOverride = {}) {
        return cli_.fetchCredits(customOverride);
    }
    std::optional<std::string> resolvedCLIPath(const std::string& customOverride = {}) const {
        return cli_.resolveBinaryPath(customOverride);
    }

private:
    AntigravityCLIClient cli_;
    AntigravityLocalHistory history_;
};

} // namespace gg
