#include "Providers/Antigravity/AntigravityLocalHistory.h"
#include "Core/Formatting.h"

#include <windows.h>
#include <winsqlite/winsqlite3.h>

#include <algorithm>
#include <cstdint>
#include <optional>
#include <string_view>
#include <unordered_map>
#include <variant>

namespace gg {

namespace {

constexpr int kMaxFilesPerRoot = 400;
constexpr int kMaxRowsPerTable = 10000;

struct FileStamp {
    bool exists = false;
    uint64_t size = 0;
    uint64_t mtime = 0;
    int64_t mtimeUnix = 0;
};

int64_t fileTimeToUnix(const FILETIME& ft) {
    uint64_t ticks = (static_cast<uint64_t>(ft.dwHighDateTime) << 32) | ft.dwLowDateTime;
    constexpr uint64_t kEpochDiff = 116444736000000000ULL;
    if (ticks <= kEpochDiff) return 0;
    return static_cast<int64_t>((ticks - kEpochDiff) / 10000000ULL);
}

FileStamp statFile(const std::wstring& path) {
    FileStamp st;
    WIN32_FILE_ATTRIBUTE_DATA data{};
    if (!GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &data)) return st;
    if (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) return st;
    st.exists = true;
    st.size = (static_cast<uint64_t>(data.nFileSizeHigh) << 32) | data.nFileSizeLow;
    st.mtime = (static_cast<uint64_t>(data.ftLastWriteTime.dwHighDateTime) << 32) | data.ftLastWriteTime.dwLowDateTime;
    st.mtimeUnix = fileTimeToUnix(data.ftLastWriteTime);
    return st;
}

std::string toSqliteImmutableUri(const std::wstring& path) {
    std::string utf8 = Formatting::toUtf8(path);
    std::string uri = "file:///";
    for (unsigned char c : utf8) {
        if (c == '\\') {
            uri.push_back('/');
        } else if (c == '?' || c == '#' || c == '%' || c == ' ') {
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

bool verifyReadable(sqlite3* db) {
    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(db, "SELECT 1 FROM sqlite_master LIMIT 1", -1, &stmt, nullptr) != SQLITE_OK) {
        return false;
    }
    int step = sqlite3_step(stmt);
    sqlite3_finalize(stmt);
    return step == SQLITE_ROW || step == SQLITE_DONE;
}

sqlite3* openReadOnlySqlite(const std::wstring& dbPath) {
    std::string utf8 = Formatting::toUtf8(dbPath);
    sqlite3* db = nullptr;
    if (sqlite3_open_v2(utf8.c_str(), &db, SQLITE_OPEN_READONLY, nullptr) == SQLITE_OK && db) {
        sqlite3_busy_timeout(db, 500);
        if (verifyReadable(db)) return db;
        sqlite3_close(db);
        db = nullptr;
    } else if (db) {
        sqlite3_close(db);
        db = nullptr;
    }

    // Only fallback to immutable=1 when no -wal sidecar exists
    if (statFile(dbPath + L"-wal").exists) return nullptr;

    std::string uri = toSqliteImmutableUri(dbPath);
    if (sqlite3_open_v2(uri.c_str(), &db, SQLITE_OPEN_READONLY | SQLITE_OPEN_URI, nullptr) == SQLITE_OK && db) {
        if (verifyReadable(db)) return db;
        sqlite3_close(db);
    }
    return nullptr;
}

bool tableExists(sqlite3* db, const char* name) {
    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(db, "SELECT 1 FROM sqlite_master WHERE type = 'table' AND name = ? LIMIT 1", -1, &stmt, nullptr) != SQLITE_OK) {
        return false;
    }
    sqlite3_bind_text(stmt, 1, name, -1, SQLITE_STATIC);
    bool exists = (sqlite3_step(stmt) == SQLITE_ROW);
    sqlite3_finalize(stmt);
    return exists;
}

std::optional<std::vector<uint8_t>> readBlob(sqlite3_stmt* stmt, int col) {
    const void* ptr = sqlite3_column_blob(stmt, col);
    int len = sqlite3_column_bytes(stmt, col);
    if (!ptr || len <= 0 || len > 16 * 1024 * 1024) return std::nullopt;
    const auto* bytes = static_cast<const uint8_t*>(ptr);
    return std::vector<uint8_t>(bytes, bytes + len);
}

// MARK: - Minimal zero-dependency Protobuf Wire Decoder (identical to Swift ProtoWire)

struct ProtoField {
    uint32_t number = 0;
    enum class Kind { Varint, Bytes, Fixed } kind = Kind::Fixed;
    uint64_t varint = 0;
    std::vector<uint8_t> bytes;
};

bool readVarint(const uint8_t* data, size_t len, size_t& offset, uint64_t& out) {
    uint64_t result = 0;
    unsigned shift = 0;
    while (offset < len && shift < 64) {
        uint8_t b = data[offset++];
        uint64_t payload = static_cast<uint64_t>(b & 0x7F);
        if (shift == 63 && payload > 1) return false;
        result |= (payload << shift);
        if ((b & 0x80) == 0) {
            out = result;
            return true;
        }
        shift += 7;
    }
    return false;
}

std::vector<ProtoField> decodeProto(const uint8_t* data, size_t len) {
    std::vector<ProtoField> fields;
    size_t offset = 0;
    while (offset < len) {
        uint64_t tag = 0;
        if (!readVarint(data, len, offset, tag)) break;
        uint32_t number = static_cast<uint32_t>(tag >> 3);
        if (number == 0) break;
        uint64_t wireType = tag & 0x07;
        if (wireType == 0) {
            uint64_t v = 0;
            if (!readVarint(data, len, offset, v)) return fields;
            fields.push_back({number, ProtoField::Kind::Varint, v, {}});
        } else if (wireType == 1) {
            if (offset + 8 > len) return fields;
            offset += 8;
            fields.push_back({number, ProtoField::Kind::Fixed, 0, {}});
        } else if (wireType == 2) {
            uint64_t blen = 0;
            if (!readVarint(data, len, offset, blen) || blen > len - offset) return fields;
            ProtoField f;
            f.number = number;
            f.kind = ProtoField::Kind::Bytes;
            f.bytes.assign(data + offset, data + offset + static_cast<size_t>(blen));
            offset += static_cast<size_t>(blen);
            fields.push_back(std::move(f));
        } else if (wireType == 5) {
            if (offset + 4 > len) return fields;
            offset += 4;
            fields.push_back({number, ProtoField::Kind::Fixed, 0, {}});
        } else {
            return fields;
        }
    }
    return fields;
}

std::vector<ProtoField> decodeProto(const std::vector<uint8_t>& blob) {
    return decodeProto(blob.data(), blob.size());
}

std::optional<uint64_t> lastVarint(const std::vector<ProtoField>& fs, uint32_t num) {
    for (auto it = fs.rbegin(); it != fs.rend(); ++it) {
        if (it->number == num && it->kind == ProtoField::Kind::Varint) return it->varint;
    }
    return std::nullopt;
}

const std::vector<uint8_t>* firstBytes(const std::vector<ProtoField>& fs, uint32_t num) {
    for (const auto& f : fs) {
        if (f.number == num && f.kind == ProtoField::Kind::Bytes) return &f.bytes;
    }
    return nullptr;
}

std::vector<const std::vector<uint8_t>*> allBytes(const std::vector<ProtoField>& fs, uint32_t num) {
    std::vector<const std::vector<uint8_t>*> out;
    for (const auto& f : fs) {
        if (f.number == num && f.kind == ProtoField::Kind::Bytes) out.push_back(&f.bytes);
    }
    return out;
}

std::optional<std::string> lastText(const std::vector<ProtoField>& fs, uint32_t num) {
    for (auto it = fs.rbegin(); it != fs.rend(); ++it) {
        if (it->number == num && it->kind == ProtoField::Kind::Bytes && !it->bytes.empty()) {
            std::string s(reinterpret_cast<const char*>(it->bytes.data()), it->bytes.size());
            s = Formatting::trim(s);
            if (!s.empty()) return s;
        }
    }
    return std::nullopt;
}

std::optional<int64_t> parseTimestamp(const std::vector<uint8_t>& blob) {
    auto fs = decodeProto(blob);
    auto secs = lastVarint(fs, 1);
    if (!secs || *secs <= 1'577'836'800ULL || *secs >= 2'524'608'000ULL) return std::nullopt;
    return static_cast<int64_t>(*secs);
}

struct ParsedModelUsage {
    std::optional<uint64_t> modelId;
    uint64_t inputTokens = 0;
    uint64_t totalOutputTokens = 0;
    uint64_t cacheCreationTokens = 0;
    uint64_t cacheReadTokens = 0;
    uint64_t reasoningTokens = 0;
    uint64_t visibleOutputTokens = 0;
    std::optional<std::string> messageId;
    std::optional<std::string> responseId;
    std::optional<std::string> providerMessageId;

    bool hasTokens() const {
        return inputTokens > 0 || totalOutputTokens > 0 || cacheCreationTokens > 0 ||
               cacheReadTokens > 0 || reasoningTokens > 0 || visibleOutputTokens > 0;
    }

    std::vector<std::string> identityKeys() const {
        std::vector<std::string> keys;
        if (responseId && !responseId->empty()) keys.push_back("resp:" + *responseId);
        if (providerMessageId && !providerMessageId->empty()) keys.push_back("prov:" + *providerMessageId);
        if (messageId && !messageId->empty()) keys.push_back("msg:" + *messageId);
        return keys;
    }

    static ParsedModelUsage decode(const std::vector<uint8_t>& blob) {
        auto fs = decodeProto(blob);
        ParsedModelUsage u;
        if (auto m = lastVarint(fs, 1); m && *m != 0) u.modelId = *m;
        u.inputTokens = lastVarint(fs, 2).value_or(0);
        u.totalOutputTokens = lastVarint(fs, 3).value_or(0);
        u.cacheCreationTokens = lastVarint(fs, 4).value_or(0);
        u.cacheReadTokens = lastVarint(fs, 5).value_or(0);
        u.reasoningTokens = lastVarint(fs, 9).value_or(0);
        u.visibleOutputTokens = lastVarint(fs, 10).value_or(0);
        u.messageId = lastText(fs, 7);
        u.responseId = lastText(fs, 11);
        u.providerMessageId = lastText(fs, 12);
        return u;
    }
};

std::string modelNameFromId(uint64_t id) {
    switch (id) {
        case 246: return "Gemini 2.5 Pro";
        case 312: return "Gemini 2.5 Flash";
        case 313: case 329: return "Gemini 2.5 Flash Thinking";
        case 330: return "Gemini 2.5 Flash Lite";
        case 281: case 282: return "Claude 4 Sonnet";
        case 290: case 291: return "Claude 4 Opus";
        case 333: case 334: return "Claude 4.5 Sonnet";
        case 340: case 341: return "Claude 4.5 Haiku";
        case 342: return "GPT-OSS 120B (Medium)";
        case 1318: return "Gemini 3.8 Flash (High)";
        case 1319: return "Gemini 3.8 Flash (Medium)";
        case 1320: return "Gemini 3.8 Flash (Low)";
        case 1298: return "Gemini 3.7 Flash (High)";
        case 1299: return "Gemini 3.7 Flash (Medium)";
        case 1300: return "Gemini 3.7 Flash (Low)";
        case 1071: return "Gemini 3.6 Flash (High)";
        case 1072: return "Gemini 3.6 Flash (Medium)";
        case 1073: return "Gemini 3.6 Flash (Low)";
        default:
            return id >= 1000 ? ("model_placeholder_m" + std::to_string(id - 1000))
                              : ("antigravity-model-" + std::to_string(id));
    }
}

bool isPreferredModelName(const std::string& candidate, const std::string& existing) {
    auto isPlaceholder = [](const std::string& s) {
        return s == "Gemini" || s.rfind("model_placeholder_", 0) == 0 || s.rfind("antigravity-model-", 0) == 0;
    };
    if (isPlaceholder(existing)) {
        return !isPlaceholder(candidate);
    }
    if (candidate.find(' ') != std::string::npos && existing.find(' ') == std::string::npos) {
        return true;
    }
    return false;
}

std::optional<int64_t> readTrajectoryTimestamp(sqlite3* db) {
    if (!tableExists(db, "trajectory_metadata_blob")) return std::nullopt;
    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(db, "SELECT data FROM trajectory_metadata_blob ORDER BY rowid ASC LIMIT 1", -1, &stmt, nullptr) != SQLITE_OK) {
        return std::nullopt;
    }
    std::optional<int64_t> ts;
    if (sqlite3_step(stmt) == SQLITE_ROW) {
        if (auto blob = readBlob(stmt, 0)) {
            auto fs = decodeProto(*blob);
            if (const auto* tsBytes = firstBytes(fs, 2)) {
                ts = parseTimestamp(*tsBytes);
            }
        }
    }
    sqlite3_finalize(stmt);
    return ts;
}

struct ParsedRow {
    std::optional<std::string> model;
    std::optional<uint64_t> modelId;
    std::optional<int64_t> timestamp;
    std::optional<ParsedModelUsage> usage;
    std::vector<ParsedModelUsage> retryUsages;
};

std::vector<ParsedRow> readGenMetadataRows(sqlite3* db) {
    std::vector<ParsedRow> rows;
    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(db, "SELECT data FROM gen_metadata ORDER BY idx ASC LIMIT ?", -1, &stmt, nullptr) != SQLITE_OK) {
        return rows;
    }
    sqlite3_bind_int(stmt, 1, kMaxRowsPerTable);

