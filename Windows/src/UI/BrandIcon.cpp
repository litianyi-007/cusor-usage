#include "UI/BrandIcon.h"
#include "UI/Theme.h"

#include <wincodec.h>
#include <wrl/client.h>

#include <algorithm>
#include <cmath>
#include <fstream>
#include <vector>

namespace gg {

using Microsoft::WRL::ComPtr;

namespace {

constexpr float kPi = 3.14159265358979323846f;

float deg2rad(float d) { return d * kPi / 180.0f; }

/// Draw stylized vector 'G' in Direct2D top-down coordinates (matching macOS CoreGraphics arc geometry).
void drawStylizedG(
    ID2D1RenderTarget* rt,
    ID2D1Factory* factory,
    D2D1_POINT_2F center,
    float radius,
    float strokeWidth,
    const D2D1_GRADIENT_STOP* stops,
    UINT32 stopCount) {
    ComPtr<ID2D1PathGeometry> geo;
    if (FAILED(factory->CreatePathGeometry(&geo))) return;

    ComPtr<ID2D1GeometrySink> sink;
    if (FAILED(geo->Open(&sink))) return;

    // macOS bottom-up angles 42 deg -> 352 deg CCW correspond in top-down Y to -42 deg -> -352 deg
    // (i.e. 318 deg going counter-clockwise through 270(top) -> 180(left) -> 90(bottom) -> 8(right-mid))
    auto ptAt = [&](float macDeg) -> D2D1_POINT_2F {
        float rad = deg2rad(macDeg);
        return D2D1::Point2F(center.x + std::cos(rad) * radius,
                             center.y - std::sin(rad) * radius);
    };

    sink->BeginFigure(ptAt(42.0f), D2D1_FIGURE_BEGIN_HOLLOW);
    // Sweep 310 degrees counter-clockwise in macOS coords = counter-clockwise in top-down coords!
    // Wait: top-down Y goes down, so increasing macDeg moves UP (CCW visually).
    // In D2D top-down, visually CCW = D2D1_SWEEP_DIRECTION_COUNTER_CLOCKWISE.
    D2D1_ARC_SEGMENT arc{};
    arc.point = ptAt(352.0f);
    arc.size = D2D1::SizeF(radius, radius);
    arc.rotationAngle = 0.0f;
    arc.sweepDirection = D2D1_SWEEP_DIRECTION_COUNTER_CLOCKWISE;
    arc.arcSize = D2D1_ARC_SIZE_LARGE;
    sink->AddArc(arc);

    float barY = center.y + radius * 0.12f; // macOS center.y - radius*0.12 flipped to top-down
    sink->AddLine(D2D1::Point2F(center.x + radius * 0.98f, barY));
    sink->AddLine(D2D1::Point2F(center.x + radius * 0.04f, barY));
    sink->EndFigure(D2D1_FIGURE_END_OPEN);
    sink->Close();

    ComPtr<ID2D1StrokeStyle> strokeStyle;
    D2D1_STROKE_STYLE_PROPERTIES props = D2D1::StrokeStyleProperties(
        D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND,
        D2D1_LINE_JOIN_ROUND, 10.0f);
    factory->CreateStrokeStyle(props, nullptr, 0, &strokeStyle);

    ComPtr<ID2D1GradientStopCollection> stopCol;
    if (FAILED(rt->CreateGradientStopCollection(stops, stopCount, &stopCol))) return;

    ComPtr<ID2D1LinearGradientBrush> brush;
    D2D1_LINEAR_GRADIENT_BRUSH_PROPERTIES lbp{};
    lbp.startPoint = D2D1::Point2F(center.x - radius, center.y - radius);
    lbp.endPoint = D2D1::Point2F(center.x + radius, center.y + radius);
    if (FAILED(rt->CreateLinearGradientBrush(lbp, stopCol.Get(), &brush))) return;

    rt->DrawGeometry(geo.Get(), brush.Get(), strokeWidth, strokeStyle.Get());
}

void drawSparkle(
    ID2D1RenderTarget* rt,
    ID2D1Factory* factory,
    D2D1_POINT_2F center,
    float outerRadius,
    float innerRadius,
    D2D1_COLOR_F color,
    float angleDeg = 0.0f) {
    ComPtr<ID2D1PathGeometry> geo;
    if (FAILED(factory->CreatePathGeometry(&geo))) return;
    ComPtr<ID2D1GeometrySink> sink;
    if (FAILED(geo->Open(&sink))) return;

    float baseRad = deg2rad(angleDeg);
    for (int i = 0; i < 8; ++i) {
        float ang = baseRad + static_cast<float>(i) * (kPi / 4.0f);
        float r = (i % 2 == 0) ? outerRadius : innerRadius;
        D2D1_POINT_2F pt = D2D1::Point2F(center.x + std::cos(ang) * r, center.y + std::sin(ang) * r);
        if (i == 0) sink->BeginFigure(pt, D2D1_FIGURE_BEGIN_FILLED);
        else sink->AddLine(pt);
    }
    sink->EndFigure(D2D1_FIGURE_END_CLOSED);
    sink->Close();

    ComPtr<ID2D1SolidColorBrush> brush;
    if (SUCCEEDED(rt->CreateSolidColorBrush(color, &brush))) {
        rt->FillGeometry(geo.Get(), brush.Get());
    }
}

bool renderAppIconToPngBytes(int sizePx, std::vector<uint8_t>& outPng) {
    ComPtr<IWICImagingFactory> wic;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic)))) {
        return false;
    }
    ComPtr<ID2D1Factory> d2d;
    if (FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, IID_PPV_ARGS(&d2d)))) {
        return false;
    }
    ComPtr<IWICBitmap> bitmap;
    if (FAILED(wic->CreateBitmap(sizePx, sizePx, GUID_WICPixelFormat32bppPBGRA, WICBitmapCacheOnDemand, &bitmap))) {
        return false;
    }

    D2D1_RENDER_TARGET_PROPERTIES props = D2D1::RenderTargetProperties(
        D2D1_RENDER_TARGET_TYPE_DEFAULT,
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
    ComPtr<ID2D1RenderTarget> rt;
    if (FAILED(d2d->CreateWicBitmapRenderTarget(bitmap.Get(), props, &rt))) return false;

    rt->BeginDraw();
    rt->Clear(D2D1::ColorF(0, 0, 0, 0));
    BrandIcon::drawAppIcon(rt.Get(), d2d.Get(), D2D1::RectF(0, 0, static_cast<float>(sizePx), static_cast<float>(sizePx)));
    if (FAILED(rt->EndDraw())) return false;

    ComPtr<IStream> memStream;
    if (FAILED(CreateStreamOnHGlobal(nullptr, TRUE, &memStream))) return false;

    ComPtr<IWICBitmapEncoder> encoder;
    if (FAILED(wic->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder))) return false;
    if (FAILED(encoder->Initialize(memStream.Get(), WICBitmapEncoderNoCache))) return false;

    ComPtr<IWICBitmapFrameEncode> frame;
    if (FAILED(encoder->CreateNewFrame(&frame, nullptr))) return false;
    if (FAILED(frame->Initialize(nullptr))) return false;
    if (FAILED(frame->SetSize(sizePx, sizePx))) return false;
    WICPixelFormatGUID pf = GUID_WICPixelFormat32bppBGRA;
    frame->SetPixelFormat(&pf);
    if (FAILED(frame->WriteSource(bitmap.Get(), nullptr))) return false;
    if (FAILED(frame->Commit())) return false;
    if (FAILED(encoder->Commit())) return false;

    HGLOBAL hMem = nullptr;
    if (FAILED(GetHGlobalFromStream(memStream.Get(), &hMem)) || !hMem) return false;
    SIZE_T sz = GlobalSize(hMem);
    void* ptr = GlobalLock(hMem);
    if (!ptr || sz == 0) return false;
    outPng.assign(static_cast<uint8_t*>(ptr), static_cast<uint8_t*>(ptr) + sz);
    GlobalUnlock(hMem);
    return true;
}

} // namespace

