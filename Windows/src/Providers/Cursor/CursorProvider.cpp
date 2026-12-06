#include "Providers/Cursor/CursorProvider.h"
#include "Core/Formatting.h"

#include <algorithm>
#include <cstdlib>

namespace gg {

std::optional<std::string> CursorSnapshot::compactPercentTitle() const {
    // Collapsed floating pill / tray summary: strictly first-party Grok pool only.
    auto a = autoPercent();
    if (!a) return std::nullopt;
    return Formatting::percent0(*a);
}

std::string CursorSnapshot::subtitle() const {
    std::vector<std::string> parts;
    if (membership && !membership->empty()) {
        std::string cap = Formatting::capitalize(*membership);
        if (!planName || _stricmp(planName->c_str(), cap.c_str()) != 0) {
            parts.push_back(cap);
        }
    }
    if (planName && !planName->empty()) parts.push_back(*planName);
    if (email && !email->empty()) parts.push_back(*email);
    if (parts.empty()) parts.push_back(cursorTokenSourceText(tokenSource));

    std::string out;
    for (size_t i = 0; i < parts.size(); ++i) {
        if (i > 0) out += " · ";
        out += parts[i];
    }
    return out;
}

bool CursorProvider::isCursorPoolModel(const std::string& name, std::optional<int> tier,
                                       const std::unordered_set<std::string>& autoBucket) {
    if (tier) return *tier == 2;
    if (autoBucket.count(name) > 0) return true;
    std::string lower = Formatting::toLower(name);
    static constexpr const char* kPrefixes[] = {"cursor-", "composer", "vega", "grok"};
    for (const char* p : kPrefixes) {
        if (lower.rfind(p, 0) == 0) return true;
    }
    return false;
}

namespace {
uint64_t parseU64(const std::optional<std::string>& s) {
    if (!s || s->empty()) return 0;
    return std::strtoull(s->c_str(), nullptr, 10);
}
} // namespace

std::optional<CursorPoolBreakdown> CursorProvider::computeBreakdown(
    const PeriodUsage& usage, const AggregatedUsageEventsResponse& agg) {
    if (agg.aggregations.empty()) return std::nullopt;

    std::unordered_set<std::string> autoSet(usage.autoBucketModels.begin(), usage.autoBucketModels.end());
    CursorPoolBreakdown out;
    uint64_t aggInput = 0;
    uint64_t aggOutput = 0;

    for (const auto& row : agg.aggregations) {
        std::string name = row.modelLabel();
        double cents = row.totalCents.value_or(0.0);
        if (isCursorPoolModel(name, row.tier, autoSet)) {
            out.cursorCents += cents;
        } else {
            out.otherCents += cents;
        }
        out.topModels.push_back({name, cents});
        aggInput += parseU64(row.inputTokens);
        aggOutput += parseU64(row.outputTokens);
    }

    std::sort(out.topModels.begin(), out.topModels.end(),
              [](const CursorModelSpend& a, const CursorModelSpend& b) { return a.cents > b.cents; });
    if (out.topModels.size() > 5) out.topModels.resize(5);

    uint64_t totalIn = parseU64(agg.totalInputTokens);
    uint64_t totalOut = parseU64(agg.totalOutputTokens);
    out.totalInputTokens = totalIn > 0 ? totalIn : aggInput;
    out.totalOutputTokens = totalOut > 0 ? totalOut : aggOutput;
    return out;
}

} // namespace gg
