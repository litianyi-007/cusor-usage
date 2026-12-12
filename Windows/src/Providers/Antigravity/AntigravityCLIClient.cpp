#include "Providers/Antigravity/AntigravityCLIClient.h"
#include "Core/Diagnostics.h"
#include "Core/Formatting.h"
#include "Core/Json.h"

#include <windows.h>
#include <objbase.h>

#include <algorithm>
#include <cctype>
#include <map>
#include <set>
#include <sstream>
#include <thread>
#include <vector>

namespace gg {

namespace {

bool isRegularFile(const std::wstring& path) {
    DWORD attrs = GetFileAttributesW(path.c_str());
    return attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_DIRECTORY) == 0;
}

std::wstring expandEnvAndTilde(const std::string& raw) {
    std::string s = Formatting::trim(raw);
    if (s.empty()) return {};
    if (s[0] == '~' && (s.size() == 1 || s[1] == '/' || s[1] == '\\')) {
        wchar_t home[MAX_PATH]{};
        DWORD len = GetEnvironmentVariableW(L"USERPROFILE", home, MAX_PATH);
        if (len > 0 && len < MAX_PATH) {
            std::string rest = s.substr(1);
            std::replace(rest.begin(), rest.end(), '/', '\\');
            return std::wstring(home, len) + Formatting::toWide(rest);
        }
    }
    std::wstring w = Formatting::toWide(s);
    wchar_t expanded[MAX_PATH * 2]{};
    DWORD n = ExpandEnvironmentStringsW(w.c_str(), expanded, static_cast<DWORD>(std::size(expanded)));
    if (n > 0 && n < std::size(expanded)) {
        return std::wstring(expanded);
    }
    return w;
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

struct CaseInsensitiveWideLess {
    bool operator()(const std::wstring& a, const std::wstring& b) const {
        return _wcsicmp(a.c_str(), b.c_str()) < 0;
    }
};

std::vector<wchar_t> buildChildEnvironmentBlock(const std::map<std::wstring, std::wstring, CaseInsensitiveWideLess>& overrides) {
    std::map<std::wstring, std::wstring, CaseInsensitiveWideLess> envMap;
    LPWCH rawEnv = GetEnvironmentStringsW();
    if (rawEnv) {
        const wchar_t* p = rawEnv;
        while (*p != L'\0') {
            std::wstring entry(p);
            p += entry.size() + 1;
            // Skip hidden drive current-dir vars like =C:=C:\...
            size_t eq = entry.find(L'=', 1);
            if (eq != std::wstring::npos) {
                envMap[entry.substr(0, eq)] = entry.substr(eq + 1);
            }
        }
        FreeEnvironmentStringsW(rawEnv);
    }
    for (const auto& [k, v] : overrides) {
        envMap[k] = v;
    }

    std::vector<wchar_t> block;
    for (const auto& [k, v] : envMap) {
        block.insert(block.end(), k.begin(), k.end());
        block.push_back(L'=');
        block.insert(block.end(), v.begin(), v.end());
        block.push_back(L'\0');
    }
    block.push_back(L'\0');
    return block;
}

void removeDirectoryTree(const std::wstring& dir) {
    std::wstring pattern = dir + L"\\*";
    WIN32_FIND_DATAW fd{};
    HANDLE hFind = FindFirstFileW(pattern.c_str(), &fd);
    if (hFind != INVALID_HANDLE_VALUE) {
        do {
            if (wcscmp(fd.cFileName, L".") == 0 || wcscmp(fd.cFileName, L"..") == 0) continue;
            std::wstring child = dir + L"\\" + fd.cFileName;
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
                removeDirectoryTree(child);
            } else {
                SetFileAttributesW(child.c_str(), FILE_ATTRIBUTE_NORMAL);
                DeleteFileW(child.c_str());
            }
        } while (FindNextFileW(hFind, &fd));
        FindClose(hFind);
    }
    RemoveDirectoryW(dir.c_str());
}

std::string normalizeGroupTitle(const std::string& raw) {
    std::string lower = Formatting::toLower(raw);
    bool hasDigit = std::any_of(raw.begin(), raw.end(), [](unsigned char c) { return std::isdigit(c) != 0; });
    if (lower.find("gemini") != std::string::npos && !hasDigit) {
        return "Gemini Models";
    }
    if (lower.find("claude") != std::string::npos || lower.find("gpt") != std::string::npos) {
        return "Claude & GPT";
    }
    return raw;
}

int groupSortRank(const std::string& title) {
    if (title == "Gemini Models") return 0;
    if (Formatting::toLower(title).find("gemini") != std::string::npos) return 1;
    if (title == "Claude & GPT") return 2;
    return 3;
}

AntigravityWindowKind classifyWindowKind(
    const std::optional<std::string>& window,
    const std::string& id,
    const std::string& name) {
    std::vector<std::string> cands = {
        Formatting::toLower(Formatting::trim(window.value_or(""))),
        Formatting::toLower(Formatting::trim(id)),
        Formatting::toLower(Formatting::trim(name)),
    };
    for (const auto& s : cands) {
        if (s == "5h" || s.find("5h") != std::string::npos ||
            s.find("5-hour") != std::string::npos ||
            s.find("five hour") != std::string::npos ||
            s.find("session") != std::string::npos) {
            return AntigravityWindowKind::FiveHour;
        }
    }
    for (const auto& s : cands) {
        if (s == "weekly" || s.find("weekly") != std::string::npos || s.find("week") != std::string::npos) {
            return AntigravityWindowKind::Weekly;
        }
    }
    return AntigravityWindowKind::Other;
}

std::optional<std::string> extractModelsSummary(const std::optional<std::string>& desc) {
    if (!desc) return std::nullopt;
    std::string lower = Formatting::toLower(*desc);
    const std::string needle = "models within this group:";
    size_t pos = lower.find(needle);
    if (pos == std::string::npos) return std::nullopt;
    std::string rest = Formatting::trim(desc->substr(pos + needle.size()));
    return rest.empty() ? std::nullopt : std::optional<std::string>(std::move(rest));
}

std::set<std::string> parseZeroPercentBucketsFromTSV(const std::optional<std::string>& response) {
    std::set<std::string> out;
    if (!response) return out;
    std::istringstream iss(*response);
    std::string line;
    while (std::getline(iss, line)) {
        std::vector<std::string> cols;
        std::istringstream lss(line);
        std::string cell;
        while (std::getline(lss, cell, '\t')) {
            cols.push_back(Formatting::trim(cell));
        }
        if (cols.size() >= 3 && cols[2] == "0%") {
            out.insert(Formatting::toLower(cols[0]) + "|" + Formatting::toLower(cols[1]));
        }
    }
    return out;
}

} // namespace

