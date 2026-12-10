#include "Providers/Cursor/CursorAPI.h"
#include "Core/Formatting.h"
#include "Core/Json.h"

#include <windows.h>
#include <winhttp.h>

#include <algorithm>
#include <vector>

namespace gg {

std::string AggregationRow::modelLabel() const {
    std::string raw;
    if (modelIntent && !modelIntent->empty()) raw = *modelIntent;
    else if (model && !model->empty()) raw = *model;
    raw = Formatting::trim(raw);
    return raw.empty() ? "unknown" : raw;
}

namespace {

struct ScopedWinHttp {
    HINTERNET h = nullptr;
    explicit ScopedWinHttp(HINTERNET handle = nullptr) : h(handle) {}
    ~ScopedWinHttp() { if (h) WinHttpCloseHandle(h); }
    ScopedWinHttp(const ScopedWinHttp&) = delete;
    ScopedWinHttp& operator=(const ScopedWinHttp&) = delete;
    operator HINTERNET() const { return h; }
    explicit operator bool() const { return h != nullptr; }
};

std::string winErrorMessage(DWORD err) {
    if (err == ERROR_WINHTTP_TIMEOUT) return "请求超时";
    if (err == ERROR_WINHTTP_NAME_NOT_RESOLVED) return "DNS 解析失败";
    if (err == ERROR_WINHTTP_CANNOT_CONNECT) return "无法连接到 api2.cursor.sh";
    if (err == ERROR_WINHTTP_SECURE_FAILURE) return "TLS 安全连接失败";
    return "WinHTTP 错误 (" + std::to_string(err) + ")";
}

} // namespace

CursorAPI::HttpResponse CursorAPI::postConnectJson(const std::wstring& path, const std::string& token, int timeoutMs,
                                                   std::string_view body) const {
    HttpResponse resp;

    ScopedWinHttp session(WinHttpOpen(
        L"ggusage-windows/1.0",
        WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
        WINHTTP_NO_PROXY_NAME,
        WINHTTP_NO_PROXY_BYPASS,
        0));
    if (!session) {
        resp.transportError = winErrorMessage(GetLastError());
        return resp;
    }

    WinHttpSetTimeouts(session, timeoutMs, timeoutMs, timeoutMs, timeoutMs);

    ScopedWinHttp connect(WinHttpConnect(session, L"api2.cursor.sh", INTERNET_DEFAULT_HTTPS_PORT, 0));
    if (!connect) {
        resp.transportError = winErrorMessage(GetLastError());
        return resp;
    }

    ScopedWinHttp request(WinHttpOpenRequest(
        connect,
        L"POST",
        path.c_str(),
        nullptr,
        WINHTTP_NO_REFERER,
        WINHTTP_DEFAULT_ACCEPT_TYPES,
        WINHTTP_FLAG_SECURE));
    if (!request) {
        resp.transportError = winErrorMessage(GetLastError());
        return resp;
    }

    for (unsigned char c : token) {
        if (c <= 0x1F || c == 0x7F) {
            resp.transportError = "Token 格式无效";
            return resp;
        }
    }

    DWORD redirectPolicy = WINHTTP_OPTION_REDIRECT_POLICY_NEVER;
    WinHttpSetOption(request, WINHTTP_OPTION_REDIRECT_POLICY, &redirectPolicy, sizeof(redirectPolicy));

    std::wstring headers =
        L"Authorization: Bearer " + Formatting::toWide(token) + L"\r\n"
        L"Content-Type: application/json\r\n"
        L"Connect-Protocol-Version: 1\r\n"
        L"Accept: application/json\r\n";

    if (body.empty()) body = "{}";
    BOOL sent = WinHttpSendRequest(
            request,
            headers.c_str(),
            static_cast<DWORD>(headers.size()),
            const_cast<char*>(body.data()),
            static_cast<DWORD>(body.size()),
            static_cast<DWORD>(body.size()),
            0);
    if (!headers.empty()) {
        SecureZeroMemory(headers.data(), headers.size() * sizeof(wchar_t));
    }
    if (!sent) {
        resp.transportError = winErrorMessage(GetLastError());
        return resp;
    }

    if (!WinHttpReceiveResponse(request, nullptr)) {
        resp.transportError = winErrorMessage(GetLastError());
        return resp;
    }

    DWORD statusCode = 0;
    DWORD statusLen = sizeof(statusCode);
    WinHttpQueryHeaders(
        request,
        WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
        WINHTTP_HEADER_NAME_BY_INDEX,
        &statusCode,
        &statusLen,
        WINHTTP_NO_HEADER_INDEX);
    resp.statusCode = static_cast<int>(statusCode);

    static constexpr size_t kMaxBody = 4 * 1024 * 1024;
    for (;;) {
        DWORD avail = 0;
        if (!WinHttpQueryDataAvailable(request, &avail)) {
            resp.transportError = winErrorMessage(GetLastError());
            return resp;
        }
        if (avail == 0) break;
        DWORD toRead = static_cast<DWORD>(std::min<size_t>(avail, 65536));
        std::string chunk(toRead, '\0');
        DWORD readBytes = 0;
        if (!WinHttpReadData(request, chunk.data(), toRead, &readBytes)) {
            resp.transportError = winErrorMessage(GetLastError());
            return resp;
        }
        if (readBytes == 0) break;
        if (resp.body.size() < kMaxBody) {
            size_t take = std::min<size_t>(readBytes, kMaxBody - resp.body.size());
            resp.body.append(chunk.data(), take);
        }
    }

    return resp;
}

ApiResult<PeriodUsage> CursorAPI::fetchPeriodUsage(const std::string& token, int timeoutMs) const {
    ApiResult<PeriodUsage> result;
    auto http = postConnectJson(L"/aiserver.v1.DashboardService/GetCurrentPeriodUsage", token, timeoutMs);
    if (!http.transportError.empty()) {
        result.error = http.transportError;
        return result;
    }
    if (http.statusCode < 200 || http.statusCode >= 300) {
        if (http.statusCode == 401) {
            result.error = "Token 无效或已过期（HTTP 401）。请在设置中更新 accessToken 或点击“自动读取本地”。";
            return result;
        }
        std::string detail = http.body.substr(0, 120);
        if (auto errJson = JsonValue::parse(http.body)) {
            if (auto m = errJson->getString("message"); m && !m->empty()) {
                detail = m->substr(0, 120);
            }
        }
        result.error = "HTTP " + std::to_string(http.statusCode) + " " + detail;
        return result;
    }

    auto root = JsonValue::parse(http.body);
    if (!root || !root->isObject()) {
        result.error = "响应不是合法 JSON";
        return result;
    }

    PeriodUsage pu;
    pu.billingCycleStart = root->getString("billingCycleStart");
    pu.billingCycleEnd = root->getString("billingCycleEnd");
    pu.displayMessage = root->getString("displayMessage");
    pu.enabled = root->getBool("enabled");

    if (const auto* abm = root->get("autoBucketModels"); abm && abm->asArray()) {
        for (const auto& item : *abm->asArray()) {
            if (auto s = item.asString()) pu.autoBucketModels.push_back(*s);
        }
    }

    if (const auto* plan = root->get("planUsage"); plan && plan->isObject()) {
        PlanUsage u;
        u.totalSpend = plan->getDouble("totalSpend");
        u.includedSpend = plan->getDouble("includedSpend");
        u.bonusSpend = plan->getDouble("bonusSpend");
        u.remaining = plan->getDouble("remaining");
        u.limit = plan->getDouble("limit");
        u.remainingBonus = plan->getBool("remainingBonus");
        u.bonusTooltip = plan->getString("bonusTooltip");
        u.autoPercentUsed = plan->getDouble("autoPercentUsed");
        u.apiPercentUsed = plan->getDouble("apiPercentUsed");
        u.totalPercentUsed = plan->getDouble("totalPercentUsed");
        pu.planUsage = std::move(u);
    }

    if (const auto* sl = root->get("spendLimitUsage"); sl && sl->isObject()) {
        SpendLimitUsage s;
        s.pooledLimit = sl->getDouble("pooledLimit");
        s.pooledUsed = sl->getDouble("pooledUsed");
        s.pooledRemaining = sl->getDouble("pooledRemaining");
        s.individualLimit = sl->getDouble("individualLimit");
        s.individualUsed = sl->getDouble("individualUsed");
        s.individualRemaining = sl->getDouble("individualRemaining");
        s.limitType = sl->getString("limitType");
        pu.spendLimitUsage = std::move(s);
    }

    result.value = std::move(pu);
    return result;
}

std::optional<PlanInfo> CursorAPI::fetchPlanInfo(const std::string& token, int timeoutMs) const {
    auto http = postConnectJson(L"/aiserver.v1.DashboardService/GetPlanInfo", token, timeoutMs);
    if (!http.transportError.empty() || http.statusCode < 200 || http.statusCode >= 300) {
        return std::nullopt;
    }
    auto root = JsonValue::parse(http.body);
    if (!root) return std::nullopt;
    const auto* pi = root->get("planInfo");
    if (!pi || !pi->isObject()) return std::nullopt;

    PlanInfo info;
    info.planName = pi->getString("planName");
    info.includedAmountCents = pi->getDouble("includedAmountCents");
    info.price = pi->getString("price");
    info.billingCycleEnd = pi->getString("billingCycleEnd");
    info.planOwner = pi->getString("planOwner");
    return info;
}

std::optional<AggregatedUsageEventsResponse> CursorAPI::fetchAggregatedUsageEvents(
    const std::string& token, int timeoutMs, std::optional<int64_t> startMs, std::optional<int64_t> endMs) const {
    std::string body = "{}";
    if (startMs && endMs && *endMs > *startMs) {
        body = "{\"startDate\":" + std::to_string(*startMs) + ",\"endDate\":" + std::to_string(*endMs) + "}";
    }
    auto http = postConnectJson(L"/aiserver.v1.DashboardService/GetAggregatedUsageEvents", token, timeoutMs, body);
    if (!http.transportError.empty() || http.statusCode < 200 || http.statusCode >= 300) {
        return std::nullopt;
    }
    auto root = JsonValue::parse(http.body);
    if (!root || !root->isObject()) return std::nullopt;

    AggregatedUsageEventsResponse out;
    out.totalInputTokens = root->getString("totalInputTokens");
    out.totalOutputTokens = root->getString("totalOutputTokens");
    out.totalCostCents = root->getDouble("totalCostCents");

    if (const auto* arr = root->get("aggregations"); arr && arr->asArray()) {
        for (const auto& elem : *arr->asArray()) {
            if (!elem.isObject()) continue;
            AggregationRow row;
            row.modelIntent = elem.getString("modelIntent");
            row.model = elem.getString("model");
            row.inputTokens = elem.getString("inputTokens");
            row.outputTokens = elem.getString("outputTokens");
            row.cacheWriteTokens = elem.getString("cacheWriteTokens");
            row.cacheReadTokens = elem.getString("cacheReadTokens");
            row.totalCents = elem.getDouble("totalCents");
            row.tier = elem.getInt("tier");
            out.aggregations.push_back(std::move(row));
        }
    }
    return out;
}

} // namespace gg
