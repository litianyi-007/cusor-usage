#include "Core/Diagnostics.h"
#include "Core/Formatting.h"
#include "State/AppState.h"
#include "Tools/Screenshot.h"
#include "Tools/SelfCheck.h"
#include "UI/BrandIcon.h"
#include "UI/DwmGlass.h"
#include "UI/FloatingHudWindow.h"
#include "UI/SettingsWindow.h"
#include "UI/TrayIcon.h"

#include <commctrl.h>
#include <fcntl.h>
#include <io.h>
#include <objbase.h>
#include <shellapi.h>
#include <windows.h>

#include <cstdio>
#include <iostream>
#include <string>
#include <vector>

namespace {

void bindCliStdio() {
    HANDLE hOut = GetStdHandle(STD_OUTPUT_HANDLE);
    DWORD outType = (hOut && hOut != INVALID_HANDLE_VALUE) ? GetFileType(hOut) : FILE_TYPE_UNKNOWN;
    if (outType == FILE_TYPE_DISK || outType == FILE_TYPE_PIPE || outType == FILE_TYPE_CHAR) {
        int fd = _open_osfhandle(reinterpret_cast<intptr_t>(hOut), _O_TEXT);
        if (fd != -1) {
            _dup2(fd, _fileno(stdout));
            setvbuf(stdout, nullptr, _IONBF, 0);
        }
        HANDLE hErr = GetStdHandle(STD_ERROR_HANDLE);
        if (hErr && hErr != INVALID_HANDLE_VALUE && GetFileType(hErr) != FILE_TYPE_UNKNOWN) {
            int efd = _open_osfhandle(reinterpret_cast<intptr_t>(hErr), _O_TEXT);
            if (efd != -1) {
                _dup2(efd, _fileno(stderr));
                setvbuf(stderr, nullptr, _IONBF, 0);
            }
        }
        std::ios::sync_with_stdio(true);
        return;
    }

    if (AttachConsole(ATTACH_PARENT_PROCESS)) {
        FILE* fOut = nullptr;
        FILE* fErr = nullptr;
        freopen_s(&fOut, "CONOUT$", "w", stdout);
        freopen_s(&fErr, "CONOUT$", "w", stderr);
        SetConsoleOutputCP(CP_UTF8);
        std::ios::sync_with_stdio(true);
    }
}

std::vector<std::wstring> parseArgs() {
    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    std::vector<std::wstring> out;
    if (argv) {
        for (int i = 0; i < argc; ++i) {
            out.emplace_back(argv[i]);
        }
        LocalFree(argv);
    }
    return out;
}

} // namespace

