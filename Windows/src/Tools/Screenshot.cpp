#include "Tools/Screenshot.h"
#include "Core/Formatting.h"
#include "State/AppState.h"
#include "UI/FloatingHudWindow.h"
#include "UI/SettingsWindow.h"
#include "UI/Theme.h"

#include <d2d1_1.h>
#include <dwrite_1.h>
#include <wincodec.h>
#include <windows.h>
#include <wrl/client.h>

#include <cmath>
#include <functional>
#include <iostream>

namespace gg {

using Microsoft::WRL::ComPtr;

namespace {

bool saveWicBitmapPng(IWICImagingFactory* wic, IWICBitmap* bmp, const std::wstring& filePath) {
    ComPtr<IWICStream> stream;
    if (FAILED(wic->CreateStream(&stream))) return false;
    if (FAILED(stream->InitializeFromFilename(filePath.c_str(), GENERIC_WRITE))) return false;

    ComPtr<IWICBitmapEncoder> enc;
    if (FAILED(wic->CreateEncoder(GUID_ContainerFormatPng, nullptr, &enc))) return false;
    if (FAILED(enc->Initialize(stream.Get(), WICBitmapEncoderNoCache))) return false;

    ComPtr<IWICBitmapFrameEncode> frame;
    if (FAILED(enc->CreateNewFrame(&frame, nullptr))) return false;
    if (FAILED(frame->Initialize(nullptr))) return false;

    UINT w = 0, h = 0;
    bmp->GetSize(&w, &h);
    if (FAILED(frame->SetSize(w, h))) return false;
    WICPixelFormatGUID pf = GUID_WICPixelFormat32bppBGRA;
    frame->SetPixelFormat(&pf);
    if (FAILED(frame->WriteSource(bmp, nullptr))) return false;
    if (FAILED(frame->Commit())) return false;
    return SUCCEEDED(enc->Commit());
}

void drawShowcaseWallpaper(ID2D1RenderTarget* rt, float w, float h) {
    const D2D1_GRADIENT_STOP bgStops[3] = {
        {0.0f, theme::rgba(0.055f, 0.072f, 0.145f, 1.0f)},
        {0.55f, theme::rgba(0.032f, 0.042f, 0.088f, 1.0f)},
        {1.0f, theme::rgba(0.020f, 0.026f, 0.055f, 1.0f)},
    };
    ComPtr<ID2D1GradientStopCollection> sc;
    if (SUCCEEDED(rt->CreateGradientStopCollection(bgStops, 3, &sc))) {
        ComPtr<ID2D1LinearGradientBrush> lb;
        if (SUCCEEDED(rt->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties({0, 0}, {w, h}), sc.Get(), &lb))) {
            rt->FillRectangle(D2D1::RectF(0, 0, w, h), lb.Get());
        }
    }

    // Subtle colored desktop orbs behind the glass to demonstrate Liquid Glass translucency!
    auto drawOrb = [&](float cx, float cy, float rx, float ry, D2D1_COLOR_F col) {
        D2D1_GRADIENT_STOP gs[2] = {
            {0.0f, col},
            {1.0f, theme::rgba(col.r, col.g, col.b, 0.0f)},
        };
        ComPtr<ID2D1GradientStopCollection> gsc;
        if (SUCCEEDED(rt->CreateGradientStopCollection(gs, 2, &gsc))) {
            ComPtr<ID2D1RadialGradientBrush> rb;
            if (SUCCEEDED(rt->CreateRadialGradientBrush(D2D1::RadialGradientBrushProperties({cx, cy}, {0, 0}, rx, ry), gsc.Get(), &rb))) {
                rt->FillEllipse(D2D1::Ellipse({cx, cy}, rx, ry), rb.Get());
            }
        }
    };
    drawOrb(w * 0.28f, h * 0.22f, w * 0.36f, h * 0.34f, theme::rgba(0.36f, 0.30f, 0.88f, 0.22f));
    drawOrb(w * 0.74f, h * 0.72f, w * 0.38f, h * 0.36f, theme::rgba(0.08f, 0.72f, 0.68f, 0.19f));
    drawOrb(w * 0.68f, h * 0.24f, w * 0.24f, h * 0.24f, theme::rgba(0.92f, 0.32f, 0.56f, 0.13f));
}

bool renderCanvas(
    IWICImagingFactory* wic,
    ID2D1Factory* d2d,
    float canvasDipW,
    float canvasDipH,
    const std::wstring& outFile,
    const std::function<void(ID2D1RenderTarget*)>& drawFn) {
    constexpr float kScale = 2.0f;
    UINT pxW = static_cast<UINT>(std::ceil(canvasDipW * kScale));
    UINT pxH = static_cast<UINT>(std::ceil(canvasDipH * kScale));

    ComPtr<IWICBitmap> bmp;
    if (FAILED(wic->CreateBitmap(pxW, pxH, GUID_WICPixelFormat32bppPBGRA, WICBitmapCacheOnDemand, &bmp))) return false;

    D2D1_RENDER_TARGET_PROPERTIES props = D2D1::RenderTargetProperties(
        D2D1_RENDER_TARGET_TYPE_DEFAULT,
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED),
        96.0f * kScale, 96.0f * kScale);
    ComPtr<ID2D1RenderTarget> rt;
    if (FAILED(d2d->CreateWicBitmapRenderTarget(bmp.Get(), props, &rt))) return false;
    rt->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);

    rt->BeginDraw();
    drawShowcaseWallpaper(rt.Get(), canvasDipW, canvasDipH);
    drawFn(rt.Get());
    if (FAILED(rt->EndDraw())) return false;

    bool ok = saveWicBitmapPng(wic, bmp.Get(), outFile);
    if (ok) {
        std::cout << "[screenshot] wrote " << Formatting::toUtf8(outFile) << "\n";
    } else {
        std::cout << "[screenshot] failed " << Formatting::toUtf8(outFile) << "\n";
    }
    return ok;
}

