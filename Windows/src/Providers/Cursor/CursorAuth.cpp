#include "Providers/Cursor/CursorAuth.h"
#include "Core/Diagnostics.h"
#include "Core/Formatting.h"
#include "Core/Json.h"

#include <windows.h>
#include <bcrypt.h>
#include <wincrypt.h>
#include <winsqlite/winsqlite3.h>

#include <cstring>
#include <fstream>
#include <sstream>
#include <vector>

namespace gg {

std::string cursorTokenSourceText(CursorTokenSource src) {
    switch (src) {
        case CursorTokenSource::Manual: return "手动保存";
        case CursorTokenSource::Auto: return "本地自动读取";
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

void secureWipe(std::string& s) {
    if (!s.empty()) SecureZeroMemory(s.data(), s.size());
    s.clear();
}

void secureWipe(std::vector<uint8_t>& v) {
    if (!v.empty()) SecureZeroMemory(v.data(), v.size());
    v.clear();
}

bool ntSuccess(NTSTATUS status) { return status >= 0; }

bool isCursorSafeStorage(std::string_view value) {
    constexpr std::string_view kPrefix = "cursor-safe-storage:";
    return value.size() > kPrefix.size() && value.substr(0, kPrefix.size()) == kPrefix;
}

std::string_view stripSafeStorageEnvelope(std::string_view value) {
    constexpr std::string_view kPrefix = "cursor-safe-storage:";
    value.remove_prefix(kPrefix.size());
    // Envelope version, e.g. "v1:<base64>".
    if (!value.empty() && value[0] == 'v') {
        size_t i = 1;
        while (i < value.size() && value[i] >= '0' && value[i] <= '9') ++i;
        if (i > 1 && i < value.size() && value[i] == ':') {
            value.remove_prefix(i + 1);
        }
    }
    return value;
}

bool isPlausibleAccessToken(std::string_view token) {
    if (token.size() < 20 || token.size() > 16384) return false;
    if (isCursorSafeStorage(token)) return false;
    for (unsigned char c : token) {
        if (c <= 0x20 || c >= 0x7f) return false;
    }
    return true;
}

std::string trimToken(std::string s) {
    auto isWs = [](unsigned char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; };
    size_t begin = 0;
    while (begin < s.size() && isWs(static_cast<unsigned char>(s[begin]))) ++begin;
    size_t end = s.size();
    while (end > begin && isWs(static_cast<unsigned char>(s[end - 1]))) --end;
    if (begin == 0 && end == s.size()) return s;
    std::string out = s.substr(begin, end - begin);
    secureWipe(s);
    return out;
}

std::optional<std::vector<uint8_t>> base64Decode(std::string_view text) {
    std::string cleaned;
    cleaned.reserve(text.size() + 4);
    for (unsigned char c : text) {
        if (c == '\r' || c == '\n' || c == ' ' || c == '\t') continue;
        if (c == '-') c = '+';
        else if (c == '_') c = '/';
        cleaned.push_back(static_cast<char>(c));
    }
    if (cleaned.empty()) return std::nullopt;
    while (cleaned.size() % 4 != 0) cleaned.push_back('=');

    DWORD binLen = 0;
    if (!CryptStringToBinaryA(cleaned.c_str(), static_cast<DWORD>(cleaned.size()), CRYPT_STRING_BASE64,
                              nullptr, &binLen, nullptr, nullptr) ||
        binLen == 0) {
        return std::nullopt;
    }
    std::vector<uint8_t> bin(binLen);
    if (!CryptStringToBinaryA(cleaned.c_str(), static_cast<DWORD>(cleaned.size()), CRYPT_STRING_BASE64,
                              bin.data(), &binLen, nullptr, nullptr)) {
        return std::nullopt;
    }
    bin.resize(binLen);
    return bin;
}

std::optional<std::vector<uint8_t>> dpapiUnprotect(const uint8_t* data, size_t len) {
    if (!data || len == 0 || len > 1024 * 1024) return std::nullopt;
    DATA_BLOB in{};
    in.pbData = const_cast<BYTE*>(reinterpret_cast<const BYTE*>(data));
    in.cbData = static_cast<DWORD>(len);
    DATA_BLOB out{};
    if (!CryptUnprotectData(&in, nullptr, nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &out) ||
        !out.pbData || out.cbData == 0) {
        return std::nullopt;
    }
    std::vector<uint8_t> plain(out.pbData, out.pbData + out.cbData);
    SecureZeroMemory(out.pbData, out.cbData);
    LocalFree(out.pbData);
    return plain;
}

std::optional<std::vector<uint8_t>> loadCursorOsCryptKey(const std::wstring& localStatePath) {
    std::ifstream ifs(localStatePath, std::ios::binary);
    if (!ifs) return std::nullopt;
    std::ostringstream oss;
    oss << ifs.rdbuf();
    auto parsed = JsonValue::parse(oss.str());
    if (!parsed) return std::nullopt;
    const JsonValue* osCrypt = parsed->get("os_crypt");
    if (!osCrypt) return std::nullopt;
    auto encoded = osCrypt->getString("encrypted_key");
    if (!encoded || encoded->empty()) return std::nullopt;

    auto blob = base64Decode(*encoded);
    if (!blob || blob->size() <= 5) return std::nullopt;
    if (std::memcmp(blob->data(), "DPAPI", 5) != 0) {
        secureWipe(*blob);
        return std::nullopt;
    }
    auto key = dpapiUnprotect(blob->data() + 5, blob->size() - 5);
    secureWipe(*blob);
    if (!key || key->size() != 32) {
        if (key) secureWipe(*key);
        return std::nullopt;
    }
    return key;
}

std::optional<std::string> aes256GcmDecrypt(const std::vector<uint8_t>& key, const uint8_t* nonce, size_t nonceLen,
                                            const uint8_t* cipher, size_t cipherLen, const uint8_t* tag, size_t tagLen) {
    if (key.size() != 32 || !nonce || nonceLen == 0 || !cipher || cipherLen == 0 || !tag || tagLen == 0) {
        return std::nullopt;
    }

    BCRYPT_ALG_HANDLE alg = nullptr;
    if (!ntSuccess(BCryptOpenAlgorithmProvider(&alg, BCRYPT_AES_ALGORITHM, nullptr, 0))) {
        return std::nullopt;
    }
    NTSTATUS st = BCryptSetProperty(alg, BCRYPT_CHAINING_MODE,
                                    reinterpret_cast<PUCHAR>(const_cast<wchar_t*>(BCRYPT_CHAIN_MODE_GCM)),
                                    static_cast<ULONG>(sizeof(BCRYPT_CHAIN_MODE_GCM)), 0);
    if (!ntSuccess(st)) {
        BCryptCloseAlgorithmProvider(alg, 0);
        return std::nullopt;
    }

    DWORD objLen = 0;
    DWORD cb = 0;
    st = BCryptGetProperty(alg, BCRYPT_OBJECT_LENGTH, reinterpret_cast<PUCHAR>(&objLen), sizeof(objLen), &cb, 0);
    if (!ntSuccess(st) || objLen == 0) {
        BCryptCloseAlgorithmProvider(alg, 0);
        return std::nullopt;
    }

    std::vector<uint8_t> keyObj(objLen);
    BCRYPT_KEY_HANDLE hKey = nullptr;
    st = BCryptGenerateSymmetricKey(alg, &hKey, keyObj.data(), objLen, const_cast<PUCHAR>(key.data()),
                                    static_cast<ULONG>(key.size()), 0);
    if (!ntSuccess(st)) {
        secureWipe(keyObj);
        BCryptCloseAlgorithmProvider(alg, 0);
        return std::nullopt;
    }

    std::vector<uint8_t> tagCopy(tag, tag + tagLen);
    BCRYPT_AUTHENTICATED_CIPHER_MODE_INFO info;
    BCRYPT_INIT_AUTH_MODE_INFO(info);
    info.pbNonce = const_cast<PUCHAR>(nonce);
    info.cbNonce = static_cast<ULONG>(nonceLen);
    info.pbTag = tagCopy.data();
    info.cbTag = static_cast<ULONG>(tagCopy.size());

    std::string plain(cipherLen, '\0');
    ULONG outLen = 0;
    st = BCryptDecrypt(hKey, const_cast<PUCHAR>(cipher), static_cast<ULONG>(cipherLen), &info, nullptr, 0,
                       reinterpret_cast<PUCHAR>(plain.data()), static_cast<ULONG>(plain.size()), &outLen, 0);

    BCryptDestroyKey(hKey);
    secureWipe(keyObj);
    secureWipe(tagCopy);
    BCryptCloseAlgorithmProvider(alg, 0);

    if (!ntSuccess(st)) {
        secureWipe(plain);
        return std::nullopt;
    }
    plain.resize(outLen);
    return plain;
}

std::wstring parentDir(std::wstring path) {
    while (!path.empty() && (path.back() == L'\\' || path.back() == L'/')) path.pop_back();
    auto pos = path.find_last_of(L"\\/");
    if (pos == std::wstring::npos) return {};
    return path.substr(0, pos);
}

std::vector<std::wstring> candidateLocalStatePaths(const std::wstring& dbPath) {
    std::vector<std::wstring> out;
    std::wstring cursorDir = parentDir(parentDir(parentDir(dbPath)));
    if (!cursorDir.empty()) out.push_back(cursorDir + L"\\Local State");

    wchar_t buf[MAX_PATH]{};
    DWORD len = GetEnvironmentVariableW(L"APPDATA", buf, MAX_PATH);
    if (len > 0 && len < MAX_PATH) {
        out.push_back(std::wstring(buf, len) + L"\\Cursor\\Local State");
    }

    std::vector<std::wstring> uniq;
    for (const auto& path : out) {
        bool seen = false;
        for (const auto& existing : uniq) {
            if (_wcsicmp(path.c_str(), existing.c_str()) == 0) {
                seen = true;
                break;
            }
        }
        if (!seen) uniq.push_back(path);
    }
    return uniq;
}

std::optional<std::string> decryptCursorSafeStorage(std::string_view stored, const std::wstring& localStatePath) {
    if (!isCursorSafeStorage(stored)) return std::nullopt;
    auto raw = base64Decode(stripSafeStorageEnvelope(stored));
    constexpr size_t kPrefix = 3;
    constexpr size_t kNonce = 12;
    constexpr size_t kTag = 16;
    if (!raw || raw->size() < kPrefix + kNonce + kTag + 1) return std::nullopt;

    std::optional<std::string> plain;
    const auto& blob = *raw;
    if (blob[0] == 'v' && blob[1] == '1' && blob[2] == '0') {
        auto key = loadCursorOsCryptKey(localStatePath);
        if (key) {
            const uint8_t* nonce = blob.data() + kPrefix;
            const uint8_t* cipher = blob.data() + kPrefix + kNonce;
            size_t cipherLen = blob.size() - kPrefix - kNonce - kTag;
            const uint8_t* tag = blob.data() + blob.size() - kTag;
            plain = aes256GcmDecrypt(*key, nonce, kNonce, cipher, cipherLen, tag, kTag);
            secureWipe(*key);
        }
    } else {
        auto legacy = dpapiUnprotect(blob.data(), blob.size());
        if (legacy && !legacy->empty()) {
            plain = std::string(reinterpret_cast<const char*>(legacy->data()), legacy->size());
            secureWipe(*legacy);
        }
    }
    secureWipe(*raw);
    if (!plain) return std::nullopt;

    std::string trimmed = trimToken(std::move(*plain));
    if (!isPlausibleAccessToken(trimmed)) {
        secureWipe(trimmed);
        return std::nullopt;
    }
    return trimmed;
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

    // Newer Cursor clients wrap the access token as cursor-safe-storage:v1:<base64(v10 AES-GCM)>.
    // Decrypt with the same-user DPAPI key from Cursor's Local State. Never send the ciphertext.
    if (auth.accessToken && isCursorSafeStorage(*auth.accessToken)) {
        std::optional<std::string> plain;
        for (const auto& path : candidateLocalStatePaths(dbPath)) {
            if (!fileExists(path)) continue;
            plain = decryptCursorSafeStorage(*auth.accessToken, path);
            if (plain) break;
        }
        if (plain) {
            auth.accessToken = std::move(plain);
            Diagnostics::diagnose("CursorAuth decrypted cursor-safe-storage accessToken");
        } else {
            auth.encryptedLocalStorage = true;
            auth.accessToken.reset();
            Diagnostics::diagnose("CursorAuth failed to decrypt cursor-safe-storage accessToken");
        }
    }
    if (auth.refreshToken && isCursorSafeStorage(*auth.refreshToken)) {
        auth.refreshToken.reset();
    }

    sqlite3_close(db);
    return auth;
}

ResolvedCursorToken CursorAuth::resolveToken() const {
    Diagnostics::diagnose("CursorAuth::resolveToken start");
    if (auto cm = store_.loadCursorTokenFromCredMan(); cm && !cm->empty()) {
        Diagnostics::diagnose("CursorAuth::resolveToken hit Windows CredMan");
        return {cm, CursorTokenSource::Manual, std::nullopt, std::nullopt, false};
    }
    if (auto dp = store_.loadCursorTokenFromDpapiFile(); dp && !dp->empty()) {
        Diagnostics::diagnose("CursorAuth::resolveToken hit DPAPI config");
        return {dp, CursorTokenSource::Manual, std::nullopt, std::nullopt, false};
    }
    if (auto local = readLocalAuth()) {
        if (local->accessToken && !local->accessToken->empty()) {
            Diagnostics::diagnose("CursorAuth::resolveToken hit local Cursor state.vscdb");
            return {local->accessToken, CursorTokenSource::Auto, local->email, local->membershipType, false};
        }
        if (local->encryptedLocalStorage) {
            Diagnostics::diagnose("CursorAuth::resolveToken local state.vscdb token uses cursor-safe-storage");
            return {std::nullopt, CursorTokenSource::None, local->email, local->membershipType, true};
        }
    }
    Diagnostics::diagnose("CursorAuth::resolveToken none found");
    return {};
}

} // namespace gg