void BrandIcon::drawGGIcon(
    ID2D1RenderTarget* rt,
    ID2D1Factory* factory,
    D2D1_RECT_F rect,
    float sparkleAngleDeg,
    float glowPulse) {
    float size = std::min(rect.right - rect.left, rect.bottom - rect.top);
    float s = size / 100.0f;
    float ox = rect.left + (rect.right - rect.left - size) * 0.5f;
    float oy = rect.top + (rect.bottom - rect.top - size) * 0.5f;
    D2D1_POINT_2F nexus(ox + 50.0f * s, oy + 54.0f * s);

    // 1) Soft tri-tone ambient aura bloom (intensifies dynamically during token pulse)
    {
        float auraAlpha = 0.14f + 0.34f * glowPulse;
        D2D1_GRADIENT_STOP glowStops[2] = {
            {0.0f, theme::rgba(0.28f, 0.80f, 0.86f, auraAlpha)},
            {1.0f, theme::rgba(0.28f, 0.80f, 0.86f, 0.0f)},
        };
        ComPtr<ID2D1GradientStopCollection> sc;
        if (SUCCEEDED(rt->CreateGradientStopCollection(glowStops, 2, &sc))) {
            ComPtr<ID2D1RadialGradientBrush> rb;
            if (SUCCEEDED(rt->CreateRadialGradientBrush(
                    D2D1::RadialGradientBrushProperties(nexus, D2D1::Point2F(0, 0), 48.0f * s, 48.0f * s),
                    sc.Get(), &rb))) {
                rt->FillEllipse(D2D1::Ellipse(nexus, 48.0f * s, 48.0f * s), rb.Get());
            }
        }
    }

    // 2) Luminous orbital ring connecting the 3 G constellations (Grok · Gemini · GPT)
    {
        float ringR = 25.5f * s;
        const D2D1_GRADIENT_STOP ringStops[3] = {
            {0.00f, theme::rgba(0.72f, 0.40f, 0.98f, 0.42f + 0.25f * glowPulse)},
            {0.50f, theme::rgba(0.14f, 0.84f, 0.82f, 0.44f + 0.25f * glowPulse)},
            {1.00f, theme::rgba(0.98f, 0.74f, 0.28f, 0.42f + 0.25f * glowPulse)},
        };
        ComPtr<ID2D1GradientStopCollection> rsc;
        ComPtr<ID2D1LinearGradientBrush> rlb;
        if (SUCCEEDED(rt->CreateGradientStopCollection(ringStops, 3, &rsc)) &&
            SUCCEEDED(rt->CreateLinearGradientBrush(
                D2D1::LinearGradientBrushProperties(
                    D2D1::Point2F(nexus.x - ringR, nexus.y - ringR),
                    D2D1::Point2F(nexus.x + ringR, nexus.y + ringR)),
                rsc.Get(), &rlb))) {
            rt->DrawEllipse(D2D1::Ellipse(nexus, ringR, ringR), rlb.Get(), std::max(0.9f, 2.4f * s));
        }
    }

    // 3) Three sculptural G emblems in an equilateral Tri-G constellation:
    //    Top = Grok (indigo -> violet -> coral -> solar orange)
    //    Bottom-Left = Gemini (cyan -> emerald -> Google blue)
    //    Bottom-Right = GPT (mint -> jade -> luminous gold)
    const float gRadius = 15.8f * s;
    const float gStroke = 8.4f * s;

    const D2D1_GRADIENT_STOP grokStops[4] = {
        {0.00f, theme::rgba(0.32f, 0.46f, 0.99f, 1.0f)},
        {0.38f, theme::rgba(0.64f, 0.34f, 0.97f, 1.0f)},
        {0.72f, theme::rgba(0.97f, 0.35f, 0.56f, 1.0f)},
        {1.00f, theme::rgba(1.00f, 0.64f, 0.24f, 1.0f)},
    };
    drawStylizedG(rt, factory,
                  D2D1::Point2F(ox + 50.0f * s, oy + 26.5f * s),
                  gRadius, gStroke, grokStops, 4);

    const D2D1_GRADIENT_STOP geminiStops[3] = {
        {0.00f, theme::rgba(0.08f, 0.80f, 0.92f, 1.0f)},
        {0.50f, theme::rgba(0.16f, 0.86f, 0.62f, 1.0f)},
        {1.00f, theme::rgba(0.28f, 0.54f, 0.98f, 1.0f)},
    };
    drawStylizedG(rt, factory,
                  D2D1::Point2F(ox + 26.5f * s, oy + 69.0f * s),
                  gRadius, gStroke, geminiStops, 3);

    const D2D1_GRADIENT_STOP gptStops[3] = {
        {0.00f, theme::rgba(0.12f, 0.88f, 0.62f, 1.0f)},
        {0.52f, theme::rgba(0.36f, 0.88f, 0.66f, 1.0f)},
        {1.00f, theme::rgba(1.00f, 0.78f, 0.26f, 1.0f)},
    };
    drawStylizedG(rt, factory,
                  D2D1::Point2F(ox + 73.5f * s, oy + 69.0f * s),
                  gRadius, gStroke, gptStops, 3);

    // 4) Central radiant star core nestled inside the negative-space triangle
    drawSparkle(rt, factory,
                nexus,
                (9.2f + glowPulse * 2.4f) * s,
                2.8f * s,
                theme::rgba(1.0f, 1.0f, 1.0f, 0.96f),
                sparkleAngleDeg);
}

