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

enum class AgentId : int {
    Grok = 0,
    Gemini = 1,
    Gpt = 2
};

/// Permutation of Grok / Gemini / GPT. Default is Grok, then Gemini, then GPT.
struct AgentOrder {
    AgentId ids[3] = {AgentId::Grok, AgentId::Gemini, AgentId::Gpt};

    bool isValid() const {
        bool seen[3] = {};
        for (AgentId id : ids) {
            int i = static_cast<int>(id);
            if (i < 0 || i > 2 || seen[i]) return false;
            seen[i] = true;
        }
        return seen[0] && seen[1] && seen[2];
    }

    int indexOf(AgentId id) const {
        for (int i = 0; i < 3; ++i) {
            if (ids[i] == id) return i;
        }
        return 0;
    }

    bool moveIndex(int index, int delta) {
        int dest = index + delta;
        if (index < 0 || index > 2 || dest < 0 || dest > 2) return false;
        AgentId tmp = ids[index];
        ids[index] = ids[dest];
        ids[dest] = tmp;
        return true;
    }
};

inline const char* agentIdKey(AgentId id) {
    switch (id) {
        case AgentId::Grok: return "grok";
        case AgentId::Gemini: return "gemini";
        case AgentId::Gpt: return "gpt";
    }
    return "grok";
}

inline const char* agentDisplayName(AgentId id) {
    switch (id) {
        case AgentId::Grok: return "Grok";
        case AgentId::Gemini: return "Gemini";
        case AgentId::Gpt: return "GPT";
    }
    return "Grok";
}

inline std::optional<AgentId> parseAgentId(const std::string& raw) {
    if (raw == "grok") return AgentId::Grok;
    if (raw == "gemini") return AgentId::Gemini;
    if (raw == "gpt") return AgentId::Gpt;
    return std::nullopt;
}

inline AgentOrder parseAgentOrder(const std::string& raw) {
    AgentOrder order;
    AgentId parsed[3]{};
    int count = 0;
    std::string token;
    auto flush = [&]() {
        if (token.empty() || count >= 3) {
            token.clear();
            return;
        }
        if (auto id = parseAgentId(token)) {
            parsed[count++] = *id;
        } else {
            count = 99;
        }
        token.clear();
    };
    for (char c : raw) {
        if (c == ',' || c == ' ' || c == ';' || c == '|') {
            flush();
        } else if (c >= 'A' && c <= 'Z') {
            token.push_back(static_cast<char>(c - 'A' + 'a'));
        } else {
            token.push_back(c);
        }
    }
    flush();
    if (count == 3) {
        order.ids[0] = parsed[0];
        order.ids[1] = parsed[1];
        order.ids[2] = parsed[2];
        if (order.isValid()) return order;
    }
    return AgentOrder{};
}

inline AgentOrder normalizedAgentOrder(const AgentOrder& order) {
    return order.isValid() ? order : AgentOrder{};
}

inline std::string serializeAgentOrder(const AgentOrder& order) {
    const AgentOrder use = normalizedAgentOrder(order);
    return std::string(agentIdKey(use.ids[0])) + "," + agentIdKey(use.ids[1]) + "," + agentIdKey(use.ids[2]);
}

inline std::string agentOrderJoined(const AgentOrder& order, const char* sep = " · ") {
    const AgentOrder use = normalizedAgentOrder(order);
    return std::string(agentDisplayName(use.ids[0])) + sep + agentDisplayName(use.ids[1]) + sep + agentDisplayName(use.ids[2]);
}

inline PanelTab panelTabForAgent(AgentId id) {
    switch (id) {
        case AgentId::Grok: return PanelTab::Cursor;
        case AgentId::Gemini: return PanelTab::Antigravity;
        case AgentId::Gpt: return PanelTab::Gpt;
    }
    return PanelTab::Cursor;
}

inline std::optional<AgentId> agentForPanelTab(PanelTab tab) {
    switch (tab) {
        case PanelTab::Cursor: return AgentId::Grok;
        case PanelTab::Antigravity: return AgentId::Gemini;
        case PanelTab::Gpt: return AgentId::Gpt;
        case PanelTab::Overview: return std::nullopt;
    }
    return std::nullopt;
}

// Visual order: 总览 first, then the three agents in the saved order. Enum values stay stable.
inline int panelTabVisualSlot(PanelTab tab, const AgentOrder& order = AgentOrder{}) {
    if (tab == PanelTab::Overview) return 0;
    const AgentOrder use = normalizedAgentOrder(order);
    if (auto id = agentForPanelTab(tab)) return 1 + use.indexOf(*id);
    return 0;
}

enum class HudDisplayMode : int {
    Both = 0,          // All active providers (Cursor + Antigravity + GPT)
    CursorOnly = 1,
    AntigravityOnly = 2,
    GptOnly = 3,
    TokensOnly = 4
};

inline HudDisplayMode displayModeForAgent(AgentId id) {
    switch (id) {
        case AgentId::Grok: return HudDisplayMode::CursorOnly;
        case AgentId::Gemini: return HudDisplayMode::AntigravityOnly;
        case AgentId::Gpt: return HudDisplayMode::GptOnly;
    }
    return HudDisplayMode::CursorOnly;
}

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

    AgentOrder agentOrder{};

    // Saved floating window anchor position (screen physical pixels; optional)
    bool hasSavedPosition = false;
    int savedX = 0;
    int savedY = 0;
};

} // namespace gg
