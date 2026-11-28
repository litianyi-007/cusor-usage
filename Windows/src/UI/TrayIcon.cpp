#include "UI/TrayIcon.h"
#include "Core/Diagnostics.h"
#include "UI/BrandIcon.h"

#include <shellapi.h>

#include <algorithm>

namespace gg {

namespace {
constexpr UINT kTrayIconId = 1;
} // namespace

TrayIcon::TrayIcon(AppState& state, Actions actions)
    : state_(state), actions_(std::move(actions)) {}

TrayIcon::~TrayIcon() {
    uninstall();
}

void TrayIcon::rebuildIconIfNeeded(int badgeStatus) {
    UINT dpi = ownerHwnd_ ? GetDpiForWindow(ownerHwnd_) : 96;
    int iconPx = GetSystemMetricsForDpi(SM_CXSMICON, dpi);
    if (iconPx < 16) iconPx = 16;
    if (currentIcon_ && lastBadgeStatus_ == badgeStatus && lastIconSize_ == iconPx) {
        return;
    }
    HICON next = BrandIcon::createTrayIcon(iconPx, badgeStatus);
    if (next) {
        if (currentIcon_) DestroyIcon(currentIcon_);
        currentIcon_ = next;
        lastBadgeStatus_ = badgeStatus;
        lastIconSize_ = iconPx;
    }
}

bool TrayIcon::install(HWND ownerHwnd) {
    ownerHwnd_ = ownerHwnd;
    if (!ownerHwnd_) return false;

    auto snap = state_.snapshot();
    rebuildIconIfNeeded(snap.trayBadgeStatus());

    NOTIFYICONDATAW nid{};
    nid.cbSize = sizeof(nid);
    nid.hWnd = ownerHwnd_;
    nid.uID = kTrayIconId;
    nid.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP | NIF_SHOWTIP;
    nid.uCallbackMessage = WM_APP_TRAY_CALLBACK;
    nid.hIcon = currentIcon_;

    lastTooltip_ = snap.trayTooltip();
    wcsncpy_s(nid.szTip, lastTooltip_.c_str(), _TRUNCATE);

    if (!Shell_NotifyIconW(NIM_ADD, &nid)) {
        Diagnostics::log("TrayIcon: Shell_NotifyIconW(NIM_ADD) failed");
        return false;
    }

    nid.uVersion = NOTIFYICON_VERSION_4;
    Shell_NotifyIconW(NIM_SETVERSION, &nid);
    installed_ = true;
    return true;
}

void TrayIcon::uninstall() {
    if (installed_ && ownerHwnd_) {
        NOTIFYICONDATAW nid{};
        nid.cbSize = sizeof(nid);
        nid.hWnd = ownerHwnd_;
        nid.uID = kTrayIconId;
        Shell_NotifyIconW(NIM_DELETE, &nid);
        installed_ = false;
    }
    if (currentIcon_) {
        DestroyIcon(currentIcon_);
        currentIcon_ = nullptr;
    }
}

void TrayIcon::updateVisuals(const UiSnapshot& snap) {
    if (!installed_ || !ownerHwnd_) return;
    int badge = snap.trayBadgeStatus();
    std::wstring tip = snap.trayTooltip();
    UINT dpi = GetDpiForWindow(ownerHwnd_);
    int iconPx = std::max(16, GetSystemMetricsForDpi(SM_CXSMICON, dpi));

    bool iconChanged = (badge != lastBadgeStatus_ || iconPx != lastIconSize_);
    if (iconChanged) rebuildIconIfNeeded(badge);
    if (!iconChanged && tip == lastTooltip_) return;

    NOTIFYICONDATAW nid{};
    nid.cbSize = sizeof(nid);
    nid.hWnd = ownerHwnd_;
    nid.uID = kTrayIconId;
    nid.uFlags = NIF_ICON | NIF_TIP | NIF_SHOWTIP;
    nid.hIcon = currentIcon_;
    lastTooltip_ = std::move(tip);
    wcsncpy_s(nid.szTip, lastTooltip_.c_str(), _TRUNCATE);
    Shell_NotifyIconW(NIM_MODIFY, &nid);
}

void TrayIcon::handleTrayMessage(UINT eventMsg) {
    static const UINT s_taskbarCreated = RegisterWindowMessageW(L"TaskbarCreated");
    if (s_taskbarCreated != 0 && eventMsg == s_taskbarCreated) {
        installed_ = false;
        install(ownerHwnd_);
        return;
    }

    switch (eventMsg) {
        case NIN_SELECT:
        case NIN_KEYSELECT: {
            auto s = state_.settings();
            if (s.clickThrough) {
                // Clicking tray safely unlocks click-through mode so user never gets stuck
                s.clickThrough = false;
                s.showFloatingHud = true;
                state_.updateSettings(s, true);
                return;
            }
            if (actions_.isHudVisible && !actions_.isHudVisible()) {
                if (actions_.onToggleHudVisible) actions_.onToggleHudVisible();
            } else if (actions_.onToggleHudExpanded) {
                actions_.onToggleHudExpanded();
            }
            break;
        }
        case WM_LBUTTONDBLCLK:
            if (actions_.onOpenSettings) actions_.onOpenSettings();
            break;

        case WM_CONTEXTMENU:
            showContextMenu();
            break;

        default:
            break;
    }
}

void TrayIcon::showContextMenu() {
    if (!ownerHwnd_) return;

    HMENU menu = CreatePopupMenu();
    if (!menu) return;

    auto s = state_.settings();
    bool vis = actions_.isHudVisible ? actions_.isHudVisible() : s.showFloatingHud;
    bool exp = actions_.isHudExpanded ? actions_.isHudExpanded() : false;

    AppendMenuW(menu, MF_STRING, kCmdToggleVisible, vis ? L"隐藏悬浮窗" : L"显示悬浮窗");
    AppendMenuW(menu, MF_STRING, kCmdToggleExpand, exp ? L"折叠为悬浮胶囊" : L"展开详情玻璃面板");
    AppendMenuW(menu, MF_STRING, kCmdRefresh, L"立即刷新用量");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);