void BrandIcon::drawCursorBadge(ID2D1RenderTarget* rt, ID2D1Factory* factory, D2D1_RECT_F rect) {
    float size = std::min(rect.right - rect.left, rect.bottom - rect.top);
    float s = size / 100.0f;
    float cx = (rect.left + rect.right) * 0.5f;
    float cy = (rect.top + rect.bottom) * 0.5f;

    const D2D1_GRADIENT_STOP stops[4] = {
        {0.00f, theme::rgba(0.28f, 0.48f, 0.98f, 1.0f)},
        {0.38f, theme::rgba(0.60f, 0.34f, 0.97f, 1.0f)},
        {0.72f, theme::rgba(0.96f, 0.35f, 0.56f, 1.0f)},
        {1.00f, theme::rgba(0.99f, 0.62f, 0.24f, 1.0f)},
    };
    drawStylizedG(rt, factory, D2D1::Point2F(cx, cy), 33.0f * s, 16.0f * s, stops, 4);
}

void BrandIcon::drawAntigravityBadge(
    ID2D1RenderTarget* rt,
    ID2D1Factory* factory,
    D2D1_RECT_F rect,
    float sparkleAngleDeg) {
    float size = std::min(rect.right - rect.left, rect.bottom - rect.top);
    float s = size / 100.0f;
    float cx = (rect.left + rect.right) * 0.5f;
    float cy = (rect.top + rect.bottom) * 0.5f;
    float r = 36.0f * s;

    ComPtr<ID2D1PathGeometry> geo;
    if (SUCCEEDED(factory->CreatePathGeometry(&geo))) {
        ComPtr<ID2D1GeometrySink> sink;
        if (SUCCEEDED(geo->Open(&sink))) {
            auto ptAt = [&](float macDeg) {
                float rad = deg2rad(macDeg);
                return D2D1::Point2F(cx + std::cos(rad) * r, cy - std::sin(rad) * r);
            };
            sink->BeginFigure(ptAt(20.0f), D2D1_FIGURE_BEGIN_HOLLOW);
            D2D1_ARC_SEGMENT arc{};
            arc.point = ptAt(320.0f);
            arc.size = D2D1::SizeF(r, r);
            arc.sweepDirection = D2D1_SWEEP_DIRECTION_COUNTER_CLOCKWISE;
            arc.arcSize = D2D1_ARC_SIZE_LARGE;
            sink->AddArc(arc);
            sink->EndFigure(D2D1_FIGURE_END_OPEN);
            sink->Close();

            ComPtr<ID2D1StrokeStyle> ss;
            factory->CreateStrokeStyle(
                D2D1::StrokeStyleProperties(D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND, D2D1_LINE_JOIN_ROUND),
                nullptr, 0, &ss);

            const D2D1_GRADIENT_STOP stops[3] = {
                {0.0f, theme::rgba(0.08f, 0.79f, 0.89f, 1.0f)},
                {0.5f, theme::rgba(0.18f, 0.84f, 0.56f, 1.0f)},
                {1.0f, theme::rgba(0.26f, 0.52f, 0.96f, 1.0f)},
            };
            ComPtr<ID2D1GradientStopCollection> sc;
            if (SUCCEEDED(rt->CreateGradientStopCollection(stops, 3, &sc))) {
                ComPtr<ID2D1LinearGradientBrush> lb;
                if (SUCCEEDED(rt->CreateLinearGradientBrush(
                        D2D1::LinearGradientBrushProperties(D2D1::Point2F(cx - r, cy + r), D2D1::Point2F(cx + r, cy - r)),
                        sc.Get(), &lb))) {
                    rt->DrawGeometry(geo.Get(), lb.Get(), 11.0f * s, ss.Get());
                }
            }
        }
    }

    drawSparkle(rt, factory,
                D2D1::Point2F(cx + 2.0f * s, cy),
                22.0f * s, 7.5f * s,
                theme::rgba(0.24f, 0.86f, 0.72f, 1.0f),
                sparkleAngleDeg);
}

