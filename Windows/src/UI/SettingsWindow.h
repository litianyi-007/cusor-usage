#pragma once

#include "State/AppState.h"

#include <d2d1_1.h>
#include <dwrite_1.h>
#include <windows.h>
#include <wrl/client.h>

#include <string>
#include <vector>

namespace gg {

struct SettingsHitZone {
    enum class Kind {
        None,
        Close,
        DisplayMode,
        AgentOrderUp,
        AgentOrderDown,
        GlassMaterial,
        AnimQuality,
        RefreshInterval,
        OpacitySlider,
        ToggleShowHud,
        ToggleTopmost,
        ToggleClickThrough,
        ToggleSnap,
        ToggleStartExpanded,
        ToggleStartup,
        SaveCursorToken,
        ClearCursorToken,
        BrowseAgyPath,
        SaveAgyPath,
        ResetAgyPath,
        ToggleIncludeCli,
        BrowseCodexPath,
        SaveCodexPath,
        ResetCodexPath
    };
    Kind kind = Kind::None;
    int value = 0;
    D2D1_RECT_F rect{};
    int id = 0;
};

/// Native Windows 11 Acrylic Dark Glass Settings Window.
/// Combines custom Direct2D Liquid Glass cards, segmented pills, animated toggles & live opacity slider
/// with real native dark-themed Win32 EDIT controls (full IME, clipboard & password masking) + file picker.
class SettingsWindow {
public:
    static constexpr float kDipWidth = 472.0f;
    static constexpr float kDipHeight = 932.0f;

    explicit SettingsWindow(AppState& state);
    ~SettingsWindow();

    void showOrFocus(HINSTANCE hInst);
    void closeWindow();
    bool isOpen() const { return hwnd_ != nullptr && IsWindow(hwnd_); }
    void refreshFromState();

    /// Shared renderer used by both live Settings window and --screenshot tool
    static void renderScene(
        ID2D1RenderTarget* rt,
        ID2D1Factory* d2dFactory,
        IDWriteFactory* dw,
        const UiSnapshot& snap,
        const std::string& cursorMsg,
        const std::string& agyMsg,
        const std::string& codexMsg,
        int hoveredId,
        bool screenshotPlaceholders,
        std::vector<SettingsHitZone>* outZones = nullptr,
        D2D1_RECT_F* outCursorEditRect = nullptr,
        D2D1_RECT_F* outAgyEditRect = nullptr,
        D2D1_RECT_F* outCodexEditRect = nullptr,
        D2D1_RECT_F* outSliderTrackRect = nullptr);

private:
    static constexpr int kIdCursorEdit = 2001;
    static constexpr int kIdAgyEdit = 2002;
    static constexpr int kIdCodexEdit = 2003;

    AppState& state_;
    HWND hwnd_ = nullptr;
    HWND editCursor_ = nullptr;
    HWND editAgy_ = nullptr;
    HWND editCodex_ = nullptr;
    HFONT editFont_ = nullptr;
    HBRUSH editBgBrush_ = nullptr;

    float dpiScale_ = 1.0f;
    bool draggingSlider_ = false;
    bool draggingTitle_ = false;
    POINT dragStartScreen_{};
    POINT dragStartWin_{};
    int hoveredId_ = -1;
    bool trackingMouse_ = false;

    std::string cursorMessage_;
    std::string agyMessage_;
    std::string codexMessage_;

    std::vector<SettingsHitZone> zones_;
    D2D1_RECT_F sliderTrackRect_{};

    Microsoft::WRL::ComPtr<ID2D1Factory> d2dFactory_;
    Microsoft::WRL::ComPtr<ID2D1HwndRenderTarget> renderTarget_;
    Microsoft::WRL::ComPtr<IDWriteFactory> dwriteFactory_;

    static LRESULT CALLBACK staticWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    LRESULT wndProc(UINT msg, WPARAM wParam, LPARAM lParam);

    bool ensureRenderTarget();
    void render();
    void layoutNativeEdits();
    void updateEditFonts();
    void updateOpacityFromDipX(float dipX);
    void handleZoneClick(const SettingsHitZone& z);
    void browseForAgyExe();
    void browseForCodexAuth();
};

} // namespace gg