std::optional<std::string> AntigravityCLIClient::resolveBinaryPath(const std::string& customOverride) const {
    // 1) Explicit override or saved settings custom path
    std::string custom = Formatting::trim(customOverride);
    if (custom.empty()) {
        custom = Formatting::trim(store_.loadSettings().customAgyPath);
    }
    if (!custom.empty()) {
        std::wstring expanded = expandEnvAndTilde(custom);
        return isRegularFile(expanded) ? std::optional<std::string>(Formatting::toUtf8(expanded)) : std::nullopt;
    }

    // 2) Environment variables
    for (const wchar_t* envName : {L"GGUSAGE_AGY_PATH", L"ANTIGRAVITY_CLI_PATH"}) {
        std::wstring v = getEnvVar(envName);
        if (!v.empty()) {
            std::wstring expanded = expandEnvAndTilde(Formatting::toUtf8(v));
            return isRegularFile(expanded) ? std::optional<std::string>(Formatting::toUtf8(expanded)) : std::nullopt;
        }
    }

    // 3) Common Windows install locations
    std::wstring localAppData = getEnvVar(L"LOCALAPPDATA");
    std::wstring userProfile = getEnvVar(L"USERPROFILE");
    std::wstring progFiles = getEnvVar(L"ProgramFiles");

    std::vector<std::wstring> candidates;
    if (!localAppData.empty()) {
        candidates.push_back(localAppData + L"\\agy\\bin\\agy.exe");
        candidates.push_back(localAppData + L"\\Programs\\Antigravity\\resources\\bin\\agy.exe");
        candidates.push_back(localAppData + L"\\Programs\\Gemini\\resources\\bin\\agy.exe");
    }
    if (!userProfile.empty()) {
        candidates.push_back(userProfile + L"\\.local\\bin\\agy.exe");
        candidates.push_back(userProfile + L"\\.gemini\\bin\\agy.exe");
    }
    if (!progFiles.empty()) {
        candidates.push_back(progFiles + L"\\Antigravity\\resources\\bin\\agy.exe");
    }

    for (const auto& c : candidates) {
        if (isRegularFile(c)) {
            return Formatting::toUtf8(c);
        }
    }

    // 4) PATH lookup
    wchar_t found[MAX_PATH * 2]{};
    DWORD n = SearchPathW(nullptr, L"agy.exe", nullptr, static_cast<DWORD>(std::size(found)), found, nullptr);
    if (n > 0 && n < std::size(found) && isRegularFile(found)) {
        return Formatting::toUtf8(std::wstring(found, n));
    }

    return std::nullopt;
}