void BrandIcon::drawGptBadge(
    ID2D1RenderTarget* rt,
    ID2D1Factory* factory,
    D2D1_RECT_F rect,
    float spinAngleDeg) {
    float size = std::min(rect.right - rect.left, rect.bottom - rect.top);
    float cx = (rect.left + rect.right) * 0.5f;
    float cy = (rect.top + rect.bottom) * 0.5f;
    float r = size * 0.44f;

    D2D1::Matrix3x2F oldXf;
    rt->GetTransform(&oldXf);
    if (std::abs(spinAngleDeg) > 0.01f) {
        rt->SetTransform(D2D1::Matrix3x2F::Rotation(spinAngleDeg, D2D1::Point2F(cx, cy)) * oldXf);
    }

    const D2D1_GRADIENT_STOP stops[3] = {
        {0.0f, theme::rgba(0.10f, 0.86f, 0.60f, 1.0f)},
        {0.55f, theme::rgba(0.26f, 0.84f, 0.74f, 1.0f)},
        {1.0f, theme::rgba(0.98f, 0.76f, 0.28f, 1.0f)},
    };
    ComPtr<ID2D1GradientStopCollection> sc;
    ComPtr<ID2D1LinearGradientBrush> lb;
    if (SUCCEEDED(rt->CreateGradientStopCollection(stops, 3, &sc)) &&
        SUCCEEDED(rt->CreateLinearGradientBrush(
            D2D1::LinearGradientBrushProperties(D2D1::Point2F(cx - r, cy - r), D2D1::Point2F(cx + r, cy + r)),
            sc.Get(), &lb))) {
        ComPtr<ID2D1StrokeStyle> ss;
        factory->CreateStrokeStyle(
            D2D1::StrokeStyleProperties(D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND, D2D1_LINE_JOIN_ROUND),
            nullptr, 0, &ss);

        // OpenAI-inspired luminous 6-petal interwoven rosette
        float petalOffset = r * 0.40f;
        float petalRx = r * 0.56f;
        float petalRy = r * 0.34f;
        float sw = std::max(1.2f, size * 0.085f);
        for (int i = 0; i < 6; ++i) {
            float deg = static_cast<float>(i) * 60.0f;
            float rad = deg2rad(deg);
            D2D1_POINT_2F pc(cx + std::cos(rad) * petalOffset, cy + std::sin(rad) * petalOffset);
            D2D1::Matrix3x2F curXf;
            rt->GetTransform(&curXf);
            rt->SetTransform(D2D1::Matrix3x2F::Rotation(deg + 30.0f, pc) * curXf);
            rt->DrawEllipse(D2D1::Ellipse(pc, petalRx, petalRy), lb.Get(), sw, ss.Get());
            rt->SetTransform(curXf);
        }
    }

    rt->SetTransform(oldXf);
}

