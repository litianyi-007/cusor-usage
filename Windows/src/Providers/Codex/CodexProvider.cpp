#include "Providers/Codex/CodexProvider.h"
#include "Core/Diagnostics.h"
#include "Core/Formatting.h"
#include "Core/Json.h"

#include <windows.h>
#include <wincrypt.h>
#include <winhttp.h>
#include <winsqlite/winsqlite3.h>

#include <algorithm>
#include <cmath>
#include <fstream>
#include <sstream>
#include <vector>

namespace gg {

namespace {

bool fileExists(const std::wstring& path) {
    DWORD attrs = GetFileAttributesW(path.c_str());
    return attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_DIRECTORY) == 0;
}

bool dirExists(const std::wstring& path) {
    DWORD attrs = GetFileAttributesW(path.c_str());
    return attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_DIRECTORY) != 0;
}

std::wstring getEnvVar(const wchar_t* name) {
    DWORD needed = GetEnvironmentVariableW(name, nullptr, 0);
    if (needed == 0) return {};
    std::wstring val(needed, L'\0');
    DWORD got = GetEnvironmentVariableW(name, val.data(), needed);
    if (got == 0) return {};
    val.resize(got);
    return val;
}

std::wstring expandPath(const std::string& raw) {
    std::string s = Formatting::trim(raw);
    if (s.empty()) return {};
    if (s[0] == '~' && (s.size() == 1 || s[1] == '/' || s[1] == '\\')) {
        std::wstring home = getEnvVar(L"USERPROFILE");
        if (!home.empty()) {
            std::string rest = s.substr(1);
            std::replace(rest.begin(), rest.end(), '/', '\\');
            return home + Formatting::toWide(rest);
        }
    }
    std::wstring w = Formatting::toWide(s);
    wchar_t expanded[MAX_PATH * 2]{};
    DWORD n = ExpandEnvironmentStringsW(w.c_str(), expanded, static_cast<DWORD>(std::size(expanded)));
    if (n > 0 && n < std::size(expanded)) return std::wstring(expanded);
    return w;
}

