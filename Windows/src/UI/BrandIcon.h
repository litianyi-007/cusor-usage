#pragma once

#include <d2d1_1.h>
#include <windows.h>

#include <string>

namespace gg {

/// Pure Direct2D vector brand icon & badge renderer (faithfully matching macOS BrandIcon.swift).
/// Also creates crisp DPI-aware HICONs for the system tray & generates multi-resolution .ico files.
class BrandIcon {
public:
    static void drawGGIcon(
        ID2D1RenderTarget* rt,
        ID2D1Factory* factory,
        D2D1_RECT_F rect,
        float sparkleAngleDeg = 0.0f,
        float glowPulse = 0.0f);

    static void drawCursorBadge(
        ID2D1RenderTarget* rt,
        ID2D1Factory* factory,
        D2D1_RECT_F rect);

    static void drawAntigravityBadge(
        ID2D1RenderTarget* rt,
        ID2D1Factory* factory,
        D2D1_RECT_F rect,
        float sparkleAngleDeg = 0.0f);

    static void drawGptBadge(
        ID2D1RenderTarget* rt,
        ID2D1Factory* factory,
        D2D1_RECT_F rect,
        float spinAngleDeg = 0.0f);

    static void drawAppIcon(
        ID2D1RenderTarget* rt,
        ID2D1Factory* factory,
        D2D1_RECT_F rect);

    /// Render a crisp 32-bit ARGB HICON for the Windows system tray (caller owns DestroyIcon).
    /// badgeStatus: 0 = normal, 1 = warning (>=60%), 2 = critical (>=85%), 3 = refreshing
    static HICON createTrayIcon(int sizePx, int badgeStatus = 0);

    /// Write multi-resolution .ico (16/32/48/64/128/256) to disk
    static bool writeMultiResIco(const std::wstring& outPath);
};

} // namespace gg