void BrandIcon::drawAppIcon(ID2D1RenderTarget* rt, ID2D1Factory* factory, D2D1_RECT_F rect) {
    float s = std::min(rect.right - rect.left, rect.bottom - rect.top);
    D2D1_ROUNDED_RECT rr = D2D1::RoundedRect(rect, s * 0.22f, s * 0.22f);

    const D2D1_GRADIENT_STOP bgStops[2] = {
        {0.0f, theme::rgba(0.14f, 0.17f, 0.34f, 1.0f)},
        {1.0f, theme::rgba(0.06f, 0.08f, 0.17f, 1.0f)},
    };
    ComPtr<ID2D1GradientStopCollection> sc;
    if (SUCCEEDED(rt->CreateGradientStopCollection(bgStops, 2, &sc))) {
        ComPtr<ID2D1LinearGradientBrush> bg;
        if (SUCCEEDED(rt->CreateLinearGradientBrush(
                D2D1::LinearGradientBrushProperties(D2D1::Point2F(rect.left, rect.top), D2D1::Point2F(rect.right, rect.bottom)),
                sc.Get(), &bg))) {
            rt->FillRoundedRectangle(rr, bg.Get());
        }
    }

    // Subtle top specular highlight
    const D2D1_GRADIENT_STOP glowStops[2] = {
        {0.0f, theme::rgba(0.42f, 0.56f, 0.98f, 0.28f)},
        {1.0f, theme::rgba(0.42f, 0.56f, 0.98f, 0.0f)},
    };
    ComPtr<ID2D1GradientStopCollection> gsc;
    if (SUCCEEDED(rt->CreateGradientStopCollection(glowStops, 2, &gsc))) {
        ComPtr<ID2D1RadialGradientBrush> gb;
        auto gc = D2D1::Point2F(rect.left + s * 0.35f, rect.top + s * 0.15f);
        if (SUCCEEDED(rt->CreateRadialGradientBrush(
                D2D1::RadialGradientBrushProperties(gc, D2D1::Point2F(0, 0), s * 0.65f, s * 0.65f),
                gsc.Get(), &gb))) {
            rt->FillRoundedRectangle(rr, gb.Get());
        }
    }

    // Rim border
    ComPtr<ID2D1SolidColorBrush> rim;
    if (SUCCEEDED(rt->CreateSolidColorBrush(theme::rgba(1.0f, 1.0f, 1.0f, 0.16f), &rim))) {
        rt->DrawRoundedRectangle(rr, rim.Get(), std::max(1.0f, s * 0.012f));
    }

    // Central Tri-G Emblem (Grok · Gemini · GPT)
    float ggSz = s * 0.68f;
    float gx = rect.left + (s - ggSz) * 0.5f;
    float gy = rect.top + (s - ggSz) * 0.5f - s * 0.055f;
    drawGGIcon(rt, factory, D2D1::RectF(gx, gy, gx + ggSz, gy + ggSz));

    // Bottom tri-segment gauge arcs (Grok coral · Gemini cyan-emerald · GPT gold)
    ComPtr<ID2D1StrokeStyle> ss;
    factory->CreateStrokeStyle(
        D2D1::StrokeStyleProperties(D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND),
        nullptr, 0, &ss);

    auto drawArc = [&](float startMacDeg, float endMacDeg, D2D1_COLOR_F color) {
        float cx = rect.left + s * 0.5f;
        float cy = rect.top + s * 0.54f;
        float r = s * 0.365f;
        ComPtr<ID2D1PathGeometry> geo;
        if (FAILED(factory->CreatePathGeometry(&geo))) return;
        ComPtr<ID2D1GeometrySink> sink;
        if (FAILED(geo->Open(&sink))) return;
        auto ptAt = [&](float d) {
            float rad = deg2rad(d);
            return D2D1::Point2F(cx + std::cos(rad) * r, cy - std::sin(rad) * r);
        };
        sink->BeginFigure(ptAt(startMacDeg), D2D1_FIGURE_BEGIN_HOLLOW);
        D2D1_ARC_SEGMENT a{};
        a.point = ptAt(endMacDeg);
        a.size = D2D1::SizeF(r, r);
        a.sweepDirection = D2D1_SWEEP_DIRECTION_COUNTER_CLOCKWISE;
        a.arcSize = D2D1_ARC_SIZE_SMALL;
        sink->AddArc(a);
        sink->EndFigure(D2D1_FIGURE_END_OPEN);
        sink->Close();

        ComPtr<ID2D1SolidColorBrush> b;
        if (SUCCEEDED(rt->CreateSolidColorBrush(color, &b))) {
            rt->DrawGeometry(geo.Get(), b.Get(), std::max(1.5f, s * 0.034f), ss.Get());
        }
    };

    drawArc(214.0f, 246.0f, theme::rgba(0.96f, 0.42f, 0.56f, 0.94f)); // Grok
    drawArc(254.0f, 286.0f, theme::rgba(0.14f, 0.85f, 0.72f, 0.94f)); // Gemini
    drawArc(294.0f, 326.0f, theme::rgba(0.99f, 0.76f, 0.28f, 0.94f)); // GPT
}

