#pragma once

#include "Core/UsageModels.h"

#include <windows.h>

namespace gg {

class DwmGlass {
public:
    /// Enable Windows 11 native dark mode for popup context menus & controls
    static void enableAppDarkMode();

    /// Returns Windows build number (e.g., 22621, 26100, 26300)
    static DWORD windowsBuildNumber();

    /// Apply selected glass backdrop material to a borderless floating window
    static void applyFloatingBackdrop(HWND hwnd, GlassMaterial material, float opacity);

    /// Apply native Windows 11 Acrylic/Mica dark glass backdrop to Settings window
    static void applySettingsBackdrop(HWND hwnd, GlassMaterial material);
};

} // namespace gg
