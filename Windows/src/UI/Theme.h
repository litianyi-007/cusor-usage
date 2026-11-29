#pragma once

#include <d2d1_1.h>

#include <algorithm>

namespace gg {

namespace theme {

inline D2D1_COLOR_F rgba(float r, float g, float b, float a = 1.0f) {
    return D2D1::ColorF(r, g, b, std::clamp(a, 0.0f, 1.0f));
}

inline D2D1_COLOR_F rgb8(uint8_t r, uint8_t g, uint8_t b, float a = 1.0f) {
    return D2D1::ColorF(r / 255.0f, g / 255.0f, b / 255.0f, std::clamp(a, 0.0f, 1.0f));
}

// Brand & semantic colors (faithfully aligned with macOS Liquid Glass palette)
inline const D2D1_COLOR_F kCursorBlue      = rgba(0.42f, 0.54f, 0.98f, 1.0f);
inline const D2D1_COLOR_F kCursorPurple    = rgba(0.78f, 0.42f, 0.94f, 1.0f);
inline const D2D1_COLOR_F kGrokCoral       = rgba(0.96f, 0.35f, 0.56f, 1.0f);
inline const D2D1_COLOR_F kGrokAmber       = rgba(0.99f, 0.62f, 0.24f, 1.0f);

inline const D2D1_COLOR_F kGeminiCyan      = rgba(0.09f, 0.78f, 0.88f, 1.0f);
inline const D2D1_COLOR_F kGeminiEmerald   = rgba(0.16f, 0.82f, 0.68f, 1.0f);
inline const D2D1_COLOR_F kPartnerBlue     = rgba(0.30f, 0.62f, 0.98f, 1.0f);

inline const D2D1_COLOR_F kGptMint         = rgba(0.10f, 0.84f, 0.58f, 1.0f);
inline const D2D1_COLOR_F kGptGold         = rgba(0.98f, 0.74f, 0.24f, 1.0f);

inline const D2D1_COLOR_F kWarnAmber       = rgba(0.98f, 0.66f, 0.22f, 1.0f);
inline const D2D1_COLOR_F kDangerRed       = rgba(0.96f, 0.32f, 0.38f, 1.0f);
inline const D2D1_COLOR_F kLiveGreen       = rgba(0.20f, 0.88f, 0.58f, 1.0f);

// Typography colors
inline const D2D1_COLOR_F kTextPrimary     = rgba(0.96f, 0.97f, 1.00f, 0.96f);
inline const D2D1_COLOR_F kTextSecondary   = rgba(0.72f, 0.76f, 0.86f, 0.78f);
inline const D2D1_COLOR_F kTextMuted       = rgba(0.58f, 0.63f, 0.74f, 0.62f);

// Token mix stacked bar palette
inline const D2D1_COLOR_F kTokInput        = rgba(0.36f, 0.64f, 1.00f, 0.95f);
inline const D2D1_COLOR_F kTokOutput       = rgba(0.16f, 0.85f, 0.68f, 0.95f);
inline const D2D1_COLOR_F kTokThinking     = rgba(0.78f, 0.45f, 0.98f, 0.95f);
inline const D2D1_COLOR_F kTokCacheRead    = rgba(0.98f, 0.68f, 0.28f, 0.82f);

inline D2D1_COLOR_F meterTint(double percent, D2D1_COLOR_F baseAccent) {
    if (percent >= 85.0) return kDangerRed;
    if (percent >= 60.0) return kWarnAmber;
    return baseAccent;
}

inline D2D1_COLOR_F lerpColor(D2D1_COLOR_F a, D2D1_COLOR_F b, float t) {
    t = std::clamp(t, 0.0f, 1.0f);
    return {
        a.r + (b.r - a.r) * t,
        a.g + (b.g - a.g) * t,
        a.b + (b.b - a.b) * t,
        a.a + (b.a - a.a) * t,
    };
}

} // namespace theme

} // namespace gg