std::string labelForWindowSeconds(int64_t secs, const std::string& fallback = "配额窗口") {
    if (secs <= 0) return fallback;
    if (secs >= 500'000 && secs <= 700'000) return "每周配额";
    if (secs >= 14'400 && secs <= 21'600) return "5h 窗口";
    if (secs >= 82'000 && secs <= 92'000) return "24h 窗口";
    if (secs >= 86'400) {
        int64_t days = (secs + 43'200) / 86'400;
        return std::to_string(days) + "天配额";
    }
    int64_t hours = std::max<int64_t>(1, (secs + 1800) / 3600);
    return std::to_string(hours) + "h 窗口";
}

bool hasHttpControlChars(std::string_view s) {
    for (unsigned char c : s) {
        if (c <= 0x1F || c == 0x7F) return true;
    }
    return false;
}

std::optional<std::string> base64UrlDecode(std::string_view input) {
    if (input.empty() || input.size() > 65536) return std::nullopt;
    std::string b64(input);
    for (char& c : b64) {
        if (c == '-') c = '+';
        else if (c == '_') c = '/';
    }
    while (b64.size() % 4 != 0) b64.push_back('=');

    DWORD binLen = 0;
    if (!CryptStringToBinaryA(b64.c_str(), static_cast<DWORD>(b64.size()), CRYPT_STRING_BASE64,
                              nullptr, &binLen, nullptr, nullptr) || binLen == 0) {
        return std::nullopt;
    }
    std::string out(binLen, '\0');
    if (!CryptStringToBinaryA(b64.c_str(), static_cast<DWORD>(b64.size()), CRYPT_STRING_BASE64,
                              reinterpret_cast<BYTE*>(out.data()), &binLen, nullptr, nullptr)) {
        return std::nullopt;
    }
    out.resize(binLen);
    return out;
}

void extractJwtClaims(const std::string& idToken, std::optional<std::string>& outEmail, std::optional<std::string>& outPlan) {
    size_t dot1 = idToken.find('.');
    if (dot1 == std::string::npos) return;
    size_t dot2 = idToken.find('.', dot1 + 1);
    if (dot2 == std::string::npos || dot2 <= dot1 + 1) return;
    auto decoded = base64UrlDecode(std::string_view(idToken).substr(dot1 + 1, dot2 - dot1 - 1));
    if (!decoded) return;
    auto json = JsonValue::parse(*decoded);
    if (!json || !json->isObject()) return;
    if (auto em = json->getString("email"); em && !em->empty()) outEmail = *em;
    if (const auto* authObj = json->get("https://api.openai.com/auth"); authObj && authObj->isObject()) {
        if (auto pt = authObj->getString("chatgpt_plan_type"); pt && !pt->empty()) outPlan = *pt;
    }
}

struct ScopedWinHttp {
    HINTERNET h = nullptr;
    explicit ScopedWinHttp(HINTERNET handle = nullptr) : h(handle) {}
    ~ScopedWinHttp() { if (h) WinHttpCloseHandle(h); }
    ScopedWinHttp(const ScopedWinHttp&) = delete;
    ScopedWinHttp& operator=(const ScopedWinHttp&) = delete;
    operator HINTERNET() const { return h; }
    explicit operator bool() const { return h != nullptr; }
};

std::optional<CodexQuotaWindow> parseWhamWindow(const JsonValue* obj, const std::string& prefix = "") {
    if (!obj || !obj->isObject()) return std::nullopt;
    auto used = obj->getDouble("used_percent");
    if (!used) return std::nullopt;

    CodexQuotaWindow w;
    w.usedPercent = Formatting::clampPercent(*used);
    w.windowSeconds = obj->getInt("limit_window_seconds").value_or(0);
    if (auto ra = obj->getDouble("reset_at"); ra && *ra > 946'684'800.0) {
        w.resetAtUnix = static_cast<int64_t>(*ra);
    }
    if (auto ras = obj->getDouble("reset_after_seconds"); ras && *ras > 0.0) {
        w.resetAfterSec = static_cast<int64_t>(*ras);
    }
    std::string baseLabel = labelForWindowSeconds(w.windowSeconds);
    w.label = prefix.empty() ? baseLabel : (prefix + " · " + baseLabel);
    return w;
}

std::string toSqliteImmutableUri(const std::wstring& path) {
    std::string utf8 = Formatting::toUtf8(path);
    std::string uri = "file:///";
    for (unsigned char c : utf8) {
        if (c == '\\') uri.push_back('/');
        else if (c == '?' || c == '#' || c == '%' || c == ' ') {
            char buf[4];
            std::snprintf(buf, sizeof(buf), "%%%02X", c);
            uri += buf;
        } else {
            uri.push_back(static_cast<char>(c));
        }
    }
    uri += "?immutable=1";
    return uri;
}

struct FileStatInfo {
    bool exists = false;
    uint64_t size = 0;
    uint64_t mtime = 0;
};

FileStatInfo statFile(const std::wstring& path) {
    FileStatInfo st;
    WIN32_FILE_ATTRIBUTE_DATA data{};
    if (!GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &data)) return st;
    if (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) return st;
    st.exists = true;
    st.size = (static_cast<uint64_t>(data.nFileSizeHigh) << 32) | data.nFileSizeLow;
    st.mtime = (static_cast<uint64_t>(data.ftLastWriteTime.dwHighDateTime) << 32) | data.ftLastWriteTime.dwLowDateTime;
    return st;
}

std::wstring findLatestStateDb(const std::wstring& codexHome) {
    std::wstring pattern = codexHome + L"\\state_*.sqlite";
    WIN32_FIND_DATAW fd{};
    HANDLE hFind = FindFirstFileW(pattern.c_str(), &fd);
    if (hFind == INVALID_HANDLE_VALUE) return {};

    std::wstring bestPath;
    uint64_t bestMtime = 0;
    int bestNum = -1;
    do {
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
        std::wstring name(fd.cFileName);
        int num = 0;
        if (swscanf_s(name.c_str(), L"state_%d.sqlite", &num) == 1) {
            uint64_t mt = (static_cast<uint64_t>(fd.ftLastWriteTime.dwHighDateTime) << 32) | fd.ftLastWriteTime.dwLowDateTime;
            if (num > bestNum || (num == bestNum && mt > bestMtime)) {
                bestNum = num;
                bestMtime = mt;
                bestPath = codexHome + L"\\" + name;
            }
        }
    } while (FindNextFileW(hFind, &fd));
    FindClose(hFind);
    return bestPath;
}