    while (sqlite3_step(stmt) == SQLITE_ROW) {
        auto blob = readBlob(stmt, 0);
        if (!blob) continue;
        auto root = decodeProto(*blob);
        const auto* chatModel = firstBytes(root, 1);
        if (!chatModel) continue;
        auto cm = decodeProto(*chatModel);

        ParsedRow r;
        if (const auto* ub = firstBytes(cm, 4)) r.usage = ParsedModelUsage::decode(*ub);
        for (const auto* rb : allBytes(cm, 17)) {
            auto rf = decodeProto(*rb);
            if (const auto* rub = firstBytes(rf, 2)) {
                r.retryUsages.push_back(ParsedModelUsage::decode(*rub));
            }
        }
        if (const auto* gi = firstBytes(cm, 9)) {
            auto gif = decodeProto(*gi);
            if (const auto* tb = firstBytes(gif, 4)) {
                r.timestamp = parseTimestamp(*tb);
            }
        }
        r.model = lastText(cm, 21);
        if (!r.model) r.model = lastText(cm, 19);
        if (auto mid = lastVarint(cm, 3); mid && *mid != 0) r.modelId = *mid;
        rows.push_back(std::move(r));
    }
    sqlite3_finalize(stmt);
    return rows;
}

std::vector<ParsedRow> readStepRows(sqlite3* db) {
    std::vector<ParsedRow> rows;
    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(db, "SELECT metadata FROM steps WHERE metadata IS NOT NULL ORDER BY idx ASC LIMIT ?", -1, &stmt, nullptr) != SQLITE_OK) {
        return rows;
    }
    sqlite3_bind_int(stmt, 1, kMaxRowsPerTable);

    while (sqlite3_step(stmt) == SQLITE_ROW) {
        auto blob = readBlob(stmt, 0);
        if (!blob) continue;
        auto fs = decodeProto(*blob);

        ParsedRow r;
        if (const auto* ub = firstBytes(fs, 9)) r.usage = ParsedModelUsage::decode(*ub);
        for (const auto* rb : allBytes(fs, 28)) {
            auto rf = decodeProto(*rb);
            if (const auto* rub = firstBytes(rf, 2)) {
                r.retryUsages.push_back(ParsedModelUsage::decode(*rub));
            }
        }
        if (!r.usage && r.retryUsages.empty()) continue;

        if (const auto* mi = firstBytes(fs, 24)) {
            auto mif = decodeProto(*mi);
            r.model = lastText(mif, 12);
            if (!r.model) r.model = lastText(mif, 8);
            if (auto mid = lastVarint(mif, 1); mid && *mid != 0) r.modelId = *mid;
        }
        const auto* tb = firstBytes(fs, 8);
        if (!tb) tb = firstBytes(fs, 1);
        if (tb) r.timestamp = parseTimestamp(*tb);

        rows.push_back(std::move(r));
    }
    sqlite3_finalize(stmt);
    return rows;
}

