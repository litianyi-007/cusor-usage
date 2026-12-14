#pragma once

#include <cstdint>
#include <optional>
#include <string>

namespace gg {

enum class LoadPhaseKind {
    Idle,
    Loading,
    Loaded,
    Failed
};

struct LoadPhase {
    LoadPhaseKind kind = LoadPhaseKind::Idle;
    std::string errorMessage;

    bool isLoading() const { return kind == LoadPhaseKind::Loading; }
    bool isLoaded() const { return kind == LoadPhaseKind::Loaded; }
    bool isFailed() const { return kind == LoadPhaseKind::Failed; }

    static LoadPhase Idle() { return {LoadPhaseKind::Idle, {}}; }
    static LoadPhase Loading() { return {LoadPhaseKind::Loading, {}}; }
    static LoadPhase Loaded() { return {LoadPhaseKind::Loaded, {}}; }
    static LoadPhase Failed(std::string msg) { return {LoadPhaseKind::Failed, std::move(msg)}; }
};

enum class PanelTab : int {
    Overview = 0,
    Cursor = 1,
    Antigravity = 2,
    Gpt = 3
};

// Visual order: 总览, Gemini, GPT, Grok. Enum values stay stable.
inline int panelTabVisualSlot(PanelTab tab) {
    switch (tab) {
        case PanelTab::Overview: return 0;
        case PanelTab::Antigravity: return 1;
        case PanelTab::Gpt: return 2;
        case PanelTab::Cursor: return 3;
    }
    return 0;
}

enum class HudDisplayMode : int {
    Both = 0,          // All active providers (Cursor + Antigravity + GPT)
    CursorOnly = 1,
    AntigravityOnly = 2,
    GptOnly = 3,
    TokensOnly = 4
};

inline bool countGrokToday(HudDisplayMode mode) {
    return mode == HudDisplayMode::Both || mode == HudDisplayMode::TokensOnly || mode == HudDisplayMode::CursorOnly;
}

inline bool countAntigravityToday(HudDisplayMode mode) {
    return mode == HudDisplayMode::Both || mode == HudDisplayMode::TokensOnly || mode == HudDisplayMode::AntigravityOnly;
}

inline bool countGptToday(HudDisplayMode mode) {
    return mode == HudDisplayMode::Both || mode == HudDisplayMode::TokensOnly || mode == HudDisplayMode::GptOnly;
}

enum class GlassMaterial : int {
    LiquidAcrylic = 0,   // Windows 11 DWM Transient Acrylic + specular glass overlay
    MicaAlt = 1,         // Windows 11 DWM Mica Alt (ultra low GPU)
    PureFrostGlass = 2   // DirectComposition per-pixel translucent frost with full pill corners
};

enum class AnimationQuality : int {
    FullDynamic = 0,     // Springs + fluid sheen + subtle ambient breathing + cursor specular
    Balanced = 1,        // Springs + hover/update effects, 0% idle GPU/CPU
    Eco = 2              // Snappy minimal transitions, ultra low power
};

struct AppSettings {
    HudDisplayMode displayMode = HudDisplayMode::Both;
    GlassMaterial glassMaterial = GlassMaterial::LiquidAcrylic;
    AnimationQuality animationQuality = AnimationQuality::Balanced;

    float glassOpacity = 0.84f;          // 0.38 .. 0.96
    int refreshIntervalSec = 60;         // 30 / 60 / 120 / 300
    bool alwaysOnTop = true;
    bool clickThrough = false;
    bool snapToEdges = true;
    bool showFloatingHud = true;
    bool startExpanded = false;
    bool includeCliTokens = true;
    bool launchAtStartup = false;

    std::string customAgyPath;
    std::string customCodexPath;

    // Saved floating window anchor position (screen physical pixels; optional)
    bool hasSavedPosition = false;
    int savedX = 0;
    int savedY = 0;
};

} // namespace gg
