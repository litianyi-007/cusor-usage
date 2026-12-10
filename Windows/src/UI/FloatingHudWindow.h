#pragma once

#include "State/AppState.h"
#include "UI/Animation.h"

#include <d2d1_1.h>
#include <d3d11.h>
#include <dcomp.h>
#include <dwrite_1.h>
#include <dxgi1_2.h>
#include <windows.h>
#include <wrl/client.h>

#include <chrono>
#include <functional>
#include <string>
#include <vector>

namespace gg {

struct HudRenderOptions {
    bool expanded = false;
    bool screenshotMode = false;
    float timeSec = 0.0f;
    float sparkleAngleDeg = 0.0f;
    float refreshSpinDeg = 0.0f;
    float pulseIntensity = 0.0f;
    float sheenPhase = -1.0f;
    float hoverIntensity = 0.0f;
    D2D1_POINT_2F mouseDip{-999.0f, -999.0f};
    int hoveredHitId = -1;
    float tabIndicatorPos = 0.0f;
    double animCursorAuto = 0.0;
    double animCursorApi = 0.0;
    double animAg5h = 0.0;
    double animAgWeekly = 0.0;
    double animGptUsed = 0.0;
    double animGptSecondaryUsed = 0.0;
    double animGptTodayTokens = 0.0;
    double animGrokTodayTokens = 0.0;
    double animTodayTokens = 0.0;
    double animWeekTokens = 0.0;
    double animAllTokens = 0.0;
    int64_t activeDeltaTokens = 0;
    float deltaToastAlpha = 0.0f;
    float scrollY = 0.0f;
};

struct HitZone {
    enum class Kind {
        None,
        ExpandToggle,
        TabOverview,
        TabCursor,
        TabAntigravity,
        TabGpt,
        Refresh,
        Settings,
        PinToggle,
        ClickThroughToggle,
        HideToTray,
        RetryCursor,
        RetryAntigravity,
        RetryCodex
    };
    Kind kind = Kind::None;
    D2D1_RECT_F rect{};
    int id = 0;
};

/// GPU-accelerated Direct3D11 + Direct2D 1.1 + DirectComposition Liquid Glass Floating Window.
/// Supports seamlessly switching between Compact Floating Pill HUD and Expanded Glass Detail Panel,
/// magnetic screen-edge snapping, click-through lock, mouse-tracking glass specular bloom,
/// spring physics, smooth rolling token counters, and zero-CPU idle sleep.
class FloatingHudWindow {
public:
    struct Callbacks {
        std::function<void()> onOpenSettings;
        std::function<void()> onQuit;
        std::function<void()> onTrayRefreshNeeded;
        std::function<void(UINT, LPARAM)> onTrayMessage;
    };

    FloatingHudWindow(AppState& state, Callbacks callbacks);
    ~FloatingHudWindow();

    bool create(HINSTANCE hInst);
    HWND hwnd() const { return hwnd_; }

    void show(bool activate = false);
    void hide();
    bool isVisible() const;

    void setExpanded(bool expanded);
    bool isExpanded() const { return expanded_; }
    void toggleExpanded() { setExpanded(!expanded_); }

    void applySettings(const AppSettings& s);
    void onStateUpdated(bool tokenPulse);

    /// Shared stateless Direct2D renderer (used by both live GPU swapchain and high-DPI --screenshot PNG tool)
    static D2D1_SIZE_F measureDesiredDipSize(const UiSnapshot& snap, bool expanded);
    static void renderScene(
        ID2D1RenderTarget* rt,
        ID2D1Factory* d2dFactory,
        IDWriteFactory* dwriteFactory,
        const UiSnapshot& snap,
        D2D1_SIZE_F dipSize,
        const HudRenderOptions& opt,
        std::vector<HitZone>* outHitZones = nullptr);

private:
    static constexpr UINT_PTR kTimerAnim = 1;
    static constexpr UINT_PTR kTimerRefresh = 2;
    static constexpr UINT_PTR kTimerLocalFast = 3;
    static constexpr UINT_PTR kTimerCollapse = 4;

    AppState& state_;
    Callbacks callbacks_;
    HWND hwnd_ = nullptr;
    float dpiScale_ = 1.0f;
    bool expanded_ = false;
    bool visible_ = false;

    // Current logical DIP size and physical swapchain size
    float dipWidth_ = 340.0f;
    float dipHeight_ = 48.0f;
    UINT swapW_ = 340;
    UINT swapH_ = 48;