std::vector<AntigravityModelTokenRow> sortedTopModels(const std::unordered_map<std::string, AntigravityTokenTotals>& m) {
    std::vector<AntigravityModelTokenRow> out;
    out.reserve(m.size());
    for (const auto& [k, v] : m) {
        out.push_back({k, v});
    }
    std::sort(out.begin(), out.end(), [](const AntigravityModelTokenRow& a, const AntigravityModelTokenRow& b) {
        return a.totals.totalTokens() > b.totals.totalTokens();
    });
    if (out.size() > 8) out.resize(8);
    return out;
}

} // namespace

std::wstring AntigravityLocalHistory::geminiHomeDir() const {
    wchar_t buf[MAX_PATH]{};
    DWORD len = GetEnvironmentVariableW(L"GEMINI_CLI_HOME", buf, MAX_PATH);
    if (len > 0 && len < MAX_PATH) {
        return std::wstring(buf, len);
    }
    len = GetEnvironmentVariableW(L"USERPROFILE", buf, MAX_PATH);
    if (len > 0 && len < MAX_PATH) {
        return std::wstring(buf, len) + L"\\.gemini";
    }
    return L".gemini";
}

std::wstring AntigravityLocalHistory::desktopConversationsDir() const {
    return geminiHomeDir() + L"\\antigravity\\conversations";
}