void findNewestJsonlRecursive(const std::wstring& dir, int depth, std::wstring& bestPath, uint64_t& bestMtime) {
    if (depth > 4) return;
    std::wstring pattern = dir + L"\\*";
    WIN32_FIND_DATAW fd{};
    HANDLE hFind = FindFirstFileW(pattern.c_str(), &fd);
    if (hFind == INVALID_HANDLE_VALUE) return;
    do {
        if (wcscmp(fd.cFileName, L".") == 0 || wcscmp(fd.cFileName, L"..") == 0) continue;
        std::wstring child = dir + L"\\" + fd.cFileName;
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            findNewestJsonlRecursive(child, depth + 1, bestPath, bestMtime);
        } else {
            std::wstring name(fd.cFileName);
            if (name.size() > 6 && _wcsicmp(name.c_str() + name.size() - 6, L".jsonl") == 0) {
                uint64_t mt = (static_cast<uint64_t>(fd.ftLastWriteTime.dwHighDateTime) << 32) | fd.ftLastWriteTime.dwLowDateTime;
                if (mt > bestMtime) {
                    bestMtime = mt;
                    bestPath = child;
                }
            }
        }
    } while (FindNextFileW(hFind, &fd));
    FindClose(hFind);
}

std::string urlEncodePathParam(std::string_view s) {
    std::string out;
    out.reserve(s.size());
    for (unsigned char c : s) {
        if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
            (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.') {
            out.push_back(static_cast<char>(c));
        } else {
            char buf[4];
            std::snprintf(buf, sizeof(buf), "%%%02X", c);
            out += buf;
        }
    }
    return out;
}

std::optional<CodexSubscriptionInfo> fetchSubscriptionInfo(HINTERNET connect, const LocalCodexAuth& auth) {
    if (!connect || auth.accountId.empty()) return std::nullopt;
    std::wstring path = L"/backend-api/subscriptions?account_id=" +
                        Formatting::toWide(urlEncodePathParam(auth.accountId));
    ScopedWinHttp req(WinHttpOpenRequest(
        connect, L"GET", path.c_str(),
        nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE));
    if (!req) return std::nullopt;

    DWORD redirectPolicy = WINHTTP_OPTION_REDIRECT_POLICY_NEVER;
    WinHttpSetOption(req, WINHTTP_OPTION_REDIRECT_POLICY, &redirectPolicy, sizeof(redirectPolicy));

    std::wstring headers =
        L"Authorization: Bearer " + Formatting::toWide(auth.accessToken) + L"\r\n"
        L"Accept: application/json\r\n"
        L"ChatGPT-Account-Id: " + Formatting::toWide(auth.accountId) + L"\r\n";

    BOOL sent = WinHttpSendRequest(req, headers.c_str(), static_cast<DWORD>(headers.size()),
                                   WINHTTP_NO_REQUEST_DATA, 0, 0, 0);
    if (!headers.empty()) {
        SecureZeroMemory(headers.data(), headers.size() * sizeof(wchar_t));
    }
    if (!sent || !WinHttpReceiveResponse(req, nullptr)) return std::nullopt;

    DWORD statusCode = 0;
    DWORD statusLen = sizeof(statusCode);
    WinHttpQueryHeaders(req, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                        WINHTTP_HEADER_NAME_BY_INDEX, &statusCode, &statusLen, WINHTTP_NO_HEADER_INDEX);
    if (statusCode < 200 || statusCode >= 300) return std::nullopt;

    std::string body;
    constexpr size_t kMaxBody = 256 * 1024;
    for (;;) {
        DWORD avail = 0;
        if (!WinHttpQueryDataAvailable(req, &avail) || avail == 0) break;
        DWORD toRead = static_cast<DWORD>(std::min<size_t>(avail, 16384));
        std::string chunk(toRead, '\0');
        DWORD readBytes = 0;
        if (!WinHttpReadData(req, chunk.data(), toRead, &readBytes) || readBytes == 0) break;
        if (body.size() < kMaxBody) {
            body.append(chunk.data(), std::min<size_t>(readBytes, kMaxBody - body.size()));
        }
    }

    auto root = JsonValue::parse(body);
    if (!root || !root->isObject()) return std::nullopt;
    const auto* ent = root->get("entitlement");
    if (!ent || !ent->isObject()) ent = &(*root);

    CodexSubscriptionInfo info;
    info.hasActiveSubscription = ent->getBool("has_active_subscription").value_or(false);
    info.billingPeriod = ent->getString("billing_period").value_or("");
    info.renewsAtUnix = Formatting::parseISO8601(ent->getString("renews_at"));
    info.expiresAtUnix = Formatting::parseISO8601(ent->getString("expires_at"));
    info.cancelsAtUnix = Formatting::parseISO8601(ent->getString("cancels_at"));
    info.isDelinquent = ent->getBool("is_delinquent").value_or(false);
    if (!info.hasRenewalDate()) return std::nullopt;
    return info;
}

} // namespace

