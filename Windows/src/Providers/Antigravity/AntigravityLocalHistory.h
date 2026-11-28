#pragma once

#include "Providers/Antigravity/AntigravityModels.h"

#include <cstdint>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

namespace gg {

/// Read-only SQLite + minimal Protobuf wire-format token scanner for Antigravity 2.0 Desktop & CLI.
/// Features incremental (size, mtime) caching across both .db and .db-wal for sub-millisecond re-scans.
class AntigravityLocalHistory {
public:
    std::wstring geminiHomeDir() const;
    std::wstring desktopConversationsDir() const;
    std::wstring cliConversationsDir() const;

    AntigravityLocalHistorySnapshot scan(int64_t nowUnixSec = 0);

private:
    struct UsageEvent {
        int64_t timestampUnix = 0;
        int timestampRank = 0;
        std::string model;
        uint64_t inputTokens = 0;
        uint64_t outputTokens = 0;
        uint64_t thinkingTokens = 0;
        uint64_t cacheReadTokens = 0;
        uint64_t cacheCreationTokens = 0;
    };

    struct CachedDbEntry {
        uint64_t dbSize = 0;
        uint64_t dbMtime = 0;
        uint64_t walSize = 0;
        uint64_t walMtime = 0;
        bool validConversationDb = false;
        std::vector<UsageEvent> events;
    };

    std::mutex cacheMutex_;
    std::unordered_map<std::wstring, CachedDbEntry> fileCache_;

    struct ScanRootResult {
        int dbCount = 0;
        std::vector<UsageEvent> events;
    };

    ScanRootResult scanRoot(const std::wstring& dir);
    std::optional<std::vector<UsageEvent>> parseDatabase(const std::wstring& dbPath, int64_t fallbackUnix);
};

} // namespace gg