AntigravityCLIClient::CommandOutput AntigravityCLIClient::runHiddenCommand(
    const std::wstring& exePath,
    const std::wstring& args,
    int timeoutMs) {
    CommandOutput out;

    // Isolated temp working directory
    wchar_t tempBase[MAX_PATH]{};
    GetTempPathW(MAX_PATH, tempBase);
    GUID guid{};
    CoCreateGuid(&guid);
    wchar_t guidStr[64]{};
    std::swprintf(guidStr, 64, L"ggusage-agy-%08lX%04X%04X", guid.Data1, guid.Data2, guid.Data3);
    std::wstring workDir = std::wstring(tempBase) + guidStr;
    CreateDirectoryW(workDir.c_str(), nullptr);

    struct DirGuard {
        std::wstring dir;
        ~DirGuard() { removeDirectoryTree(dir); }
    } dirGuard{workDir};

    SECURITY_ATTRIBUTES sa{};
    sa.nLength = sizeof(sa);
    sa.bInheritHandle = TRUE;

    HANDLE outRead = nullptr, outWrite = nullptr;
    HANDLE errRead = nullptr, errWrite = nullptr;
    if (!CreatePipe(&outRead, &outWrite, &sa, 0) || !CreatePipe(&errRead, &errWrite, &sa, 0)) {
        if (outRead) CloseHandle(outRead);
        if (outWrite) CloseHandle(outWrite);
        if (errRead) CloseHandle(errRead);
        if (errWrite) CloseHandle(errWrite);
        out.spawnError = "无法创建管道";
        return out;
    }
    SetHandleInformation(outRead, HANDLE_FLAG_INHERIT, 0);
    SetHandleInformation(errRead, HANDLE_FLAG_INHERIT, 0);

    HANDLE nullIn = CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);

    // Job object guarantees child tree termination on timeout / exit
    HANDLE hJob = CreateJobObjectW(nullptr, nullptr);
    if (hJob) {
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION jeli{};
        jeli.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        SetInformationJobObject(hJob, JobObjectExtendedLimitInformation, &jeli, sizeof(jeli));
    }

    std::map<std::wstring, std::wstring, CaseInsensitiveWideLess> envOverrides;
    envOverrides[L"AGY_CLI_DISABLE_AUTO_UPDATE"] = L"true";
    envOverrides[L"NO_COLOR"] = L"1";
    envOverrides[L"BROWSER"] = L"nul";
    // Desktop login is stored against the real ~/.gemini directory. A relative
    // ".gemini" cannot be resolved from the isolated temp cwd.
    if (getEnvVar(L"ANTIGRAVITY_GEMINI_DIR").empty()) {
        std::wstring geminiHome = getEnvVar(L"GEMINI_CLI_HOME");
        if (geminiHome.empty()) {
            std::wstring profile = getEnvVar(L"USERPROFILE");
            if (!profile.empty()) geminiHome = profile + L"\\.gemini";
        }
        if (!geminiHome.empty()) envOverrides[L"ANTIGRAVITY_GEMINI_DIR"] = geminiHome;
    }
    auto envBlock = buildChildEnvironmentBlock(envOverrides);

    std::wstring cmdLine = L"\"" + exePath + L"\" " + args;
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    si.hStdInput = nullIn != INVALID_HANDLE_VALUE ? nullIn : GetStdHandle(STD_INPUT_HANDLE);
    si.hStdOutput = outWrite;
    si.hStdError = errWrite;

    PROCESS_INFORMATION pi{};
    DWORD flags = CREATE_NO_WINDOW | CREATE_UNICODE_ENVIRONMENT | CREATE_SUSPENDED;
    BOOL ok = CreateProcessW(
        exePath.c_str(),
        cmdLine.data(),
        nullptr,
        nullptr,
        TRUE,
        flags,
        envBlock.data(),
        workDir.c_str(),
        &si,
        &pi);

    CloseHandle(outWrite);
    CloseHandle(errWrite);
    if (nullIn != INVALID_HANDLE_VALUE) CloseHandle(nullIn);

    if (!ok) {
        DWORD err = GetLastError();
        CloseHandle(outRead);
        CloseHandle(errRead);
        if (hJob) CloseHandle(hJob);
        out.spawnError = "启动 agy 进程失败 (错误码 " + std::to_string(err) + ")";
        return out;
    }

    if (hJob) {
        AssignProcessToJobObject(hJob, pi.hProcess);
    }
    ResumeThread(pi.hThread);
    CloseHandle(pi.hThread);

    auto drainPipe = [](HANDLE pipe, std::string& dest, size_t maxBytes) {
        char buf[4096];
        DWORD n = 0;
        while (ReadFile(pipe, buf, sizeof(buf), &n, nullptr) && n > 0) {
            if (dest.size() < maxBytes) {
                size_t take = std::min<size_t>(n, maxBytes - dest.size());
                dest.append(buf, take);
            }
        }
    };

    std::thread tOut(drainPipe, outRead, std::ref(out.stdoutData), static_cast<size_t>(1024 * 1024));
    std::thread tErr(drainPipe, errRead, std::ref(out.stderrData), static_cast<size_t>(64 * 1024));

    DWORD waitRes = WaitForSingleObject(pi.hProcess, static_cast<DWORD>(timeoutMs));
    if (waitRes == WAIT_TIMEOUT) {
        out.timedOut = true;
        if (hJob) {
            TerminateJobObject(hJob, 1);
        } else {
            TerminateProcess(pi.hProcess, 1);
        }
    } else {
        DWORD code = 0;
        GetExitCodeProcess(pi.hProcess, &code);
        out.exitCode = static_cast<int>(code);
    }

    CloseHandle(pi.hProcess);
    if (hJob) CloseHandle(hJob);

    if (tOut.joinable()) tOut.join();
    if (tErr.joinable()) tErr.join();
    CloseHandle(outRead);
    CloseHandle(errRead);

    return out;
}