std::string CodexSnapshot::planDisplayName() const {
    if (!planType || planType->empty()) return "ChatGPT";
    std::string lower = Formatting::toLower(*planType);
    if (lower == "prolite") return "Pro Lite";
    if (lower == "pro") return "Pro";
    if (lower == "plus") return "Plus";
    if (lower == "team") return "Team";
    if (lower == "enterprise") return "Enterprise";
    if (lower == "business") return "Business";
    if (lower == "free") return "Free";
    return Formatting::capitalize(*planType);
}

std::string CodexSnapshot::subtitle() const {
    std::string out = planDisplayName();
    if (email && !email->empty()) {
        out += " · " + *email;
    }
    if (fromLocalFallback) {
        out += " (本地缓存)";
    }
    return out;
}

std::optional<std::string> CodexSnapshot::compactRemainingTitle() const {
    if (primaryWindow && secondaryWindow) {
        return "余" + Formatting::percent0(primaryWindow->remainingPercent()) + "/" +
               Formatting::percent0(secondaryWindow->remainingPercent());
    }
    if (primaryWindow) {
        return "余" + Formatting::percent0(primaryWindow->remainingPercent());
    }
    if (secondaryWindow) {
        return "余" + Formatting::percent0(secondaryWindow->remainingPercent());
    }
    return std::nullopt;
}

std::wstring CodexProvider::resolveCodexHomeDir(const std::string& customOverride) const {
    std::string custom = Formatting::trim(customOverride);
    if (custom.empty()) {
        custom = Formatting::trim(store_.loadSettings().customCodexPath);
    }
    if (!custom.empty()) {
        std::wstring expanded = expandPath(custom);
        // Allow user to select either the .codex folder OR auth.json directly
        if (fileExists(expanded)) {
            size_t sep = expanded.find_last_of(L"\\/");
            if (sep != std::wstring::npos) return expanded.substr(0, sep);
        }
        if (dirExists(expanded)) return expanded;
        return expanded;
    }

    std::wstring envHome = getEnvVar(L"CODEX_HOME");
    if (!envHome.empty() && dirExists(envHome)) {
        return envHome;
    }

    std::wstring userProfile = getEnvVar(L"USERPROFILE");
    if (!userProfile.empty()) {
        return userProfile + L"\\.codex";
    }
    return L".codex";
}

std::optional<std::string> CodexProvider::resolvedAuthPath(const std::string& customOverride) const {
    std::wstring dir = resolveCodexHomeDir(customOverride);
    std::wstring authPath = dir + L"\\auth.json";
    if (fileExists(authPath)) {
        return Formatting::toUtf8(authPath);
    }
    return std::nullopt;
}

std::optional<LocalCodexAuth> CodexProvider::readLocalAuth(const std::string& customOverride) const {
    std::wstring dir = resolveCodexHomeDir(customOverride);
    std::wstring authPath = dir + L"\\auth.json";
    auto st = statFile(authPath);
    constexpr uint64_t kMaxAuthBytes = 256 * 1024;
    if (!st.exists || st.size == 0 || st.size > kMaxAuthBytes) return std::nullopt;

    std::ifstream ifs(authPath, std::ios::binary);
    if (!ifs) return std::nullopt;
    std::string raw(static_cast<size_t>(st.size), '\0');
    ifs.read(raw.data(), static_cast<std::streamsize>(raw.size()));
    std::streamsize got = ifs.gcount();
    if (got <= 0) {
        SecureZeroMemory(raw.data(), raw.size());
        return std::nullopt;
    }
    raw.resize(static_cast<size_t>(got));

    auto root = JsonValue::parse(raw);
    SecureZeroMemory(raw.data(), raw.size());
    if (!root || !root->isObject()) return std::nullopt;

    LocalCodexAuth out;
    out.authFilePath = Formatting::toUtf8(authPath);
    out.authMode = root->getString("auth_mode").value_or("");

    if (const auto* tokens = root->get("tokens"); tokens && tokens->isObject()) {
        out.accessToken = Formatting::trim(tokens->getString("access_token").value_or(""));
        out.accountId = Formatting::trim(tokens->getString("account_id").value_or(""));
        if (auto idTok = tokens->getString("id_token"); idTok && !idTok->empty()) {
            extractJwtClaims(*idTok, out.email, out.planType);
            SecureZeroMemory(idTok->data(), idTok->size());
        }
    }
    if (out.accessToken.empty() || hasHttpControlChars(out.accessToken) || hasHttpControlChars(out.accountId)) {
        return std::nullopt;
    }
    return out;
}

