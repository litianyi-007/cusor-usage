#include "Core/Diagnostics.h"
#include "Core/ConfigStore.h"
#include "Core/Formatting.h"

#include <windows.h>

#include <ctime>
#include <fstream>
#include <mutex>

namespace gg {

namespace {
std::mutex g_logMutex;

bool isDiagEnabled() {
    static const bool enabled = [] {
        wchar_t buf[16]{};
        DWORD len = GetEnvironmentVariableW(L"GGUSAGE_DIAG", buf, 16);
        return len > 0 && std::wstring_view(buf, len) == L"1";
    }();
    return enabled;
}
} // namespace

std::wstring Diagnostics::logFilePath() {
    return ConfigStore::appDataDir() + L"\\app.log";
}

void Diagnostics::log(std::string_view msg) {
    std::lock_guard<std::mutex> lock(g_logMutex);

    time_t now = std::time(nullptr);
    struct tm localTm {};
    localtime_s(&localTm, &now);
    char ts[32];
    std::snprintf(ts, sizeof(ts), "%04d-%02d-%02d %02d:%02d:%02d",
                  localTm.tm_year + 1900, localTm.tm_mon + 1, localTm.tm_mday,
                  localTm.tm_hour, localTm.tm_min, localTm.tm_sec);

    std::string line = "[" + std::string(ts) + "] [GGUsage] " + std::string(msg) + "\n";
    OutputDebugStringW(Formatting::toWide(line).c_str());

    std::wstring dir = ConfigStore::appDataDir();
    CreateDirectoryW(dir.c_str(), nullptr);
    std::wstring path = dir + L"\\app.log";

    // Rotate log if > 2 MiB
    WIN32_FILE_ATTRIBUTE_DATA attr{};
    if (GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &attr)) {
        uint64_t sz = (static_cast<uint64_t>(attr.nFileSizeHigh) << 32) | attr.nFileSizeLow;
        if (sz > 2 * 1024 * 1024) {
            std::wstring oldPath = dir + L"\\app.log.old";
            MoveFileExW(path.c_str(), oldPath.c_str(), MOVEFILE_REPLACE_EXISTING);
        }
    }

    std::ofstream ofs(path, std::ios::binary | std::ios::app);
    if (ofs) {
        ofs.write(line.data(), static_cast<std::streamsize>(line.size()));
    }
}

void Diagnostics::diagnose(std::string_view msg) {
    if (isDiagEnabled()) {
        log("[DIAG] " + std::string(msg));
    }
}

} // namespace gg