std::optional<std::string> AntigravityCLIClient::detectVersion(const std::string& binaryPath) {
    std::wstring wPath = Formatting::toWide(binaryPath);
    WIN32_FILE_ATTRIBUTE_DATA attr{};
    std::string key = binaryPath;
    if (GetFileAttributesExW(wPath.c_str(), GetFileExInfoStandard, &attr)) {
        uint64_t sz = (static_cast<uint64_t>(attr.nFileSizeHigh) << 32) | attr.nFileSizeLow;
        uint64_t mt = (static_cast<uint64_t>(attr.ftLastWriteTime.dwHighDateTime) << 32) | attr.ftLastWriteTime.dwLowDateTime;
        key += "|" + std::to_string(sz) + "|" + std::to_string(mt);
    }
    {
        std::lock_guard<std::mutex> lock(versionMutex_);
        if (key == cachedVersionKey_ && cachedVersion_) {
            return cachedVersion_;
        }
    }

    auto res = runHiddenCommand(wPath, L"--version", 5000);
    std::string ver = Formatting::trim(res.stdoutData);
    if (!ver.empty() && !res.timedOut && res.spawnError.empty()) {
        // Keep first line only
        size_t nl = ver.find_first_of("\r\n");
        if (nl != std::string::npos) ver = Formatting::trim(ver.substr(0, nl));
        std::lock_guard<std::mutex> lock(versionMutex_);
        cachedVersionKey_ = key;
        cachedVersion_ = ver;
        return ver;
    }
    return std::nullopt;
}