    AppendMenuW(menu, MF_STRING | (s.alwaysOnTop ? MF_CHECKED : MF_UNCHECKED), kCmdToggleTopmost, L"窗口始终置顶");
    AppendMenuW(menu, MF_STRING | (s.clickThrough ? MF_CHECKED : MF_UNCHECKED), kCmdToggleClickTh, L"鼠标穿透锁定");
    AppendMenuW(menu, MF_STRING | (s.snapToEdges ? MF_CHECKED : MF_UNCHECKED), kCmdToggleSnap, L"贴边自动吸附");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);

    AppendMenuW(menu, MF_STRING, kCmdOpenSettings, L"偏好设置...");
    AppendMenuW(menu, MF_STRING, kCmdOpenLog, L"打开诊断日志");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);

    AppendMenuW(menu, MF_STRING, kCmdQuit, L"退出 GGUsage");

    POINT pt{};
    GetCursorPos(&pt);
    SetForegroundWindow(ownerHwnd_);
    UINT cmd = TrackPopupMenuEx(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON | TPM_NONOTIFY,
                                pt.x, pt.y, ownerHwnd_, nullptr);
    PostMessageW(ownerHwnd_, WM_NULL, 0, 0);
    DestroyMenu(menu);

    switch (cmd) {
        case kCmdToggleVisible:
            if (actions_.onToggleHudVisible) actions_.onToggleHudVisible();
            break;
        case kCmdToggleExpand:
            if (actions_.onToggleHudExpanded) actions_.onToggleHudExpanded();
            break;
        case kCmdRefresh:
            if (actions_.onRefresh) actions_.onRefresh();
            break;
        case kCmdToggleTopmost:
            s.alwaysOnTop = !s.alwaysOnTop;
            state_.updateSettings(s, true);
            break;
        case kCmdToggleClickTh:
            s.clickThrough = !s.clickThrough;
            state_.updateSettings(s, true);
            break;
        case kCmdToggleSnap:
            s.snapToEdges = !s.snapToEdges;
            state_.updateSettings(s, true);
            break;
        case kCmdOpenSettings:
            if (actions_.onOpenSettings) actions_.onOpenSettings();
            break;
        case kCmdOpenLog:
            if (actions_.onOpenLog) actions_.onOpenLog();
            break;
        case kCmdQuit:
            if (actions_.onQuit) actions_.onQuit();
            break;
        default:
            break;
    }
}

} // namespace gg
