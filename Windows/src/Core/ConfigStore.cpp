#include "Core/ConfigStore.h"
#include "Core/Formatting.h"
#include "Core/Json.h"

#include <windows.h>
#include <wincrypt.h>
#include <wincred.h>

#include <algorithm>
#include <fstream>
#include <sstream>
#include <vector>

namespace gg {

bool ConfigStore::isHomeOverridden() {
    wchar_t buf[MAX_PATH]{};
    DWORD len = GetEnvironmentVariableW(L"GGUSAGE_HOME", buf, MAX_PATH);
    return len > 0;
}

std::wstring ConfigStore::appDataDir() {
    wchar_t buf[MAX_PATH]{};
    DWORD len = GetEnvironmentVariableW(L"GGUSAGE_HOME", buf, MAX_PATH);
    if (len > 0 && len < MAX_PATH) {
        return std::wstring(buf, len);
    }
    len = GetEnvironmentVariableW(L"LOCALAPPDATA", buf, MAX_PATH);
    if (len > 0 && len < MAX_PATH) {
        return std::wstring(buf, len) + L"\\GGUsage";
    }
    len = GetEnvironmentVariableW(L"USERPROFILE", buf, MAX_PATH);
    if (len > 0 && len < MAX_PATH) {
        return std::wstring(buf, len) + L"\\.ggusage";
    }
    return L".\\GGUsage";
}

std::wstring ConfigStore::configFilePath() const {
    return appDataDir() + L"\\config.json";
}

// MARK: - Windows Credential Manager

bool ConfigStore::saveCursorTokenToCredMan(const std::string& token, const std::wstring& targetOverride) const {
    std::wstring target = targetOverride.empty() ? std::wstring(kCredTarget) : targetOverride;
    if (token.size() > CRED_MAX_CREDENTIAL_BLOB_SIZE) {
        return false;
    }
    CREDENTIALW cred{};
    cred.Type = CRED_TYPE_GENERIC;
    cred.TargetName = const_cast<LPWSTR>(target.c_str());
    cred.CredentialBlobSize = static_cast<DWORD>(token.size());
    cred.CredentialBlob = reinterpret_cast<LPBYTE>(const_cast<char*>(token.data()));
    cred.Persist = CRED_PERSIST_LOCAL_MACHINE;
    cred.UserName = const_cast<LPWSTR>(L"GGUsage");
    return CredWriteW(&cred, 0) == TRUE;
}

std::optional<std::string> ConfigStore::loadCursorTokenFromCredMan(const std::wstring& targetOverride) const {
    auto readOne = [](const std::wstring& target) -> std::optional<std::string> {
        PCREDENTIALW pCred = nullptr;
        if (!CredReadW(target.c_str(), CRED_TYPE_GENERIC, 0, &pCred) || !pCred) {
            return std::nullopt;
        }
        std::string result;
        if (pCred->CredentialBlob && pCred->CredentialBlobSize > 0) {
            result.assign(reinterpret_cast<const char*>(pCred->CredentialBlob), pCred->CredentialBlobSize);
        }
        CredFree(pCred);
        return result.empty() ? std::nullopt : std::optional<std::string>(std::move(result));
    };

    if (!targetOverride.empty()) {
        return readOne(targetOverride);
    }
    if (auto cur = readOne(kCredTarget)) {
        return cur;
    }
    if (!isHomeOverridden()) {
        if (auto leg = readOne(kLegacyCredTarget)) {
            return leg;
        }
    }
    return std::nullopt;
}

bool ConfigStore::clearCursorTokenFromCredMan(const std::wstring& targetOverride) const {
    if (!targetOverride.empty()) {
        return CredDeleteW(targetOverride.c_str(), CRED_TYPE_GENERIC, 0) == TRUE;
    }
    bool a = CredDeleteW(kCredTarget, CRED_TYPE_GENERIC, 0) == TRUE;
    bool b = isHomeOverridden() ? false : (CredDeleteW(kLegacyCredTarget, CRED_TYPE_GENERIC, 0) == TRUE);
    return a || b;
}

// MARK: - DPAPI Base64 helpers

std::optional<std::string> ConfigStore::dpapiEncryptToBase64(const std::string& plain) {
    DATA_BLOB inBlob{};
    inBlob.pbData = reinterpret_cast<BYTE*>(const_cast<char*>(plain.data()));
    inBlob.cbData = static_cast<DWORD>(plain.size());

    DATA_BLOB outBlob{};
    if (!CryptProtectData(&inBlob, L"GGUsageCursorToken", nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &outBlob)) {
        return std::nullopt;
    }

    DWORD b64Len = 0;
    BOOL ok = CryptBinaryToStringA(outBlob.pbData, outBlob.cbData, CRYPT_STRING_BASE64 | CRYPT_STRING_NOCRLF, nullptr, &b64Len);
    std::string b64;
    if (ok && b64Len > 0) {
        b64.resize(b64Len);
        if (CryptBinaryToStringA(outBlob.pbData, outBlob.cbData, CRYPT_STRING_BASE64 | CRYPT_STRING_NOCRLF, b64.data(), &b64Len)) {
            while (!b64.empty() && b64.back() == '\0') b64.pop_back();
        } else {
            b64.clear();
        }
    }
    LocalFree(outBlob.pbData);
    return b64.empty() ? std::nullopt : std::optional<std::string>(std::move(b64));
}

std::optional<std::string> ConfigStore::dpapiDecryptFromBase64(const std::string& b64) {
    DWORD binLen = 0;
    if (!CryptStringToBinaryA(b64.c_str(), static_cast<DWORD>(b64.size()), CRYPT_STRING_BASE64, nullptr, &binLen, nullptr, nullptr) || binLen == 0) {
        return std::nullopt;
    }
    std::vector<BYTE> bin(binLen);
    if (!CryptStringToBinaryA(b64.c_str(), static_cast<DWORD>(b64.size()), CRYPT_STRING_BASE64, bin.data(), &binLen, nullptr, nullptr)) {
        return std::nullopt;
    }

    DATA_BLOB inBlob{};
    inBlob.pbData = bin.data();
    inBlob.cbData = binLen;
    DATA_BLOB outBlob{};
    if (!CryptUnprotectData(&inBlob, nullptr, nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &outBlob)) {
        return std::nullopt;
    }

    std::string plain(reinterpret_cast<const char*>(outBlob.pbData), outBlob.cbData);
    SecureZeroMemory(outBlob.pbData, outBlob.cbData);
    LocalFree(outBlob.pbData);
    return plain;
}

// MARK: - Config JSON helpers

namespace {

JsonValue loadRootJson(const std::wstring& path) {
    std::ifstream ifs(path, std::ios::binary);
    if (!ifs) return JsonValue(JsonValue::Object{});
    std::ostringstream oss;
    oss << ifs.rdbuf();
    auto parsed = JsonValue::parse(oss.str());
    if (parsed && parsed->isObject()) return std::move(*parsed);
    return JsonValue(JsonValue::Object{});
}

bool writeRootJsonAtomic(const std::wstring& dir, const std::wstring& path, const JsonValue& root) {
    CreateDirectoryW(dir.c_str(), nullptr);
    std::wstring tmpPath = path + L".tmp";
    {
        std::ofstream ofs(tmpPath, std::ios::binary | std::ios::trunc);
        if (!ofs) return false;
        std::string payload = root.dump(true);
        ofs.write(payload.data(), static_cast<std::streamsize>(payload.size()));
        ofs.flush();
        if (!ofs.good()) return false;
    }
    return MoveFileExW(tmpPath.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) == TRUE;
}

} // namespace

bool ConfigStore::saveCursorTokenToDpapiFile(const std::string& token) const {
    auto enc = dpapiEncryptToBase64(token);
    if (!enc) return false;
    JsonValue root = loadRootJson(configFilePath());
    auto* obj = root.asObjectMut();
    if (!obj) return false;
    (*obj)["cursorAccessTokenDpapi"] = JsonValue(*enc);
    obj->erase("cursorAccessToken");
    return writeRootJsonAtomic(appDataDir(), configFilePath(), root);
}

std::optional<std::string> ConfigStore::loadCursorTokenFromDpapiFile() const {
    JsonValue root = loadRootJson(configFilePath());
    if (auto enc = root.getString("cursorAccessTokenDpapi"); enc && !enc->empty()) {
        if (auto dec = dpapiDecryptFromBase64(*enc); dec && !dec->empty()) {
            return dec;
        }
    }
    if (auto plain = root.getString("cursorAccessToken"); plain && !plain->empty()) {
        return plain;
    }
    return std::nullopt;
}

bool ConfigStore::clearCursorTokenFromDpapiFile() const {
    JsonValue root = loadRootJson(configFilePath());
    auto* obj = root.asObjectMut();
    if (!obj) return false;
    bool changed = false;
    if (obj->erase("cursorAccessTokenDpapi") > 0) changed = true;
    if (obj->erase("cursorAccessToken") > 0) changed = true;
    if (changed) {
        writeRootJsonAtomic(appDataDir(), configFilePath(), root);
    }
    return changed;
}

// MARK: - Settings

AppSettings ConfigStore::loadSettings() const {
    AppSettings s;
    JsonValue root = loadRootJson(configFilePath());

    if (auto v = root.getInt("displayMode")) {
        s.displayMode = static_cast<HudDisplayMode>(std::clamp(*v, 0, 4));
    }
    if (auto v = root.getInt("glassMaterial")) {
        s.glassMaterial = static_cast<GlassMaterial>(std::clamp(*v, 0, 2));
    }
    if (auto v = root.getInt("animationQuality")) {
        s.animationQuality = static_cast<AnimationQuality>(std::clamp(*v, 0, 2));
    }
    if (auto v = root.getDouble("glassOpacity")) {
        s.glassOpacity = static_cast<float>(std::clamp(*v, 0.38, 0.96));
    }
    if (auto v = root.getInt("refreshIntervalSec")) {
        int r = *v;
        if (r == 30 || r == 60 || r == 120 || r == 300) s.refreshIntervalSec = r;
    }
    if (auto v = root.getBool("alwaysOnTop")) s.alwaysOnTop = *v;
    if (auto v = root.getBool("clickThrough")) s.clickThrough = *v;
    if (auto v = root.getBool("snapToEdges")) s.snapToEdges = *v;
    if (auto v = root.getBool("showFloatingHud")) s.showFloatingHud = *v;
    if (auto v = root.getBool("startExpanded")) s.startExpanded = *v;
    if (auto v = root.getBool("includeCliTokens")) s.includeCliTokens = *v;
    if (auto v = root.getString("agyCLIPath")) s.customAgyPath = *v;
    if (auto v = root.getString("codexHomePath")) s.customCodexPath = *v;
    if (auto v = root.getString("agentOrder")) s.agentOrder = parseAgentOrder(*v);
    if (auto hasPos = root.getBool("hasSavedPosition"); hasPos && *hasPos) {
        if (auto sx = root.getInt("savedX"), sy = root.getInt("savedY"); sx && sy) {
            s.hasSavedPosition = true;
            s.savedX = *sx;
            s.savedY = *sy;
        }
    }
    s.launchAtStartup = isHomeOverridden() ? false : isLaunchAtStartupEnabled();
    return s;
}

bool ConfigStore::saveSettings(const AppSettings& s) const {
    JsonValue root = loadRootJson(configFilePath());
    auto* obj = root.asObjectMut();
    if (!obj) return false;

    (*obj)["displayMode"] = JsonValue(static_cast<int>(s.displayMode));
    (*obj)["glassMaterial"] = JsonValue(static_cast<int>(s.glassMaterial));
    (*obj)["animationQuality"] = JsonValue(static_cast<int>(s.animationQuality));
    (*obj)["glassOpacity"] = JsonValue(static_cast<double>(s.glassOpacity));
    (*obj)["refreshIntervalSec"] = JsonValue(s.refreshIntervalSec);
    (*obj)["alwaysOnTop"] = JsonValue(s.alwaysOnTop);
    (*obj)["clickThrough"] = JsonValue(s.clickThrough);
    (*obj)["snapToEdges"] = JsonValue(s.snapToEdges);
    (*obj)["showFloatingHud"] = JsonValue(s.showFloatingHud);
    (*obj)["startExpanded"] = JsonValue(s.startExpanded);
    (*obj)["includeCliTokens"] = JsonValue(s.includeCliTokens);
    if (!s.customAgyPath.empty()) {
        (*obj)["agyCLIPath"] = JsonValue(s.customAgyPath);
    } else {
        obj->erase("agyCLIPath");
    }
    if (!s.customCodexPath.empty()) {
        (*obj)["codexHomePath"] = JsonValue(s.customCodexPath);
    } else {
        obj->erase("codexHomePath");
    }
    (*obj)["agentOrder"] = JsonValue(serializeAgentOrder(s.agentOrder));
    (*obj)["hasSavedPosition"] = JsonValue(s.hasSavedPosition);
    (*obj)["savedX"] = JsonValue(s.savedX);
    (*obj)["savedY"] = JsonValue(s.savedY);

    return writeRootJsonAtomic(appDataDir(), configFilePath(), root);
}

// MARK: - Startup Registry

bool ConfigStore::isLaunchAtStartupEnabled() {
    HKEY hKey = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kRunRegSubKey, 0, KEY_QUERY_VALUE, &hKey) != ERROR_SUCCESS) {
        return false;
    }
    DWORD type = 0;
    DWORD size = 0;
    bool exists = (RegQueryValueExW(hKey, kRunValueName, nullptr, &type, nullptr, &size) == ERROR_SUCCESS)
        && (type == REG_SZ || type == REG_EXPAND_SZ) && size > sizeof(wchar_t);
    RegCloseKey(hKey);
    return exists;
}

bool ConfigStore::setLaunchAtStartup(bool enable) {
    HKEY hKey = nullptr;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, kRunRegSubKey, 0, nullptr, 0, KEY_SET_VALUE, nullptr, &hKey, nullptr) != ERROR_SUCCESS) {
        return false;
    }
    bool ok = false;
    if (enable) {
        wchar_t exePath[MAX_PATH]{};
        DWORD len = GetModuleFileNameW(nullptr, exePath, MAX_PATH);
        if (len > 0 && len < MAX_PATH) {
            std::wstring cmd = L"\"" + std::wstring(exePath, len) + L"\"";
            DWORD bytes = static_cast<DWORD>((cmd.size() + 1) * sizeof(wchar_t));
            ok = (RegSetValueExW(hKey, kRunValueName, 0, REG_SZ,
                                 reinterpret_cast<const BYTE*>(cmd.c_str()), bytes) == ERROR_SUCCESS);
        }
    } else {
        LONG rc = RegDeleteValueW(hKey, kRunValueName);
        ok = (rc == ERROR_SUCCESS || rc == ERROR_FILE_NOT_FOUND);
    }
    RegCloseKey(hKey);
    return ok;
}

} // namespace gg