ApiResult<AntigravityQuotaSnapshot> AntigravityCLIClient::fetchQuotaSummary(const std::string& customOverride) {
    ApiResult<AntigravityQuotaSnapshot> result;
    auto bin = resolveBinaryPath(customOverride);
    if (!bin) {
        result.error = "未找到 Antigravity CLI（agy.exe）。请先安装 agy，或在设置中指定路径。";
        return result;
    }
    auto ver = detectVersion(*bin);
    // --use_host_auth reads the desktop unified keyring token. Without it,
    // print mode treats a signed-in account as logged out and opens a browser
    // login on every poll.
    auto out = runHiddenCommand(
        Formatting::toWide(*bin),
        L"--use_host_auth -p /usage --output-format json --print-timeout 30s",
        35000);
    return parseUsageOutput(out, *bin, ver);
}

std::optional<AntigravityCreditsInfo> AntigravityCLIClient::fetchCredits(const std::string& customOverride) {
    auto bin = resolveBinaryPath(customOverride);
    if (!bin) return std::nullopt;
    auto out = runHiddenCommand(
        Formatting::toWide(*bin),
        L"--use_host_auth -p /credits --output-format json --print-timeout 25s",
        28000);
    if (out.timedOut || !out.spawnError.empty() || out.exitCode != 0) return std::nullopt;

    auto root = JsonValue::extractAndParseObject(out.stdoutData);
    if (!root) return std::nullopt;
    auto status = Formatting::toLower(root->getString("status").value_or(""));
    if (status != "success") return std::nullopt;

    const auto* cmd = root->get("command");
    const auto* data = cmd ? cmd->get("data") : nullptr;
    if (!data || !data->isObject()) return std::nullopt;

    AntigravityCreditsInfo info;
    info.remainingCredits = data->getDouble("remaining_credits").value_or(0.0);
    info.upgradeURI = data->getString("upgrade_uri");
    return info;
}