HICON BrandIcon::createTrayIcon(int sizePx, int badgeStatus) {
    sizePx = std::clamp(sizePx, 16, 128);
    ComPtr<IWICImagingFactory> wic;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic)))) {
        return nullptr;
    }
    ComPtr<ID2D1Factory> d2d;
    if (FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, IID_PPV_ARGS(&d2d)))) {
        return nullptr;
    }
    ComPtr<IWICBitmap> bitmap;
    if (FAILED(wic->CreateBitmap(sizePx, sizePx, GUID_WICPixelFormat32bppPBGRA, WICBitmapCacheOnDemand, &bitmap))) {
        return nullptr;
    }

    D2D1_RENDER_TARGET_PROPERTIES props = D2D1::RenderTargetProperties(
        D2D1_RENDER_TARGET_TYPE_DEFAULT,
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
    ComPtr<ID2D1RenderTarget> rt;
    if (FAILED(d2d->CreateWicBitmapRenderTarget(bitmap.Get(), props, &rt))) return nullptr;

    rt->BeginDraw();
    rt->Clear(D2D1::ColorF(0, 0, 0, 0));

    float fSize = static_cast<float>(sizePx);
    // Subtle dark glass squircle backdrop for high contrast on both light & dark Windows taskbars
    D2D1_ROUNDED_RECT bgRR = D2D1::RoundedRect(D2D1::RectF(0.5f, 0.5f, fSize - 0.5f, fSize - 0.5f), fSize * 0.24f, fSize * 0.24f);
    ComPtr<ID2D1SolidColorBrush> bgBrush;
    if (SUCCEEDED(rt->CreateSolidColorBrush(theme::rgba(0.08f, 0.10f, 0.18f, 0.94f), &bgBrush))) {
        rt->FillRoundedRectangle(bgRR, bgBrush.Get());
    }
    ComPtr<ID2D1SolidColorBrush> rimBrush;
    if (SUCCEEDED(rt->CreateSolidColorBrush(theme::rgba(1.0f, 1.0f, 1.0f, 0.20f), &rimBrush))) {
        rt->DrawRoundedRectangle(bgRR, rimBrush.Get(), std::max(1.0f, fSize * 0.04f));
    }

    float pad = fSize * 0.08f;
    drawGGIcon(rt.Get(), d2d.Get(), D2D1::RectF(pad, pad, fSize - pad, fSize - pad));

    // Optional corner status indicator dot
    if (badgeStatus != 0) {
        D2D1_COLOR_F dotCol = theme::kGeminiCyan;
        if (badgeStatus == 1) dotCol = theme::kWarnAmber;
        else if (badgeStatus == 2) dotCol = theme::kDangerRed;
        ComPtr<ID2D1SolidColorBrush> dotBrush;
        if (SUCCEEDED(rt->CreateSolidColorBrush(dotCol, &dotBrush))) {
            float r = fSize * 0.15f;
            rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(fSize - r * 1.15f, r * 1.15f), r, r), dotBrush.Get());
        }
    }

    if (FAILED(rt->EndDraw())) return nullptr;

    // Copy WIC pixels into a top-down 32bpp DIB for CreateIconIndirect
    BITMAPV5HEADER bi{};
    bi.bV5Size = sizeof(BITMAPV5HEADER);
    bi.bV5Width = sizePx;
    bi.bV5Height = -sizePx; // top-down
    bi.bV5Planes = 1;
    bi.bV5BitCount = 32;
    bi.bV5Compression = BI_BITFIELDS;
    bi.bV5RedMask = 0x00FF0000;
    bi.bV5GreenMask = 0x0000FF00;
    bi.bV5BlueMask = 0x000000FF;
    bi.bV5AlphaMask = 0xFF000000;

    void* bits = nullptr;
    HDC hdc = GetDC(nullptr);
    HBITMAP hColor = CreateDIBSection(hdc, reinterpret_cast<BITMAPINFO*>(&bi), DIB_RGB_COLORS, &bits, nullptr, 0);
    ReleaseDC(nullptr, hdc);
    if (!hColor || !bits) {
        if (hColor) DeleteObject(hColor);
        return nullptr;
    }

    WICRect rc{0, 0, sizePx, sizePx};
    bitmap->CopyPixels(&rc, sizePx * 4, sizePx * sizePx * 4, static_cast<BYTE*>(bits));

    HBITMAP hMask = CreateBitmap(sizePx, sizePx, 1, 1, nullptr);
    ICONINFO ii{};
    ii.fIcon = TRUE;
    ii.hbmMask = hMask;
    ii.hbmColor = hColor;
    HICON hIcon = CreateIconIndirect(&ii);

    DeleteObject(hMask);
    DeleteObject(hColor);
    return hIcon;
}