std::wstring AntigravityLocalHistory::cliConversationsDir() const {
    return geminiHomeDir() + L"\\antigravity-cli\\conversations";
}

AntigravityLocalHistory::ScanRootResult AntigravityLocalHistory::scanRoot(const std::wstring& dir) {
    ScanRootResult result;
    std::wstring pattern = dir + L"\\*.db";
    WIN32_FIND_DATAW fd{};
    HANDLE hFind = FindFirstFileW(pattern.c_str(), &fd);
    if (hFind == INVALID_HANDLE_VALUE) return result;

    struct DbCandidate {
        std::wstring path;
        FileStamp dbStamp;
        FileStamp walStamp;
        uint64_t sortTime = 0;
    };
    std::vector<DbCandidate> files;

    do {
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
        std::wstring full = dir + L"\\" + fd.cFileName;
        FileStamp dbSt;
        dbSt.exists = true;
        dbSt.size = (static_cast<uint64_t>(fd.nFileSizeHigh) << 32) | fd.nFileSizeLow;
        dbSt.mtime = (static_cast<uint64_t>(fd.ftLastWriteTime.dwHighDateTime) << 32) | fd.ftLastWriteTime.dwLowDateTime;
        dbSt.mtimeUnix = fileTimeToUnix(fd.ftLastWriteTime);

        FileStamp walSt = statFile(full + L"-wal");
        uint64_t sortTime = std::max(dbSt.mtime, walSt.mtime);
        files.push_back({std::move(full), dbSt, walSt, sortTime});
    } while (FindNextFileW(hFind, &fd));
    FindClose(hFind);

    std::sort(files.begin(), files.end(), [](const DbCandidate& a, const DbCandidate& b) {
        return a.sortTime > b.sortTime;
    });
    if (files.size() > static_cast<size_t>(kMaxFilesPerRoot)) {
        files.resize(kMaxFilesPerRoot);
    }

    for (const auto& cand : files) {
        bool hitCache = false;
        bool validDb = false;
        std::vector<UsageEvent> events;

        {
            std::lock_guard<std::mutex> lock(cacheMutex_);
            auto it = fileCache_.find(cand.path);
            if (it != fileCache_.end() &&
                it->second.dbSize == cand.dbStamp.size &&
                it->second.dbMtime == cand.dbStamp.mtime &&
                it->second.walSize == cand.walStamp.size &&
                it->second.walMtime == cand.walStamp.mtime) {
                hitCache = true;
                validDb = it->second.validConversationDb;
                events = it->second.events;
            }
        }

        if (!hitCache) {
            int64_t fallback = cand.walStamp.exists && cand.walStamp.mtimeUnix > cand.dbStamp.mtimeUnix
                                   ? cand.walStamp.mtimeUnix
                                   : cand.dbStamp.mtimeUnix;
            auto parsed = parseDatabase(cand.path, fallback);
            CachedDbEntry entry;
            entry.dbSize = cand.dbStamp.size;
            entry.dbMtime = cand.dbStamp.mtime;
            entry.walSize = cand.walStamp.size;
            entry.walMtime = cand.walStamp.mtime;
            if (parsed) {
                validDb = true;
                entry.validConversationDb = true;
                events = *parsed;
                entry.events = std::move(*parsed);
            }
            std::lock_guard<std::mutex> lock(cacheMutex_);
            fileCache_[cand.path] = std::move(entry);
        }

        if (validDb) {
            ++result.dbCount;
            result.events.insert(result.events.end(), events.begin(), events.end());
        }
    }

    return result;
}

