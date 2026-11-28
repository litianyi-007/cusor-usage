#include "Providers/Cursor/CursorAuth.h"
#include "Core/Diagnostics.h"
#include "Core/Formatting.h"

#include <windows.h>
#include <winsqlite/winsqlite3.h>

#include <vector>

namespace gg {

std::string cursorTokenSourceText(CursorTokenSource src) {
    switch (src) {
        case CursorTokenSource::Manual: return "手动保存";
        case CursorTokenSource::Auto: return "Cursor 本地自动读取";
        case CursorTokenSource::None: return "未配置";
    }
    return "未配置";
}

namespace {

std::vector<std::wstring> candidateCursorDbPaths() {
    std::vector<std::wstring> out;
    wchar_t buf[MAX_PATH]{};
    DWORD len = GetEnvironmentVariableW(L"APPDATA", buf, MAX_PATH);
    if (len > 0 && len < MAX_PATH) {
        out.push_back(std::wstring(buf, len) + L"\\Cursor\\User\\globalStorage\\state.vscdb");
    }
    len = GetEnvironmentVariableW(L"USERPROFILE", buf, MAX_PATH);
    if (len > 0 && len < MAX_PATH) {
        out.push_back(std::wstring(buf, len) + L"\\.config\\Cursor\\User\\globalStorage\\state.vscdb");
    }
    return out;
}

bool fileExists(const std::wstring& path) {
    DWORD attrs = GetFileAttributesW(path.c_str());
    return attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_DIRECTORY) == 0;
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

} // namespace

std::optional<LocalCursorAuth> CursorAuth::readLocalAuth() const {
    std::wstring dbPath;
    for (const auto& candidate : candidateCursorDbPaths()) {
        if (fileExists(candidate)) {
            dbPath = candidate;
            break;
        }
    }
    if (dbPath.empty()) return std::nullopt;

    std::string utf8Path = Formatting::toUtf8(dbPath);
    sqlite3* db = nullptr;
    bool opened = false;
    if (sqlite3_open_v2(utf8Path.c_str(), &db, SQLITE_OPEN_READONLY, nullptr) == SQLITE_OK && db) {
        sqlite3_busy_timeout(db, 1500);
        opened = true;
    } else {
        if (db) { sqlite3_close(db); db = nullptr; }
        // Fallback for cleanly closed WAL DB without sidecars
        if (!fileExists(dbPath + L"-wal")) {
            std::string uri = toSqliteImmutableUri(dbPath);
            if (sqlite3_open_v2(uri.c_str(), &db, SQLITE_OPEN_READONLY | SQLITE_OPEN_URI, nullptr) == SQLITE_OK && db) {
                opened = true;
            }
        }
    }
    if (!opened || !db) {
        if (db) sqlite3_close(db);
        return std::nullopt;
    }

    auto readKey = [&](const char* key) -> std::optional<std::string> {
        sqlite3_stmt* stmt = nullptr;
        if (sqlite3_prepare_v2(db, "SELECT value FROM ItemTable WHERE key = ? LIMIT 1", -1, &stmt, nullptr) != SQLITE_OK) {
            return std::nullopt;
        }
        sqlite3_bind_text(stmt, 1, key, -1, SQLITE_STATIC);
        std::optional<std::string> val;
        if (sqlite3_step(stmt) == SQLITE_ROW) {
            const unsigned char* text = sqlite3_column_text(stmt, 0);
            int bytes = sqlite3_column_bytes(stmt, 0);
            if (text && bytes > 0) {
                val = std::string(reinterpret_cast<const char*>(text), static_cast<size_t>(bytes));
            }
        }
        sqlite3_finalize(stmt);
        return val;
    };

    LocalCursorAuth auth;
    auth.accessToken = readKey("cursorAuth/accessToken");
    auth.refreshToken = readKey("cursorAuth/refreshToken");
    auth.email = readKey("cursorAuth/cachedEmail");
    auth.membershipType = readKey("cursorAuth/stripeMembershipType");

    sqlite3_close(db);
    return auth;
}

ResolvedCursorToken CursorAuth::resolveToken() const {
    Diagnostics::diagnose("CursorAuth::resolveToken start");
    if (auto cm = store_.loadCursorTokenFromCredMan(); cm && !cm->empty()) {
        Diagnostics::diagnose("CursorAuth::resolveToken hit Windows CredMan");
        return {cm, CursorTokenSource::Manual, std::nullopt, std::nullopt};
    }
    if (auto dp = store_.loadCursorTokenFromDpapiFile(); dp && !dp->empty()) {
        Diagnostics::diagnose("CursorAuth::resolveToken hit DPAPI config");
        return {dp, CursorTokenSource::Manual, std::nullopt, std::nullopt};
    }
    if (auto local = readLocalAuth(); local && local->accessToken && !local->accessToken->empty()) {
        Diagnostics::diagnose("CursorAuth::resolveToken hit local Cursor state.vscdb");
        return {local->accessToken, CursorTokenSource::Auto, local->email, local->membershipType};
    }
    Diagnostics::diagnose("CursorAuth::resolveToken none found");
    return {};
}

} // namespace gg