std::optional<CodexSnapshot> CodexProvider::readLatestSessionRateLimitFallback(
    const std::wstring& codexHome,
    const std::optional<LocalCodexAuth>& auth) const {
    std::wstring sessDir = codexHome + L"\\sessions";
    if (!dirExists(sessDir)) return std::nullopt;

    std::wstring newest;
    uint64_t newestMtime = 0;
    findNewestJsonlRecursive(sessDir, 0, newest, newestMtime);
    if (newest.empty()) return std::nullopt;

    std::ifstream ifs(newest, std::ios::binary | std::ios::ate);
    if (!ifs) return std::nullopt;
    std::streamoff fileSize = ifs.tellg();
    if (fileSize <= 0) return std::nullopt;

    // Read only tail 256 KB for <1ms fallback even on 80MB+ rollout files
    constexpr std::streamoff kTailBytes = 256 * 1024;
    std::streamoff startPos = std::max<std::streamoff>(0, fileSize - kTailBytes);
    ifs.seekg(startPos, std::ios::beg);
    std::string chunk(static_cast<size_t>(fileSize - startPos), '\0');
    ifs.read(chunk.data(), static_cast<std::streamsize>(chunk.size()));

    // Scan lines backwards for the latest token_count with rate_limits
    size_t pos = chunk.size();
    while (pos > 0) {
        size_t nl = chunk.rfind('\n', pos - 1);
        size_t lineStart = (nl == std::string::npos) ? 0 : (nl + 1);
        std::string_view line(chunk.data() + lineStart, pos - lineStart);
        pos = (nl == std::string::npos) ? 0 : nl;

        if (line.find("\"token_count\"") == std::string_view::npos ||
            line.find("\"rate_limits\"") == std::string_view::npos) {
            continue;
        }
        auto parsed = JsonValue::parse(line);
        if (!parsed) continue;
        const auto* payload = parsed->get("payload");
        const auto* rl = payload ? payload->get("rate_limits") : nullptr;
        if (!rl || !rl->isObject()) continue;

        auto parseSessionWin = [](const JsonValue* wObj) -> std::optional<CodexQuotaWindow> {
            if (!wObj || !wObj->isObject()) return std::nullopt;
            auto used = wObj->getDouble("used_percent");
            if (!used) return std::nullopt;
            CodexQuotaWindow w;
            w.usedPercent = Formatting::clampPercent(*used);
            int64_t mins = wObj->getInt("window_minutes").value_or(0);
            w.windowSeconds = mins * 60LL;
            w.label = labelForWindowSeconds(w.windowSeconds);
            if (auto ra = wObj->getDouble("resets_at"); ra && *ra > 946'684'800.0) {
                w.resetAtUnix = static_cast<int64_t>(*ra);
            }
            return w;
        };

        CodexSnapshot snap;
        snap.fromLocalFallback = true;
        snap.fetchedAtUnix = Formatting::nowUnixSec();
        snap.planType = rl->getString("plan_type");
        if (!snap.planType && auth) snap.planType = auth->planType;
        if (auth) snap.email = auth->email;
        snap.primaryWindow = parseSessionWin(rl->get("primary"));
        snap.secondaryWindow = parseSessionWin(rl->get("secondary"));
        if (const auto* cr = rl->get("credits"); cr && cr->isObject()) {
            snap.credits.hasCredits = cr->getBool("has_credits").value_or(false);
            snap.credits.unlimited = cr->getBool("unlimited").value_or(false);
            snap.credits.balance = cr->getString("balance").value_or("0");
        }
        if (snap.primaryWindow || snap.secondaryWindow) {
            return snap;
        }
    }
    return std::nullopt;
}