std::optional<std::vector<AntigravityLocalHistory::UsageEvent>> AntigravityLocalHistory::parseDatabase(
    const std::wstring& dbPath, int64_t fallbackUnix) {
    sqlite3* db = openReadOnlySqlite(dbPath);
    if (!db) return std::nullopt;

    struct SqliteCloser {
        sqlite3* p;
        ~SqliteCloser() { if (p) sqlite3_close(p); }
    } closer{db};

    if (!tableExists(db, "gen_metadata")) return std::nullopt;

    auto trajectoryTs = readTrajectoryTimestamp(db);
    auto genRows = readGenMetadataRows(db);
    std::optional<std::string> defaultModel;
    for (auto it = genRows.rbegin(); it != genRows.rend(); ++it) {
        if (it->model && !it->model->empty()) {
            defaultModel = it->model;
            break;
        }
    }

    std::vector<UsageEvent> merged;
    std::unordered_map<std::string, size_t> identityToIdx;

    auto upsert = [&](const ParsedModelUsage& u, const std::optional<std::string>& model,
                      std::optional<int64_t> ts, int tsRank) {
        if (!u.hasTokens()) return;
        uint64_t effOut = std::max(u.totalOutputTokens, u.visibleOutputTokens + u.reasoningTokens);
        std::string resolvedModel;
        if (model && !model->empty()) resolvedModel = *model;
        else if (u.modelId) resolvedModel = modelNameFromId(*u.modelId);
        else if (defaultModel) resolvedModel = *defaultModel;
        else resolvedModel = "Gemini";

        int64_t resolvedTs = ts ? *ts : (trajectoryTs ? *trajectoryTs : fallbackUnix);
        int resolvedRank = ts ? tsRank : (trajectoryTs ? 1 : 0);
        auto keys = u.identityKeys();

        for (const auto& k : keys) {
            auto it = identityToIdx.find(k);
            if (it != identityToIdx.end()) {
                size_t idx = it->second;
                auto& ev = merged[idx];
                ev.inputTokens = std::max(ev.inputTokens, u.inputTokens);
                ev.outputTokens = std::max(ev.outputTokens, effOut);
                ev.thinkingTokens = std::max(ev.thinkingTokens, u.reasoningTokens);
                ev.cacheReadTokens = std::max(ev.cacheReadTokens, u.cacheReadTokens);
                ev.cacheCreationTokens = std::max(ev.cacheCreationTokens, u.cacheCreationTokens);
                if (resolvedRank > ev.timestampRank) {
                    ev.timestampUnix = resolvedTs;
                    ev.timestampRank = resolvedRank;
                }
                if (isPreferredModelName(resolvedModel, ev.model)) {
                    ev.model = resolvedModel;
                }
                for (const auto& nk : keys) identityToIdx[nk] = idx;
                return;
            }
        }

        UsageEvent ev;
        ev.timestampUnix = resolvedTs;
        ev.timestampRank = resolvedRank;
        ev.model = std::move(resolvedModel);
        ev.inputTokens = u.inputTokens;
        ev.outputTokens = effOut;
        ev.thinkingTokens = u.reasoningTokens;
        ev.cacheReadTokens = u.cacheReadTokens;
        ev.cacheCreationTokens = u.cacheCreationTokens;

        size_t newIdx = merged.size();
        merged.push_back(std::move(ev));
        for (const auto& k : keys) identityToIdx[k] = newIdx;
    };

    if (tableExists(db, "steps")) {
        auto stepRows = readStepRows(db);
        for (const auto& row : stepRows) {
            std::optional<std::string> model = row.model;
            if (!model && row.modelId) model = modelNameFromId(*row.modelId);
            if (row.usage) upsert(*row.usage, model, row.timestamp, 3);
            for (const auto& ru : row.retryUsages) upsert(ru, model, row.timestamp, 3);
        }
    }

    std::optional<std::string> activeModel;
    for (const auto& row : genRows) {
        std::optional<std::string> rowModel = row.model;
        if (!rowModel && row.modelId) rowModel = modelNameFromId(*row.modelId);
        if (rowModel) activeModel = rowModel;
        if (row.usage) upsert(*row.usage, activeModel, row.timestamp, 3);
        for (const auto& ru : row.retryUsages) upsert(ru, activeModel, row.timestamp, 3);
    }

    return merged;
}