int WINAPI wWinMain(HINSTANCE hInst, HINSTANCE, PWSTR, int) {
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);

    auto args = parseArgs();
    for (size_t i = 1; i < args.size(); ++i) {
        if (args[i] == L"--selfcheck") {
            bindCliStdio();
            int code = gg::SelfCheck::run();
            CoUninitialize();
            return code;
        }
        if (args[i] == L"--screenshot") {
            bindCliStdio();
            std::wstring outDir = (i + 1 < args.size()) ? args[i + 1] : L"screenshots";
            int code = gg::Screenshot::run(outDir);
            CoUninitialize();
            return code;
        }
        if (args[i] == L"--ico") {
            bindCliStdio();
            std::wstring outFile = (i + 1 < args.size()) ? args[i + 1] : L"GGUsage.ico";
            bool ok = gg::BrandIcon::writeMultiResIco(outFile);
            std::cout << (ok ? "[ico] wrote " : "[ico] failed ") << gg::Formatting::toUtf8(outFile) << "\n";
            CoUninitialize();
            return ok ? 0 : 1;
        }
    }

    // Single-instance guard scoped to the current interactive desktop
    std::wstring mutexName = L"Local\\GGUsage_Windows_SingleInstance";
    if (HDESK hDesk = GetThreadDesktop(GetCurrentThreadId())) {
        wchar_t deskName[128]{};
        DWORD needed = 0;
        if (GetUserObjectInformationW(hDesk, UOI_NAME, deskName, sizeof(deskName), &needed) && deskName[0] != L'\0') {
            mutexName += L"_";
            mutexName += deskName;
        }
    }
    HANDLE hMutex = CreateMutexW(nullptr, TRUE, mutexName.c_str());
    if (hMutex && GetLastError() == ERROR_ALREADY_EXISTS) {
        HWND existing = FindWindowW(L"GGUsageFloatingHudClass", nullptr);
        if (existing) {
            PostMessageW(existing, gg::WM_APP_RESTORE_HUD, 0, 0);
            SetForegroundWindow(existing);
            CloseHandle(hMutex);
            CoUninitialize();
            return 0;
        }
        // Mutex held without a live window on this desktop; release and continue cleanly
        CloseHandle(hMutex);
        hMutex = nullptr;
    }

    INITCOMMONCONTROLSEX icc{sizeof(icc), ICC_STANDARD_CLASSES};
    InitCommonControlsEx(&icc);
    gg::DwmGlass::enableAppDarkMode();

    gg::Diagnostics::log("GGUsage Windows v" GGUSAGE_VERSION_STR " starting");

    gg::AppState appState;
    gg::SettingsWindow settingsWin(appState);

    gg::FloatingHudWindow* hudPtr = nullptr;
    gg::TrayIcon* trayPtr = nullptr;

    gg::FloatingHudWindow::Callbacks hudCb;
    hudCb.onOpenSettings = [&]() {
        settingsWin.showOrFocus(hInst);
    };
    hudCb.onQuit = [&]() {
        PostQuitMessage(0);
    };
    hudCb.onTrayRefreshNeeded = [&]() {
        if (trayPtr) trayPtr->updateVisuals(appState.snapshot());
        if (settingsWin.isOpen()) settingsWin.refreshFromState();
    };
    hudCb.onTrayMessage = [&](UINT ev, LPARAM) {
        if (trayPtr) trayPtr->handleTrayMessage(ev);
    };

    gg::FloatingHudWindow hud(appState, std::move(hudCb));
    hudPtr = &hud;
    if (!hud.create(hInst)) {
        gg::Diagnostics::log("Failed to create FloatingHudWindow");
        if (hMutex) CloseHandle(hMutex);
        CoUninitialize();
        return 1;
    }

    appState.setNotifyWindow(hud.hwnd());

    gg::TrayIcon::Actions trayAct;
    trayAct.isHudVisible = [&]() { return hudPtr->isVisible(); };
    trayAct.isHudExpanded = [&]() { return hudPtr->isExpanded(); };
    trayAct.onToggleHudVisible = [&]() {
        auto s = appState.settings();
        bool next = !hudPtr->isVisible();
        s.showFloatingHud = next;
        appState.updateSettings(s, true);
        if (next) hudPtr->show(false);
        else hudPtr->hide();
    };
    trayAct.onToggleHudExpanded = [&]() {
        if (!hudPtr->isVisible()) {
            auto s = appState.settings();
            s.showFloatingHud = true;
            appState.updateSettings(s, true);
            hudPtr->show(false);
        }
        hudPtr->toggleExpanded();
    };
    trayAct.onRefresh = [&]() { appState.refreshAll(); };
    trayAct.onOpenSettings = [&]() { settingsWin.showOrFocus(hInst); };
    trayAct.onOpenLog = [&]() {
        std::wstring logPath = gg::Diagnostics::logFilePath();
        ShellExecuteW(nullptr, L"open", logPath.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    };
    trayAct.onQuit = [&]() { PostQuitMessage(0); };

    gg::TrayIcon tray(appState, std::move(trayAct));
    trayPtr = &tray;
    tray.install(hud.hwnd());

    // Optional flags for quick startup preview
    for (size_t i = 1; i < args.size(); ++i) {
        if (args[i] == L"--expanded") {
            hud.show(true);
            hud.setExpanded(true);
        } else if (args[i] == L"--settings") {
            settingsWin.showOrFocus(hInst);
        }
    }

    // Kick off immediate concurrent cache-first background data load
    appState.refreshAll();

    MSG msg{};
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    appState.beginShutdown();
    tray.uninstall();
    settingsWin.closeWindow();
    if (hMutex) CloseHandle(hMutex);

    // Wait briefly for any in-flight background worker; if an external CLI call is still running,
    // exit cleanly via ExitProcess so Quit is always instant with zero use-after-free risk.
    for (int i = 0; i < 10 && appState.hasActiveWorkers(); ++i) {
        Sleep(20);
    }
    if (appState.hasActiveWorkers()) {
        ExitProcess(static_cast<UINT>(msg.wParam));
    }

    CoUninitialize();
    return static_cast<int>(msg.wParam);
}