ApiResult<AntigravityQuotaSnapshot> AntigravityCLIClient::parseUsageOutput(
    const CommandOutput& out,
    const std::string& binaryPath,
    const std::optional<std::string>& version) {
    ApiResult<AntigravityQuotaSnapshot> result;

    if (!out.spawnError.empty()) {
        result.error = "Antigravity 配额查询失败：" + out.spawnError;
        return result;
    }
    if (out.timedOut) {
        result.error = "Antigravity 配额查询超时（35s），请稍后重试。";
        return result;
    }

    std::string combinedLower = Formatting::toLower(out.stdoutData + "\n" + out.stderrData);
    if (combinedLower.find("authentication required") != std::string::npos ||
        combinedLower.find("not logged in") != std::string::npos ||
        combinedLower.find("not signed in") != std::string::npos ||
        combinedLower.find("select login method") != std::string::npos ||
        combinedLower.find("unauthenticated") != std::string::npos) {
        result.error = "Antigravity 未登录或会话已过期，请在终端运行 `agy` 完成登录，或重启 Antigravity 2.0 桌面端。";
        return result;
    }

    auto root = JsonValue::extractAndParseObject(out.stdoutData);
    if (!root) {
        if (out.exitCode != 0) {
            result.error = "Antigravity 配额查询失败：退出码 " + std::to_string(out.exitCode);
        } else {
            result.error = "Antigravity 配额响应解析失败：未找到 JSON 响应体";
        }
        return result;
    }

    if (auto err = root->getString("error"); err && !err->empty()) {
        std::string el = Formatting::toLower(*err);
        if (el.find("auth") != std::string::npos || el.find("login") != std::string::npos) {
            result.error = "Antigravity 未登录或会话已过期，请在终端运行 `agy` 完成登录。";
        } else {
            result.error = "Antigravity 配额查询失败：" + err->substr(0, 120);
        }
        return result;
    }

    auto status = Formatting::toLower(root->getString("status").value_or(""));
    const auto* cmd = root->get("command");
    const auto* data = cmd ? cmd->get("data") : nullptr;
    const auto* rawGroups = (data && data->get("groups")) ? data->get("groups")->asArray() : nullptr;

    if (status != "success" || !rawGroups || rawGroups->empty()) {
        result.error = "Antigravity 配额响应解析失败：响应中缺少有效的配额分组";
        return result;
    }

    auto zeroKeys = parseZeroPercentBucketsFromTSV(root->getString("response"));
    int64_t nowSec = Formatting::nowUnixSec();

    AntigravityQuotaSnapshot snap;
    snap.cliPath = binaryPath;
    snap.cliVersion = version;
    snap.summaryDescription = data->getString("description");
    snap.fetchedAtUnix = nowSec;

    size_t idx = 0;
    for (const auto& gVal : *rawGroups) {
        ++idx;
        if (!gVal.isObject()) continue;
        std::string rawName = Formatting::trim(gVal.getString("name").value_or("Quota " + std::to_string(idx)));
        if (rawName.empty()) rawName = "Quota " + std::to_string(idx);

        AntigravityQuotaGroup group;
        group.rawName = rawName;
        group.displayTitle = normalizeGroupTitle(rawName);
        group.id = Formatting::toLower(rawName);
        std::replace(group.id.begin(), group.id.end(), ' ', '-');
        group.description = gVal.getString("description");
        group.modelsSummary = extractModelsSummary(group.description);

        if (const auto* rawBuckets = gVal.get("buckets") ? gVal.get("buckets")->asArray() : nullptr) {
            size_t bIdx = 0;
            for (const auto& bVal : *rawBuckets) {
                ++bIdx;
                if (!bVal.isObject()) continue;
                bool disabled = bVal.getBool("disabled").value_or(false);
                if (disabled) continue;

                AntigravityQuotaBucket bucket;
                bucket.id = bVal.getString("id").value_or("bucket-" + std::to_string(bIdx));
                bucket.name = bVal.getString("name").value_or(bucket.id);
                bucket.windowKind = classifyWindowKind(bVal.getString("window"), bucket.id, bucket.name);
                bucket.disabled = false;
                bucket.resetTimeUnix = Formatting::parseISO8601(bVal.getString("reset_time"));
                bucket.description = bVal.getString("description");

                auto frac = bVal.getDouble("remaining_fraction");
                if (!frac) {
                    std::string tsvKey = Formatting::toLower(rawName) + "|" + Formatting::toLower(bucket.name);
                    if (zeroKeys.count(tsvKey) > 0 || (bucket.resetTimeUnix && *bucket.resetTimeUnix > nowSec)) {
                        frac = 0.0;
                    }
                }
                bucket.remainingFraction = frac;
                group.buckets.push_back(std::move(bucket));
            }
        }

        std::sort(group.buckets.begin(), group.buckets.end(),
                  [](const AntigravityQuotaBucket& a, const AntigravityQuotaBucket& b) {
                      return static_cast<int>(a.windowKind) < static_cast<int>(b.windowKind);
                  });

        if (!group.buckets.empty()) {
            snap.groups.push_back(std::move(group));
        }
    }

    std::sort(snap.groups.begin(), snap.groups.end(),
              [](const AntigravityQuotaGroup& a, const AntigravityQuotaGroup& b) {
                  return groupSortRank(a.displayTitle) < groupSortRank(b.displayTitle);
              });

    if (snap.groups.empty()) {
        result.error = "Antigravity 配额响应解析失败：所有配额桶均为空或已禁用";
        return result;
    }

    result.value = std::move(snap);
    return result;
}

} // namespace gg
