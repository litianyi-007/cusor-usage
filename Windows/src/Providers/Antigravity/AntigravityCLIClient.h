#pragma once

#include "Core/ConfigStore.h"
#include "Providers/Antigravity/AntigravityModels.h"
#include "Providers/Cursor/CursorAPI.h"

#include <mutex>
#include <optional>
#include <string>
#include <vector>

namespace gg {

/// Safe non-interactive client for official `agy.exe --use_host_auth -p /usage --output-format json` and `/credits`.
class AntigravityCLIClient {
public:
    explicit AntigravityCLIClient(const ConfigStore& store) : store_(store) {}

    std::optional<std::string> resolveBinaryPath(const std::string& customOverride = {}) const;
    std::optional<std::string> detectVersion(const std::string& binaryPath);

    ApiResult<AntigravityQuotaSnapshot> fetchQuotaSummary(const std::string& customOverride = {});
    std::optional<AntigravityCreditsInfo> fetchCredits(const std::string& customOverride = {});

private:
    struct CommandOutput {
        std::string stdoutData;
        std::string stderrData;
        int exitCode = -1;
        bool timedOut = false;
        std::string spawnError;
    };

    const ConfigStore& store_;
    mutable std::mutex versionMutex_;
    std::string cachedVersionKey_;
    std::optional<std::string> cachedVersion_;

    static CommandOutput runHiddenCommand(
        const std::wstring& exePath,
        const std::wstring& args,
        int timeoutMs);

    static ApiResult<AntigravityQuotaSnapshot> parseUsageOutput(
        const CommandOutput& out,
        const std::string& binaryPath,
        const std::optional<std::string>& version);
};

} // namespace gg