HudRenderOptions makeStaticOptions(const UiSnapshot& snap, bool expanded) {
    HudRenderOptions opt;
    opt.expanded = expanded;
    opt.screenshotMode = true;
    opt.timeSec = 1.2f;
    opt.sparkleAngleDeg = 18.0f;
    opt.sheenPhase = 0.42f;
    opt.hoverIntensity = 0.65f;
    opt.tabIndicatorPos = static_cast<float>(panelTabVisualSlot(snap.activeTab, snap.settings.agentOrder));
    if (snap.cursor) {
        opt.animCursorAuto = snap.cursor->autoPercent().value_or(0.0);
        opt.animCursorApi = snap.cursor->apiPercent().value_or(0.0);
    }
    if (snap.agQuota) {
        opt.animAg5h = snap.agQuota->geminiFiveHourUsed().value_or(0.0);
        opt.animAgWeekly = snap.agQuota->geminiWeeklyUsed().value_or(0.0);
    }
    if (snap.codex) {
        if (snap.codex->primaryWindow) opt.animGptUsed = snap.codex->primaryWindow->usedPercent;
        if (snap.codex->secondaryWindow) opt.animGptSecondaryUsed = snap.codex->secondaryWindow->usedPercent;
    }
    if (snap.codexHistory) {
        opt.animGptTodayTokens = static_cast<double>(snap.codexHistory->todayTokens);
    }
    if (snap.cursor && snap.cursor->todayTokens) {
        opt.animGrokTodayTokens = static_cast<double>(*snap.cursor->todayTokens);
    }
    if (snap.agHistory) {
        bool inc = snap.settings.includeCliTokens;
        opt.animTodayTokens = static_cast<double>(snap.agHistory->today(inc).totalTokens());
        opt.animWeekTokens = static_cast<double>(snap.agHistory->last7Days(inc).totalTokens());
        opt.animAllTokens = static_cast<double>(snap.agHistory->allTime(inc).totalTokens());
    }
    return opt;
}

} // namespace