AntigravityLocalHistorySnapshot AntigravityLocalHistory::scan(int64_t nowUnixSec) {
    if (nowUnixSec <= 0) nowUnixSec = Formatting::nowUnixSec();
    int64_t startOfToday = Formatting::startOfLocalTodayUnixSec(nowUnixSec);
    int64_t sevenDaysAgo = nowUnixSec - 7LL * 86400LL;
    int64_t currentHourFloor = (nowUnixSec / 3600LL) * 3600LL;
    int64_t twelveHoursStart = currentHourFloor - 11LL * 3600LL;

    auto desktopRes = scanRoot(desktopConversationsDir());
    auto cliRes = scanRoot(cliConversationsDir());

    AntigravityLocalHistorySnapshot snap;
    snap.desktopSessionCount = desktopRes.dbCount;
    snap.cliSessionCount = cliRes.dbCount;
    snap.desktopHourly12.assign(12, 0);
    snap.allHourly12.assign(12, 0);
    snap.scannedAtUnix = nowUnixSec;

    std::unordered_map<std::string, AntigravityTokenTotals> dModels7d, dModelsAll;
    std::unordered_map<std::string, AntigravityTokenTotals> aModels7d, aModelsAll;

    auto makeTotals = [](const UsageEvent& ev) {
        AntigravityTokenTotals t;
        t.inputTokens = ev.inputTokens;
        t.outputTokens = ev.outputTokens;
        t.thinkingTokens = ev.thinkingTokens;
        t.cacheReadTokens = ev.cacheReadTokens;
        t.cacheCreationTokens = ev.cacheCreationTokens;
        t.turns = 1;
        return t;
    };

    for (const auto& ev : desktopRes.events) {
        auto t = makeTotals(ev);
        snap.desktopAllTime.add(t);
        dModelsAll[ev.model].add(t);
        aModelsAll[ev.model].add(t);
        if (ev.timestampUnix >= sevenDaysAgo) {
            snap.desktopLast7Days.add(t);
            dModels7d[ev.model].add(t);
            aModels7d[ev.model].add(t);
        }
        if (ev.timestampUnix >= startOfToday) {
            snap.desktopToday.add(t);
        }
        if (ev.timestampUnix >= twelveHoursStart && ev.timestampUnix <= nowUnixSec + 3600) {
            int64_t bucket = (ev.timestampUnix - twelveHoursStart) / 3600LL;
            if (bucket >= 0 && bucket < 12) {
                snap.desktopHourly12[static_cast<size_t>(bucket)] += t.totalTokens();
                snap.allHourly12[static_cast<size_t>(bucket)] += t.totalTokens();
            }
        }
    }

    for (const auto& ev : cliRes.events) {
        auto t = makeTotals(ev);
        snap.cliAllTime.add(t);
        aModelsAll[ev.model].add(t);
        if (ev.timestampUnix >= sevenDaysAgo) {
            snap.cliLast7Days.add(t);
            aModels7d[ev.model].add(t);
        }
        if (ev.timestampUnix >= startOfToday) {
            snap.cliToday.add(t);
        }
        if (ev.timestampUnix >= twelveHoursStart && ev.timestampUnix <= nowUnixSec + 3600) {
            int64_t bucket = (ev.timestampUnix - twelveHoursStart) / 3600LL;
            if (bucket >= 0 && bucket < 12) {
                snap.allHourly12[static_cast<size_t>(bucket)] += t.totalTokens();
            }
        }
    }

    snap.topModelsDesktop7Days = sortedTopModels(dModels7d);
    snap.topModelsAll7Days = sortedTopModels(aModels7d);
    snap.topModelsDesktopAllTime = sortedTopModels(dModelsAll);
    snap.topModelsAllAllTime = sortedTopModels(aModelsAll);
    return snap;
}

} // namespace gg
