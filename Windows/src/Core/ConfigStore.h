#pragma once

#include "Core/UsageModels.h"

#include <optional>
#include <string>

namespace gg {

/// Secure credential & settings storage on Windows:
/// 1) Windows Credential Manager (CredWriteW / CredReadW / CredDeleteW) for manual Cursor token
/// 2) DPAPI-encrypted fallback inside %LOCALAPPDATA%\GGUsage\config.json
/// 3) Startup registration in HKCU\Software\Microsoft\Windows\CurrentVersion\Run
/// Supports GGUSAGE_HOME env override for isolated self-checks.
class ConfigStore {
public:
    static std::wstring appDataDir();
    static bool isHomeOverridden();

    // Cursor manual token via Windows Credential Manager
    bool saveCursorTokenToCredMan(const std::string& token, const std::wstring& targetOverride = L"") const;
    std::optional<std::string> loadCursorTokenFromCredMan(const std::wstring& targetOverride = L"") const;
    bool clearCursorTokenFromCredMan(const std::wstring& targetOverride = L"") const;

    // Cursor manual token via DPAPI-encrypted field in config.json
    bool saveCursorTokenToDpapiFile(const std::string& token) const;
    std::optional<std::string> loadCursorTokenFromDpapiFile() const;
    bool clearCursorTokenFromDpapiFile() const;

    // Settings persistence
    AppSettings loadSettings() const;
    bool saveSettings(const AppSettings& settings) const;

    // Windows Startup (HKCU Run)
    static bool isLaunchAtStartupEnabled();
    static bool setLaunchAtStartup(bool enable);

private:
    static constexpr const wchar_t* kCredTarget = L"GGUsage/cursorAccessToken";
    static constexpr const wchar_t* kLegacyCredTarget = L"CursorUsage/accessToken";
    static constexpr const wchar_t* kRunRegSubKey = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
    static constexpr const wchar_t* kRunValueName = L"GGUsage";

    std::wstring configFilePath() const;
    static std::optional<std::string> dpapiEncryptToBase64(const std::string& plain);
    static std::optional<std::string> dpapiDecryptFromBase64(const std::string& b64);
};

} // namespace gg