ApiResult<CodexSnapshot> CodexProvider::fetchUsage(const std::string& customOverride) const {
    ApiResult<CodexSnapshot> result;
    std::wstring codexHome = resolveCodexHomeDir(customOverride);
    auto auth = readLocalAuth(customOverride);
    if (!auth) {
        if (auto fb = readLatestSessionRateLimitFallback(codexHome, std::nullopt)) {
            result.value = std::move(*fb);
            return result;
        }
        result.error = "未找到 Codex 登录态（~/.codex/auth.json），请先在 Codex 桌面端或终端运行 `codex` 登录 ChatGPT 账号。";
        return result;
    }

    ScopedWinHttp session(WinHttpOpen(
        L"codex_cli_rs/0.1.0 (Windows 11; x86_64)",
        WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
        WINHTTP_NO_PROXY_NAME,
        WINHTTP_NO_PROXY_BYPASS,
        0));
    if (!session) {
        if (auto fb = readLatestSessionRateLimitFallback(codexHome, auth)) {
            result.value = std::move(*fb);
            return result;
        }
        result.error = "WinHTTP 初始化失败";
        return result;
    }

    WinHttpSetTimeouts(session, 18000, 18000, 18000, 18000);

    ScopedWinHttp connect(WinHttpConnect(session, L"chatgpt.com", INTERNET_DEFAULT_HTTPS_PORT, 0));
    if (!connect) {
        if (auto fb = readLatestSessionRateLimitFallback(codexHome, auth)) {
            result.value = std::move(*fb);
            return result;
        }
        result.error = "无法连接到 chatgpt.com";
        return result;
    }

    ScopedWinHttp request(WinHttpOpenRequest(
        connect, L"GET", L"/backend-api/wham/usage",
        nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE));
    if (!request) {
        result.error = "创建 GPT 配额请求失败";
        return result;
    }

    // Prevent WinHTTP from forwarding Bearer tokens across unexpected redirects
    DWORD redirectPolicy = WINHTTP_OPTION_REDIRECT_POLICY_NEVER;
    WinHttpSetOption(request, WINHTTP_OPTION_REDIRECT_POLICY, &redirectPolicy, sizeof(redirectPolicy));

    std::wstring headers =
        L"Authorization: Bearer " + Formatting::toWide(auth->accessToken) + L"\r\n"
        L"Accept: application/json\r\n";
    if (!auth->accountId.empty()) {
        headers += L"ChatGPT-Account-Id: " + Formatting::toWide(auth->accountId) + L"\r\n";
    }

    BOOL sent = WinHttpSendRequest(request, headers.c_str(), static_cast<DWORD>(headers.size()),
                                   WINHTTP_NO_REQUEST_DATA, 0, 0, 0);
    if (!headers.empty()) {
        SecureZeroMemory(headers.data(), headers.size() * sizeof(wchar_t));
    }
    if (!sent || !WinHttpReceiveResponse(request, nullptr)) {
        DWORD err = GetLastError();
        if (auto fb = readLatestSessionRateLimitFallback(codexHome, auth)) {
            Diagnostics::log("Codex /wham/usage network error (" + std::to_string(err) + "), using session fallback");
            result.value = std::move(*fb);
            return result;
        }
        result.error = "连接 chatgpt.com 失败（错误码 " + std::to_string(err) + "）";
        return result;
    }

    DWORD statusCode = 0;
    DWORD statusLen = sizeof(statusCode);
    WinHttpQueryHeaders(request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                        WINHTTP_HEADER_NAME_BY_INDEX, &statusCode, &statusLen, WINHTTP_NO_HEADER_INDEX);

    std::string body;
    constexpr size_t kMaxBody = 1024 * 1024;
    for (;;) {
        DWORD avail = 0;
        if (!WinHttpQueryDataAvailable(request, &avail) || avail == 0) break;
        DWORD toRead = static_cast<DWORD>(std::min<size_t>(avail, 32768));
        std::string chunk(toRead, '\0');
        DWORD readBytes = 0;
        if (!WinHttpReadData(request, chunk.data(), toRead, &readBytes) || readBytes == 0) break;
        if (body.size() < kMaxBody) {
            body.append(chunk.data(), std::min<size_t>(readBytes, kMaxBody - body.size()));
        }
    }

    if (statusCode < 200 || statusCode >= 300) {
        if (statusCode == 401 || statusCode == 403) {
            // Never fall back to local session JSONL on auth errors (could show a previous account's stale quota)
            result.error = "ChatGPT 登录态已过期（HTTP " + std::to_string(statusCode) + "），请在 Codex 中重新登录刷新。";
            return result;
        }
        if (auto fb = readLatestSessionRateLimitFallback(codexHome, auth)) {
            Diagnostics::log("Codex /wham/usage HTTP " + std::to_string(statusCode) + ", using session fallback");
            result.value = std::move(*fb);
            return result;
        }
        result.error = "ChatGPT 配额接口返回 HTTP " + std::to_string(statusCode);
        return result;
    }

    auto root = JsonValue::parse(body);
    if (!root || !root->isObject()) {
        result.error = "ChatGPT 配额响应不是合法 JSON";
        return result;
    }

    CodexSnapshot snap;
    snap.email = root->getString("email");
    if (!snap.email || snap.email->empty()) snap.email = auth->email;
    snap.planType = root->getString("plan_type");
    if (!snap.planType || snap.planType->empty()) snap.planType = auth->planType;
    snap.fetchedAtUnix = Formatting::nowUnixSec();

    if (const auto* rl = root->get("rate_limit"); rl && rl->isObject()) {
        snap.allowed = rl->getBool("allowed").value_or(true);
        snap.limitReached = rl->getBool("limit_reached").value_or(false);
        snap.primaryWindow = parseWhamWindow(rl->get("primary_window"));
        snap.secondaryWindow = parseWhamWindow(rl->get("secondary_window"));
    }

    if (const auto* crl = root->get("code_review_rate_limit"); crl && crl->isObject()) {
        snap.codeReviewWindow = parseWhamWindow(crl->get("primary_window"), "Code Review");
    }

    if (const auto* addl = root->get("additional_rate_limits"); addl && addl->asArray()) {
        for (const auto& item : *addl->asArray()) {
            if (!item.isObject()) continue;
            std::string name = item.getString("limit_name").value_or("附加额度");
            if (const auto* rl = item.get("rate_limit"); rl && rl->isObject()) {
                if (auto w = parseWhamWindow(rl->get("primary_window"), name)) {
                    snap.extraWindows.push_back(std::move(*w));
                }
            }
        }
    }

    if (const auto* cr = root->get("credits"); cr && cr->isObject()) {
        snap.credits.hasCredits = cr->getBool("has_credits").value_or(false);
        snap.credits.unlimited = cr->getBool("unlimited").value_or(false);
        snap.credits.overageLimitReached = cr->getBool("overage_limit_reached").value_or(false);
        if (auto b = cr->getString("balance"); b && !b->empty()) {
            snap.credits.balance = *b;
        } else if (auto bd = cr->getDouble("balance")) {
            char buf[32];
            std::snprintf(buf, sizeof(buf), "%.2f", *bd);
            snap.credits.balance = buf;
        }
    }

    if (const auto* rc = root->get("rate_limit_reset_credits"); rc && rc->isObject()) {
        snap.credits.resetCreditsAvailable = rc->getInt("available_count").value_or(0);
        snap.credits.resetCreditsApplicable = rc->getInt("applicable_available_count").value_or(0);
    }

    if (const auto* mu = root->get("model_usage"); mu && mu->asObject()) {
        for (const auto& [mName, mVal] : *mu->asObject()) {
            if (!mVal.isObject()) continue;
            snap.modelAvailability.push_back({mName, mVal.getBool("available").value_or(true)});
        }
    }

    // Reuse the same HTTPS connection to query live subscription renewal / expiry date
    if (auto subInfo = fetchSubscriptionInfo(connect, *auth)) {
        snap.subscription = std::move(*subInfo);
    }

    result.value = std::move(snap);
    return result;
}

