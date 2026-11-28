#include "UI/DwmGlass.h"

#include <dwmapi.h>

#include <algorithm>

namespace gg {

namespace {

// Undocumented Win10/11 accent policy fallback for builds < 22621
enum AccentState {
    ACCENT_DISABLED = 0,
    ACCENT_ENABLE_GRADIENT = 1,
    ACCENT_ENABLE_TRANSPARENTGRADIENT = 2,
    ACCENT_ENABLE_BLURBEHIND = 3,
    ACCENT_ENABLE_ACRYLICBLURBEHIND = 4,
    ACCENT_ENABLE_HOSTBACKDROP = 5
};

struct AccentPolicy {
    int AccentState;
    int AccentFlags;
    DWORD GradientColor; // AABBGGRR
    int AnimationId;
};

struct WindowCompositionAttribData {
    int Attrib;
    PVOID pvData;
    SIZE_T cbData;
};

using FnSetWindowCompositionAttribute = BOOL(WINAPI*)(HWND, WindowCompositionAttribData*);
using FnSetPreferredAppMode = int(WINAPI*)(int);
using FnFlushMenuThemes = void(WINAPI*)();
using FnRtlGetVersion = LONG(WINAPI*)(PRTL_OSVERSIONINFOW);

void applyLegacyAccent(HWND hwnd, AccentState state, DWORD abgr) {
    HMODULE user32 = GetModuleHandleW(L"user32.dll");
    if (!user32) return;
    auto fn = reinterpret_cast<FnSetWindowCompositionAttribute>(
        GetProcAddress(user32, "SetWindowCompositionAttribute"));
    if (!fn) return;
    AccentPolicy policy{};
    policy.AccentState = state;
    policy.AccentFlags = (state == ACCENT_ENABLE_ACRYLICBLURBEHIND) ? 2 : 0;
    policy.GradientColor = abgr;
    WindowCompositionAttribData data{19, &policy, sizeof(policy)};
    fn(hwnd, &data);
}

} // namespace

DWORD DwmGlass::windowsBuildNumber() {
    static const DWORD build = []() -> DWORD {
        HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
        if (ntdll) {
            auto rtlGetVersion = reinterpret_cast<FnRtlGetVersion>(GetProcAddress(ntdll, "RtlGetVersion"));
            if (rtlGetVersion) {
                RTL_OSVERSIONINFOW rovi{};
                rovi.dwOSVersionInfoSize = sizeof(rovi);
                if (rtlGetVersion(&rovi) == 0) {
                    return rovi.dwBuildNumber;
                }
            }
        }
        return 19041;
    }();
    return build;
}

void DwmGlass::enableAppDarkMode() {
    HMODULE uxtheme = LoadLibraryW(L"uxtheme.dll");
    if (!uxtheme) return;
    // Ordinal 135: SetPreferredAppMode(AllowDark = 1, ForceDark = 2)
    auto setMode = reinterpret_cast<FnSetPreferredAppMode>(GetProcAddress(uxtheme, MAKEINTRESOURCEA(135)));
    auto flushMenus = reinterpret_cast<FnFlushMenuThemes>(GetProcAddress(uxtheme, MAKEINTRESOURCEA(136)));
    if (setMode) setMode(2); // ForceDark for crisp dark Win11 context menus
    if (flushMenus) flushMenus();
}

void DwmGlass::applyFloatingBackdrop(HWND hwnd, GlassMaterial material, float opacity) {
    if (!hwnd) return;
    DWORD build = windowsBuildNumber();

    BOOL dark = TRUE;
    DwmSetWindowAttribute(hwnd, DWMWA_USE_IMMERSIVE_DARK_MODE, &dark, sizeof(dark));

    MARGINS margins{-1, -1, -1, -1};
    DwmExtendFrameIntoClientArea(hwnd, &margins);

    if (material == GlassMaterial::PureFrostGlass) {
        // Pure DirectComposition per-pixel alpha glass (arbitrary pill/22px corner radius + custom shadow)
        if (build >= 22621) {
            int backdrop = DWMSBT_NONE;
            DwmSetWindowAttribute(hwnd, DWMWA_SYSTEMBACKDROP_TYPE, &backdrop, sizeof(backdrop));
        }
        if (build >= 22000) {
            DWM_WINDOW_CORNER_PREFERENCE corner = DWMWCP_DONOTROUND;
            DwmSetWindowAttribute(hwnd, DWMWA_WINDOW_CORNER_PREFERENCE, &corner, sizeof(corner));
            COLORREF borderNone = DWMWA_COLOR_NONE;
            DwmSetWindowAttribute(hwnd, DWMWA_BORDER_COLOR, &borderNone, sizeof(borderNone));
        }
        applyLegacyAccent(hwnd, ACCENT_DISABLED, 0);
        return;
    }

    // Windows 11 22H2+ native System Backdrop (zero drag lag, crisp anti-aliased DWM corners + real desktop blur!)
    if (build >= 22621) {
        applyLegacyAccent(hwnd, ACCENT_DISABLED, 0);
        DWM_WINDOW_CORNER_PREFERENCE corner = DWMWCP_ROUND;
        DwmSetWindowAttribute(hwnd, DWMWA_WINDOW_CORNER_PREFERENCE, &corner, sizeof(corner));

        // Subtle luminous dark-glass border tint matching Liquid Glass rim
        COLORREF borderColor = RGB(68, 78, 108);
        DwmSetWindowAttribute(hwnd, DWMWA_BORDER_COLOR, &borderColor, sizeof(borderColor));

        int backdrop = (material == GlassMaterial::MicaAlt)
                           ? DWMSBT_TABBEDWINDOW
                           : DWMSBT_TRANSIENTWINDOW;
        DwmSetWindowAttribute(hwnd, DWMWA_SYSTEMBACKDROP_TYPE, &backdrop, sizeof(backdrop));
    } else {
        // Windows 10 fallback: Acrylic blur behind
        uint8_t a = static_cast<uint8_t>(std::clamp(opacity * 0.45f, 0.10f, 0.65f) * 255.0f);
        DWORD abgr = (static_cast<DWORD>(a) << 24) | (0x1B << 16) | (0x12 << 8) | 0x0E;
        applyLegacyAccent(hwnd, ACCENT_ENABLE_ACRYLICBLURBEHIND, abgr);
    }
}

void DwmGlass::applySettingsBackdrop(HWND hwnd, GlassMaterial material) {
    if (!hwnd) return;
    DWORD build = windowsBuildNumber();

    BOOL dark = TRUE;
    DwmSetWindowAttribute(hwnd, DWMWA_USE_IMMERSIVE_DARK_MODE, &dark, sizeof(dark));

    MARGINS margins{-1, -1, -1, -1};
    DwmExtendFrameIntoClientArea(hwnd, &margins);

    if (build >= 22000) {
        DWM_WINDOW_CORNER_PREFERENCE corner = DWMWCP_ROUND;
        DwmSetWindowAttribute(hwnd, DWMWA_WINDOW_CORNER_PREFERENCE, &corner, sizeof(corner));
        COLORREF borderColor = RGB(74, 86, 120);
        DwmSetWindowAttribute(hwnd, DWMWA_BORDER_COLOR, &borderColor, sizeof(borderColor));
    }
    if (build >= 22621) {
        int backdrop = (material == GlassMaterial::MicaAlt)
                           ? DWMSBT_TABBEDWINDOW
                           : DWMSBT_TRANSIENTWINDOW;
        DwmSetWindowAttribute(hwnd, DWMWA_SYSTEMBACKDROP_TYPE, &backdrop, sizeof(backdrop));
    }
}

} // namespace gg