bool BrandIcon::writeMultiResIco(const std::wstring& outPath) {
    const int sizes[] = {16, 32, 48, 64, 128, 256};
    std::vector<std::vector<uint8_t>> pngs;
    pngs.reserve(std::size(sizes));
    for (int sz : sizes) {
        std::vector<uint8_t> bytes;
        if (!renderAppIconToPngBytes(sz, bytes)) return false;
        pngs.push_back(std::move(bytes));
    }

    std::ofstream ofs(outPath, std::ios::binary | std::ios::trunc);
    if (!ofs) return false;

    uint16_t header[3] = {0, 1, static_cast<uint16_t>(pngs.size())};
    ofs.write(reinterpret_cast<const char*>(header), sizeof(header));

    uint32_t offset = 6 + static_cast<uint32_t>(pngs.size()) * 16;
    for (size_t i = 0; i < pngs.size(); ++i) {
        uint8_t entry[16]{};
        entry[0] = (sizes[i] >= 256) ? 0 : static_cast<uint8_t>(sizes[i]);
        entry[1] = (sizes[i] >= 256) ? 0 : static_cast<uint8_t>(sizes[i]);
        entry[2] = 0;
        entry[3] = 0;
        uint16_t planes = 1;
        uint16_t bpp = 32;
        uint32_t bytesInRes = static_cast<uint32_t>(pngs[i].size());
        std::memcpy(entry + 4, &planes, 2);
        std::memcpy(entry + 6, &bpp, 2);
        std::memcpy(entry + 8, &bytesInRes, 4);
        std::memcpy(entry + 12, &offset, 4);
        ofs.write(reinterpret_cast<const char*>(entry), 16);
        offset += bytesInRes;
    }
    for (const auto& p : pngs) {
        ofs.write(reinterpret_cast<const char*>(p.data()), static_cast<std::streamsize>(p.size()));
    }
    return ofs.good();
}

} // namespace gg