CodexLocalHistorySnapshot CodexProvider::scanLocalHistory(const std::string& customOverride) {
    CodexLocalHistorySnapshot snap;
    int64_t nowSec = Formatting::nowUnixSec();
    snap.scannedAtUnix = nowSec;

    std::wstring codexHome = resolveCodexHomeDir(customOverride);
    std::wstring dbPath = findLatestStateDb(codexHome);
    if (dbPath.empty()) return snap;

    auto dbSt = statFile(dbPath);
    auto walSt = statFile(dbPath + L"-wal");
    if (!dbSt.exists) return snap;

    {
        std::lock_guard<std::mutex> lock(cacheMutex_);
        if (cachedHistory_ &&
            cachedDbPath_ == dbPath &&
            cachedDbSize_ == dbSt.size &&
            cachedDbMtime_ == dbSt.mtime &&
            cachedWalSize_ == walSt.size &&
            cachedWalMtime_ == walSt.mtime) {
            return *cachedHistory_;
        }
    }

    std::string utf8 = Formatting::toUtf8(dbPath);
    sqlite3* db = nullptr;
    bool opened = false;
    if (sqlite3_open_v2(utf8.c_str(), &db, SQLITE_OPEN_READONLY, nullptr) == SQLITE_OK && db) {
        sqlite3_busy_timeout(db, 600);
        opened = true;
    } else {
        if (db) { sqlite3_close(db); db = nullptr; }
        if (!walSt.exists) {
            std::string uri = toSqliteImmutableUri(dbPath);
            if (sqlite3_open_v2(uri.c_str(), &db, SQLITE_OPEN_READONLY | SQLITE_OPEN_URI, nullptr) == SQLITE_OK && db) {
                opened = true;
            }
        }
    }
    if (!opened || !db) {
        if (db) sqlite3_close(db);
        return snap;
    }

    struct DbGuard { sqlite3* p; ~DbGuard() { if (p) sqlite3_close(p); } } guard{db};

    int64_t startToday = Formatting::startOfLocalTodayUnixSec(nowSec);
    int64_t sevenDaysAgo = nowSec - 7LL * 86400LL;

    auto queryAgg = [&](const char* sql, int64_t sinceSec, int& outCount, uint64_t& outTokens) {
        sqlite3_stmt* stmt = nullptr;
        if (sqlite3_prepare_v2(db, sql, -1, &stmt, nullptr) != SQLITE_OK) return;
        if (sinceSec > 0) sqlite3_bind_int64(stmt, 1, sinceSec);
        if (sqlite3_step(stmt) == SQLITE_ROW) {
            outCount = sqlite3_column_int(stmt, 0);
            int64_t sum = sqlite3_column_int64(stmt, 1);
            outTokens = sum > 0 ? static_cast<uint64_t>(sum) : 0;
        }
        sqlite3_finalize(stmt);
    };

    queryAgg("SELECT COUNT(*), COALESCE(SUM(tokens_used), 0) FROM threads WHERE tokens_used > 0",
             0, snap.totalSessions, snap.allTimeTokens);
    queryAgg("SELECT COUNT(*), COALESCE(SUM(tokens_used), 0) FROM threads WHERE tokens_used > 0 AND updated_at >= ?",
             startToday, snap.todaySessions, snap.todayTokens);
    queryAgg("SELECT COUNT(*), COALESCE(SUM(tokens_used), 0) FROM threads WHERE tokens_used > 0 AND updated_at >= ?",
             sevenDaysAgo, snap.last7DaysSessions, snap.last7DaysTokens);

    auto queryTopModels = [&](const char* sql, int64_t sinceSec, std::vector<CodexModelTokenRow>& out) {
        sqlite3_stmt* stmt = nullptr;
        if (sqlite3_prepare_v2(db, sql, -1, &stmt, nullptr) != SQLITE_OK) return;
        if (sinceSec > 0) sqlite3_bind_int64(stmt, 1, sinceSec);
        while (sqlite3_step(stmt) == SQLITE_ROW) {
            const unsigned char* m = sqlite3_column_text(stmt, 0);
            int cnt = sqlite3_column_int(stmt, 1);
            int64_t tok = sqlite3_column_int64(stmt, 2);
            if (tok <= 0) continue;
            std::string name = (m && *m) ? reinterpret_cast<const char*>(m) : "GPT";
            out.push_back({std::move(name), static_cast<uint64_t>(tok), cnt});
        }
        sqlite3_finalize(stmt);
    };

    queryTopModels(
        "SELECT COALESCE(NULLIF(model, ''), 'GPT'), COUNT(*), COALESCE(SUM(tokens_used), 0) "
        "FROM threads WHERE tokens_used > 0 AND updated_at >= ? "
        "GROUP BY model ORDER BY SUM(tokens_used) DESC LIMIT 6",
        sevenDaysAgo, snap.topModels7Days);

    queryTopModels(
        "SELECT COALESCE(NULLIF(model, ''), 'GPT'), COUNT(*), COALESCE(SUM(tokens_used), 0) "
        "FROM threads WHERE tokens_used > 0 "
        "GROUP BY model ORDER BY SUM(tokens_used) DESC LIMIT 6",
        0, snap.topModelsAllTime);

    {
        std::lock_guard<std::mutex> lock(cacheMutex_);
        cachedDbPath_ = dbPath;
        cachedDbSize_ = dbSt.size;
        cachedDbMtime_ = dbSt.mtime;
        cachedWalSize_ = walSt.size;
        cachedWalMtime_ = walSt.mtime;
        cachedHistory_ = snap;
    }
    return snap;
}

} // namespace gg
