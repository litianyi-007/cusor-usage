#pragma once

#include "State/AppState.h"

#include <shellapi.h>
#include <windows.h>

#include <functional>
#include <string>

namespace gg {

class TrayIcon {
public:
    struct Actions {
        std::function<bool()> isHudVisible;
        std::function<bool()> isHudExpanded;
        std::function<void()> onToggleHudVisible;
        std::function<void()> onToggleHudExpanded;
        std::function<void()> onRefresh;
        std::function<void()> onOpenSettings;
        std::function<void()> onOpenLog;
        std::function<void()> onQuit;
    };

    TrayIcon(AppState& state, Actions actions);
    ~TrayIcon();

    bool install(HWND ownerHwnd);
    void uninstall();
    void updateVisuals(const UiSnapshot& snap);
    void handleTrayMessage(UINT eventMsg);
    void showContextMenu();

private:
    enum MenuCmd : UINT {
        kCmdToggleVisible = 1001,
        kCmdToggleExpand  = 1002,
        kCmdRefresh       = 1003,
        kCmdToggleTopmost = 1004,
        kCmdToggleClickTh = 1005,
        kCmdToggleSnap    = 1006,
        kCmdOpenSettings  = 1007,
        kCmdOpenLog       = 1008,
        kCmdQuit          = 1009,
    };

    AppState& state_;
    Actions actions_;
    HWND ownerHwnd_ = nullptr;
    bool installed_ = false;
    HICON currentIcon_ = nullptr;
    int lastBadgeStatus_ = -1;
    int lastIconSize_ = 0;
    std::wstring lastTooltip_;

    void rebuildIconIfNeeded(int badgeStatus);
};

} // namespace gg