    // Direct3D11 / Direct2D 1.1 / DirectComposition / DirectWrite
    Microsoft::WRL::ComPtr<ID3D11Device> d3dDevice_;
    Microsoft::WRL::ComPtr<IDXGIDevice> dxgiDevice_;
    Microsoft::WRL::ComPtr<ID2D1Factory1> d2dFactory_;
    Microsoft::WRL::ComPtr<ID2D1Device> d2dDevice_;
    Microsoft::WRL::ComPtr<ID2D1DeviceContext> d2dContext_;
    Microsoft::WRL::ComPtr<IDWriteFactory> dwriteFactory_;
    Microsoft::WRL::ComPtr<IDCompositionDevice> dcompDevice_;
    Microsoft::WRL::ComPtr<IDCompositionTarget> dcompTarget_;
    Microsoft::WRL::ComPtr<IDCompositionVisual> dcompVisual_;
    Microsoft::WRL::ComPtr<IDXGISwapChain1> swapChain_;
    Microsoft::WRL::ComPtr<ID2D1Bitmap1> targetBitmap_;

    // Cached snapshot + interactive hit zones
    UiSnapshot snap_;
    std::vector<HitZone> hitZones_;
    int hoveredHitId_ = -1;
    bool mouseInside_ = false;
    bool trackingMouse_ = false;
    D2D1_POINT_2F mouseDip_{-999.0f, -999.0f};

    // Dragging state
    bool dragging_ = false;
    bool dragMoved_ = false;
    POINT dragStartScreen_{};
    POINT dragStartWin_{};

    // Animations (spring physics + rolling numbers + pulse waves)
    bool animTimerRunning_ = false;
    std::chrono::steady_clock::time_point lastTick_;
    float clockSec_ = 0.0f;
    float sparkleAngle_ = 0.0f;
    float refreshSpin_ = 0.0f;

    SpringValue hoverSpring_{0.0f, 0.0f, 0.0f, 220.0f, 24.0f};
    SpringValue opacitySpring_{1.0f, 0.0f, 1.0f, 360.0f, 48.0f, 0.004f};
    bool opacityInitialized_ = false;
    uint8_t layeredAlpha_ = 255;
    SpringValue tabSpring_{0.0f, 0.0f, 0.0f, 340.0f, 28.0f};
    SpringValue widthSpring_{340.0f, 0.0f, 340.0f, 320.0f, 30.0f, 0.4f};
    SpringValue heightSpring_{48.0f, 0.0f, 48.0f, 320.0f, 30.0f, 0.4f};

    RollingValue rollCursorAuto_;
    RollingValue rollCursorApi_;
    RollingValue rollAg5h_;
    RollingValue rollAgWeekly_;
    RollingValue rollGptUsed_;
    RollingValue rollGptSecondaryUsed_;
    RollingValue rollGptTodayTokens_;
    RollingValue rollGrokTodayTokens_;
    RollingValue rollTodayTokens_;
    RollingValue rollWeekTokens_;
    RollingValue rollAllTokens_;
    float scrollY_ = 0.0f;
    float maxScrollY_ = 0.0f;

    PulseWave tokenPulseWave_;
    PulseWave sheenWave_;
    uint64_t lastSeenPulseSeq_ = 0;
    int64_t activeDeltaTokens_ = 0;

    // Anchor edge preference when expanding/collapsing so card stays cleanly inside monitor
    bool anchorRight_ = true;
    bool anchorBottom_ = false;

    static LRESULT CALLBACK staticWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    LRESULT wndProc(UINT msg, WPARAM wParam, LPARAM lParam);

    bool initGraphics();
    void discardGraphics();
    bool resizeSwapChain(UINT physW, UINT physH);
    void renderFrame();

    void syncTargetsFromSnapshot(bool instant);
    void updateWindowGeometry(float newDipW, float newDipH, bool preserveAnchor);
    void positionInitialWindow();
    void snapToNearestScreenEdge();
    void restartDataTimers();

    void ensureAnimLoopRunning();
    void stopAnimLoop();
    bool stepAnimations(float dt);
    bool capsuleShouldDim() const;
    void updateIdleOpacity();
    void applyLayerOpacity(float opacity);
    void handleHitAction(HitZone::Kind kind);
    HitZone findHit(float dipX, float dipY) const;
};

} // namespace gg