int Screenshot::run(const std::wstring& outDir) {
    CreateDirectoryW(outDir.c_str(), nullptr);

    ComPtr<IWICImagingFactory> wic;
    ComPtr<ID2D1Factory> d2d;
    ComPtr<IDWriteFactory> dw;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic))) ||
        FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, IID_PPV_ARGS(&d2d))) ||
        FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                                   reinterpret_cast<IUnknown**>(dw.GetAddressOf())))) {
        std::cout << "[screenshot] Direct2D/WIC init failed\n";
        return 1;
    }

    AppState state;
    state.loadAllBlocking();
    auto snap = state.snapshot();
    snap.settings.glassMaterial = GlassMaterial::PureFrostGlass;
    snap.settings.glassOpacity = 0.84f;

    bool ok = true;

    // 1) Compact Floating Pill HUD
    {
        auto sz = FloatingHudWindow::measureDesiredDipSize(snap, false);
        float cw = sz.width + 88.0f;
        float ch = sz.height + 88.0f;
        auto opt = makeStaticOptions(snap, false);
        opt.pulseIntensity = 0.35f;
        opt.activeDeltaTokens = 18420;
        opt.deltaToastAlpha = 0.92f;
        opt.mouseDip = D2D1::Point2F(sz.width * 0.65f, sz.height * 0.45f);
        ok = renderCanvas(wic.Get(), d2d.Get(), cw, ch, outDir + L"\\win-hud-pill.png", [&](ID2D1RenderTarget* rt) {
            rt->SetTransform(D2D1::Matrix3x2F::Translation((cw - sz.width) * 0.5f, (ch - sz.height) * 0.5f));
            FloatingHudWindow::renderScene(rt, d2d.Get(), dw.Get(), snap, sz, opt);
            rt->SetTransform(D2D1::Matrix3x2F::Identity());
        }) && ok;
    }

    // 2) Expanded Glass Panel - Overview
    {
        snap.activeTab = PanelTab::Overview;
        auto sz = FloatingHudWindow::measureDesiredDipSize(snap, true);
        float cw = sz.width + 110.0f;
        float ch = sz.height + 90.0f;
        auto opt = makeStaticOptions(snap, true);
        opt.mouseDip = D2D1::Point2F(sz.width * 0.30f, sz.height * 0.22f);
        ok = renderCanvas(wic.Get(), d2d.Get(), cw, ch, outDir + L"\\win-hud-overview.png", [&](ID2D1RenderTarget* rt) {
            rt->SetTransform(D2D1::Matrix3x2F::Translation((cw - sz.width) * 0.5f, (ch - sz.height) * 0.5f));
            FloatingHudWindow::renderScene(rt, d2d.Get(), dw.Get(), snap, sz, opt);
            rt->SetTransform(D2D1::Matrix3x2F::Identity());
        }) && ok;
    }

    // 3) Expanded Glass Panel - Antigravity Detail
    {
        snap.activeTab = PanelTab::Antigravity;
        auto sz = FloatingHudWindow::measureDesiredDipSize(snap, true);
        float cw = sz.width + 110.0f;
        float ch = sz.height + 90.0f;
        auto opt = makeStaticOptions(snap, true);
        opt.mouseDip = D2D1::Point2F(sz.width * 0.68f, sz.height * 0.40f);
        ok = renderCanvas(wic.Get(), d2d.Get(), cw, ch, outDir + L"\\win-hud-antigravity.png", [&](ID2D1RenderTarget* rt) {
            rt->SetTransform(D2D1::Matrix3x2F::Translation((cw - sz.width) * 0.5f, (ch - sz.height) * 0.5f));
            FloatingHudWindow::renderScene(rt, d2d.Get(), dw.Get(), snap, sz, opt);
            rt->SetTransform(D2D1::Matrix3x2F::Identity());
        }) && ok;
    }

    // 3b) Expanded Glass Panel - GPT / Codex Subscription Balance Detail
    {
        snap.activeTab = PanelTab::Gpt;
        auto sz = FloatingHudWindow::measureDesiredDipSize(snap, true);
        float cw = sz.width + 110.0f;
        float ch = sz.height + 90.0f;
        auto opt = makeStaticOptions(snap, true);
        opt.mouseDip = D2D1::Point2F(sz.width * 0.72f, sz.height * 0.25f);
        ok = renderCanvas(wic.Get(), d2d.Get(), cw, ch, outDir + L"\\win-hud-gpt.png", [&](ID2D1RenderTarget* rt) {
            rt->SetTransform(D2D1::Matrix3x2F::Translation((cw - sz.width) * 0.5f, (ch - sz.height) * 0.5f));
            FloatingHudWindow::renderScene(rt, d2d.Get(), dw.Get(), snap, sz, opt);
            rt->SetTransform(D2D1::Matrix3x2F::Identity());
        }) && ok;
    }

    // 4) Settings Window
    {
        snap.settings.glassMaterial = GlassMaterial::LiquidAcrylic;
        float sw = SettingsWindow::kDipWidth;
        float sh = SettingsWindow::kDipHeight;
        float cw = sw + 110.0f;
        float ch = sh + 90.0f;
        ok = renderCanvas(wic.Get(), d2d.Get(), cw, ch, outDir + L"\\win-settings.png", [&](ID2D1RenderTarget* rt) {
            float ox = (cw - sw) * 0.5f;
            float oy = (ch - sh) * 0.5f;
            // Drop shadow under settings glass window
            for (int i = 4; i >= 1; --i) {
                float e = i * 3.5f;
                ComPtr<ID2D1SolidColorBrush> sb;
                if (SUCCEEDED(rt->CreateSolidColorBrush(theme::rgba(0, 0, 0, 0.14f / i), &sb))) {
                    rt->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(ox - e, oy - e * 0.4f + i * 2.0f, ox + sw + e, oy + sh + e + i * 2.0f), 14.0f + e * 0.5f, 14.0f + e * 0.5f), sb.Get());
                }
            }
            ComPtr<ID2D1RoundedRectangleGeometry> clip;
            ComPtr<ID2D1Layer> layer;
            D2D1_ROUNDED_RECT rr = D2D1::RoundedRect(D2D1::RectF(ox, oy, ox + sw, oy + sh), 12.0f, 12.0f);
            bool pushed = false;
            if (SUCCEEDED(d2d->CreateRoundedRectangleGeometry(rr, &clip)) && SUCCEEDED(rt->CreateLayer(&layer))) {
                rt->PushLayer(D2D1::LayerParameters(D2D1::RectF(ox, oy, ox + sw, oy + sh), clip.Get()), layer.Get());
                pushed = true;
            }
            rt->SetTransform(D2D1::Matrix3x2F::Translation(ox, oy));
            SettingsWindow::renderScene(rt, d2d.Get(), dw.Get(), snap, "", "", "", -1, true);
            rt->SetTransform(D2D1::Matrix3x2F::Identity());
            if (pushed) rt->PopLayer();
            ComPtr<ID2D1SolidColorBrush> rim;
            if (SUCCEEDED(rt->CreateSolidColorBrush(theme::rgba(1, 1, 1, 0.22f), &rim))) {
                rt->DrawRoundedRectangle(rr, rim.Get(), 1.0f);
            }
        }) && ok;
    }

    std::cout.flush();
    return ok ? 0 : 1;
}

} // namespace gg
