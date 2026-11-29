#pragma once

#include "Core/ConfigStore.h"
#include "Providers/Codex/CodexModels.h"
#include "Providers/Cursor/CursorAPI.h"

#include <windows.h>

#include <mutex>
#include <optional>
#include <string>

namespace gg {

struct LocalCodexAuth {
    std::string authFilePath;
    std::string authMode;
    std::string accessToken;
    std::string accountId;
    std::optional<std::string> email;
    std::optional<std::string> planType;

    ~LocalCodexAuth() {
        if (!accessToken.empty()) {
            SecureZeroMemory(accessToken.data(), accessToken.size());
        }
    }
    LocalCodexAuth() = default;
    LocalCodexAuth(const LocalCodexAuth&) = default;
    LocalCodexAuth& operator=(const LocalCodexAuth&) = default;
    LocalCodexAuth(LocalCodexAuth&&) noexcept = default;
    LocalCodexAuth& operator=(LocalCodexAuth&&) noexcept = default;
};

/// Native Windows provider for OpenAI GPT / Codex subscription balance & local token history:
/// 1) Reads ~/.codex/auth.json (supports CODEX_HOME & custom directory setting, strictly read-only)
/// 2) Fetches real-time subscription balance via WinHTTP GET https://chatgpt.com/backend-api/wham/usage
/// 3) Graceful fallback to latest session JSONL tail rate_limits if offline / token stale
/// 4) Sub-millisecond read-only winsqlite3 scan of ~/.codex/state_*.sqlite for local GPT token usage
class CodexProvider {
public:
    explicit CodexProvider(const ConfigStore& store) : store_(store) {}

    std::wstring resolveCodexHomeDir(const std::string& customOverride = {}) const;
    std::optional<std::string> resolvedAuthPath(const std::string& customOverride = {}) const;
    std::optional<LocalCodexAuth> readLocalAuth(const std::string& customOverride = {}) const;

    ApiResult<CodexSnapshot> fetchUsage(const std::string& customOverride = {}) const;
    CodexLocalHistorySnapshot scanLocalHistory(const std::string& customOverride = {});

private:
    const ConfigStore& store_;
    mutable std::mutex cacheMutex_;
    std::wstring cachedDbPath_;
    uint64_t cachedDbSize_ = 0;
    uint64_t cachedDbMtime_ = 0;
    uint64_t cachedWalSize_ = 0;
    uint64_t cachedWalMtime_ = 0;
    std::optional<CodexLocalHistorySnapshot> cachedHistory_;

    std::optional<CodexSnapshot> readLatestSessionRateLimitFallback(
        const std::wstring& codexHome,
        const std::optional<LocalCodexAuth>& auth) const;
};

} // namespace gg
