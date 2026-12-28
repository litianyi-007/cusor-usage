#include "UI/FloatingHudWindow.h"
#include "Core/Diagnostics.h"
#include "Core/Formatting.h"
#include "UI/BrandIcon.h"
#include "UI/DwmGlass.h"
#include "UI/Theme.h"

#include <dwmapi.h>
#include <windowsx.h>

#include <algorithm>
#include <cmath>

namespace gg {

using Microsoft::WRL::ComPtr;

namespace {

constexpr wchar_t kHudWindowClass[] = L"GGUsageFloatingHudClass";
constexpr float kExpandedCardWidth = 404.0f;
constexpr float kPureFrostMargin = 14.0f;

// DirectWrite typography helper with tabular digits enabled so animated counters never jitter
struct TextStyle {
    const wchar_t* family = L"Segoe UI Variable Text";
    float size = 12.0f;
    DWRITE_FONT_WEIGHT weight = DWRITE_FONT_WEIGHT_REGULAR;
    DWRITE_TEXT_ALIGNMENT align = DWRITE_TEXT_ALIGNMENT_LEADING;
    DWRITE_PARAGRAPH_ALIGNMENT vAlign = DWRITE_PARAGRAPH_ALIGNMENT_CENTER;
    bool tabularDigits = false;
    bool singleLine = true;
};

ComPtr<IDWriteTextLayout> createTextLayout(
    IDWriteFactory* dw,
    const std::wstring& text,
    const TextStyle& st,
    float maxW,
    float maxH) {
    ComPtr<IDWriteTextFormat> fmt;
    HRESULT hr = dw->CreateTextFormat(
        st.family, nullptr, st.weight, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
        st.size, L"zh-CN", &fmt);
    if (FAILED(hr)) {
        hr = dw->CreateTextFormat(
            L"Microsoft YaHei UI", nullptr, st.weight, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
            st.size, L"zh-CN", &fmt);
    }
    if (FAILED(hr)) return nullptr;

    fmt->SetTextAlignment(st.align);
    fmt->SetParagraphAlignment(st.vAlign);
    if (st.singleLine) {
        fmt->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
        DWRITE_TRIMMING trim{DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0};
        ComPtr<IDWriteInlineObject> ellipsis;
        if (SUCCEEDED(dw->CreateEllipsisTrimmingSign(fmt.Get(), &ellipsis))) {
            fmt->SetTrimming(&trim, ellipsis.Get());
        }
    } else {
        fmt->SetWordWrapping(DWRITE_WORD_WRAPPING_WRAP);
    }

    ComPtr<IDWriteTextLayout> layout;
    if (FAILED(dw->CreateTextLayout(text.c_str(), static_cast<UINT32>(text.size()), fmt.Get(), maxW, maxH, &layout))) {
        return nullptr;
    }

    if (st.tabularDigits) {
        ComPtr<IDWriteTypography> typo;
        if (SUCCEEDED(dw->CreateTypography(&typo))) {
            DWRITE_FONT_FEATURE feat{DWRITE_FONT_FEATURE_TAG_TABULAR_FIGURES, 1};
            typo->AddFontFeature(feat);
            DWRITE_TEXT_RANGE range{0, static_cast<UINT32>(text.size())};
            layout->SetTypography(typo.Get(), range);
        }
    }
    return layout;
}

void drawText(
    ID2D1RenderTarget* rt,
    IDWriteFactory* dw,
    const std::string& utf8,
    D2D1_RECT_F rect,
    D2D1_COLOR_F color,
    const TextStyle& st) {
    if (utf8.empty() || rect.right <= rect.left || rect.bottom <= rect.top) return;
    std::wstring wide = Formatting::toWide(utf8);
    auto layout = createTextLayout(dw, wide, st, rect.right - rect.left, rect.bottom - rect.top);
    if (!layout) return;
    ComPtr<ID2D1SolidColorBrush> brush;
    if (SUCCEEDED(rt->CreateSolidColorBrush(color, &brush))) {
        rt->DrawTextLayout(D2D1::Point2F(rect.left, rect.top), layout.Get(), brush.Get(),
                           D2D1_DRAW_TEXT_OPTIONS_ENABLE_COLOR_FONT | D2D1_DRAW_TEXT_OPTIONS_CLIP);
    }
}

void fillRounded(ID2D1RenderTarget* rt, D2D1_RECT_F r, float rad, D2D1_COLOR_F color) {
    ComPtr<ID2D1SolidColorBrush> b;
    if (SUCCEEDED(rt->CreateSolidColorBrush(color, &b))) {
        rt->FillRoundedRectangle(D2D1::RoundedRect(r, rad, rad), b.Get());
    }
}

void strokeRounded(ID2D1RenderTarget* rt, D2D1_RECT_F r, float rad, D2D1_COLOR_F color, float width = 1.0f) {
    ComPtr<ID2D1SolidColorBrush> b;
    if (SUCCEEDED(rt->CreateSolidColorBrush(color, &b))) {
        rt->DrawRoundedRectangle(D2D1::RoundedRect(r, rad, rad), b.Get(), width);
    }
}

/// Draw crisp vector icon glyphs (no missing emoji/Segoe MDL2 font issues!)
void drawGlyphRefresh(ID2D1RenderTarget* rt, ID2D1Factory* factory, D2D1_POINT_2F c, float r, float angleDeg, D2D1_COLOR_F col) {
    D2D1::Matrix3x2F oldXf;
    rt->GetTransform(&oldXf);
    rt->SetTransform(D2D1::Matrix3x2F::Rotation(angleDeg, c) * oldXf);

    ComPtr<ID2D1PathGeometry> geo;
    if (SUCCEEDED(factory->CreatePathGeometry(&geo))) {
        ComPtr<ID2D1GeometrySink> sink;
        if (SUCCEEDED(geo->Open(&sink))) {
            constexpr float kPi = 3.14159265f;
            float a0 = -35.0f * kPi / 180.0f;
            float a1 = 260.0f * kPi / 180.0f;
            sink->BeginFigure(D2D1::Point2F(c.x + std::cos(a0) * r, c.y + std::sin(a0) * r), D2D1_FIGURE_BEGIN_HOLLOW);
            D2D1_ARC_SEGMENT arc{};
            arc.point = D2D1::Point2F(c.x + std::cos(a1) * r, c.y + std::sin(a1) * r);
            arc.size = D2D1::SizeF(r, r);
            arc.sweepDirection = D2D1_SWEEP_DIRECTION_CLOCKWISE;
            arc.arcSize = D2D1_ARC_SIZE_LARGE;
            sink->AddArc(arc);
            sink->EndFigure(D2D1_FIGURE_END_OPEN);
            sink->Close();

            ComPtr<ID2D1SolidColorBrush> b;
            ComPtr<ID2D1StrokeStyle> ss;
            factory->CreateStrokeStyle(D2D1::StrokeStyleProperties(D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND), nullptr, 0, &ss);
            if (SUCCEEDED(rt->CreateSolidColorBrush(col, &b))) {
                rt->DrawGeometry(geo.Get(), b.Get(), 1.5f, ss.Get());
                // Small arrowhead at start
                D2D1_POINT_2F tip(c.x + std::cos(a0) * r, c.y + std::sin(a0) * r);
                rt->DrawLine(tip, D2D1::Point2F(tip.x - 3.6f, tip.y - 0.8f), b.Get(), 1.4f, ss.Get());
                rt->DrawLine(tip, D2D1::Point2F(tip.x - 0.6f, tip.y - 3.8f), b.Get(), 1.4f, ss.Get());
            }
        }
    }
    rt->SetTransform(oldXf);
}

void drawGlyphChevron(ID2D1RenderTarget* rt, ID2D1Factory* factory, D2D1_POINT_2F c, float s, bool pointUp, D2D1_COLOR_F col) {
    ComPtr<ID2D1SolidColorBrush> b;
    ComPtr<ID2D1StrokeStyle> ss;
    factory->CreateStrokeStyle(D2D1::StrokeStyleProperties(D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND, D2D1_LINE_JOIN_ROUND), nullptr, 0, &ss);
    if (SUCCEEDED(rt->CreateSolidColorBrush(col, &b))) {
        float dir = pointUp ? -1.0f : 1.0f;
        D2D1_POINT_2F p1(c.x - s, c.y - dir * s * 0.45f);
        D2D1_POINT_2F p2(c.x, c.y + dir * s * 0.55f);
        D2D1_POINT_2F p3(c.x + s, c.y - dir * s * 0.45f);
        rt->DrawLine(p1, p2, b.Get(), 1.6f, ss.Get());
        rt->DrawLine(p2, p3, b.Get(), 1.6f, ss.Get());
    }
}

void drawGlyphGear(ID2D1RenderTarget* rt, ID2D1Factory* factory, D2D1_POINT_2F c, float r, D2D1_COLOR_F col) {
    ComPtr<ID2D1SolidColorBrush> b;
    ComPtr<ID2D1StrokeStyle> ss;
    factory->CreateStrokeStyle(D2D1::StrokeStyleProperties(D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND), nullptr, 0, &ss);
    if (FAILED(rt->CreateSolidColorBrush(col, &b))) return;
    rt->DrawEllipse(D2D1::Ellipse(c, r * 0.48f, r * 0.48f), b.Get(), 1.4f);
    constexpr float kPi = 3.14159265f;
    for (int i = 0; i < 6; ++i) {
        float a = i * kPi / 3.0f;
        D2D1_POINT_2F p0(c.x + std::cos(a) * r * 0.68f, c.y + std::sin(a) * r * 0.68f);
        D2D1_POINT_2F p1(c.x + std::cos(a) * r * 1.02f, c.y + std::sin(a) * r * 1.02f);
        rt->DrawLine(p0, p1, b.Get(), 1.7f, ss.Get());
    }
}

void drawGlyphPin(ID2D1RenderTarget* rt, ID2D1Factory* factory, D2D1_POINT_2F c, float r, bool active, D2D1_COLOR_F col) {
    ComPtr<ID2D1SolidColorBrush> b;
    ComPtr<ID2D1StrokeStyle> ss;
    factory->CreateStrokeStyle(D2D1::StrokeStyleProperties(D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND), nullptr, 0, &ss);
    if (FAILED(rt->CreateSolidColorBrush(col, &b))) return;
    // Minimal modern pushpin silhouette
    D2D1_ROUNDED_RECT head = D2D1::RoundedRect(D2D1::RectF(c.x - r * 0.55f, c.y - r * 0.85f, c.x + r * 0.55f, c.y + r * 0.1f), 2.0f, 2.0f);
    if (active) rt->FillRoundedRectangle(head, b.Get());
    else rt->DrawRoundedRectangle(head, b.Get(), 1.3f);
    rt->DrawLine(D2D1::Point2F(c.x - r * 0.72f, c.y + r * 0.12f), D2D1::Point2F(c.x + r * 0.72f, c.y + r * 0.12f), b.Get(), 1.4f, ss.Get());
    rt->DrawLine(D2D1::Point2F(c.x, c.y + r * 0.12f), D2D1::Point2F(c.x, c.y + r * 0.92f), b.Get(), 1.4f, ss.Get());
}

void drawGlyphClose(ID2D1RenderTarget* rt, ID2D1Factory* factory, D2D1_POINT_2F c, float s, D2D1_COLOR_F col) {
    ComPtr<ID2D1SolidColorBrush> b;
    ComPtr<ID2D1StrokeStyle> ss;
    factory->CreateStrokeStyle(D2D1::StrokeStyleProperties(D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND), nullptr, 0, &ss);
    if (SUCCEEDED(rt->CreateSolidColorBrush(col, &b))) {
        rt->DrawLine(D2D1::Point2F(c.x - s, c.y - s), D2D1::Point2F(c.x + s, c.y + s), b.Get(), 1.5f, ss.Get());
        rt->DrawLine(D2D1::Point2F(c.x + s, c.y - s), D2D1::Point2F(c.x - s, c.y + s), b.Get(), 1.5f, ss.Get());
    }
}

void drawGlyphLock(ID2D1RenderTarget* rt, ID2D1Factory* factory, D2D1_POINT_2F c, float r, bool locked, D2D1_COLOR_F col) {
    ComPtr<ID2D1SolidColorBrush> b;
    ComPtr<ID2D1StrokeStyle> ss;
    factory->CreateStrokeStyle(D2D1::StrokeStyleProperties(D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND), nullptr, 0, &ss);
    if (FAILED(rt->CreateSolidColorBrush(col, &b))) return;
    D2D1_ROUNDED_RECT body = D2D1::RoundedRect(D2D1::RectF(c.x - r * 0.72f, c.y - r * 0.08f, c.x + r * 0.72f, c.y + r * 0.85f), 2.0f, 2.0f);
    if (locked) rt->FillRoundedRectangle(body, b.Get());
    else rt->DrawRoundedRectangle(body, b.Get(), 1.3f);
    // Shackle arch
    ComPtr<ID2D1PathGeometry> geo;
    if (SUCCEEDED(factory->CreatePathGeometry(&geo))) {
        ComPtr<ID2D1GeometrySink> sink;
        if (SUCCEEDED(geo->Open(&sink))) {
            float sr = r * 0.44f;
            sink->BeginFigure(D2D1::Point2F(c.x - sr, c.y - r * 0.08f), D2D1_FIGURE_BEGIN_HOLLOW);
            sink->AddLine(D2D1::Point2F(c.x - sr, c.y - r * 0.45f));
            D2D1_ARC_SEGMENT a{};
            a.point = D2D1::Point2F(c.x + sr, c.y - r * 0.45f);
            a.size = D2D1::SizeF(sr, sr);
            a.sweepDirection = D2D1_SWEEP_DIRECTION_CLOCKWISE;
            sink->AddArc(a);
            if (locked) sink->AddLine(D2D1::Point2F(c.x + sr, c.y - r * 0.08f));
            sink->EndFigure(D2D1_FIGURE_END_OPEN);
            sink->Close();
            rt->DrawGeometry(geo.Get(), b.Get(), 1.35f, ss.Get());
        }
    }
}

/// Draw glossy Liquid Glass meter bar with inner specular highlight + optional luminous sheen wave
void drawLiquidMeterBar(
    ID2D1RenderTarget* rt,
    D2D1_RECT_F rect,
    double percent,
    D2D1_COLOR_F tint,
    float sheenPhase) {
    float h = rect.bottom - rect.top;
    float r = h * 0.5f;
    float w = rect.right - rect.left;

    // Frosted recessed track
    fillRounded(rt, rect, r, theme::rgba(1.0f, 1.0f, 1.0f, 0.095f));
    strokeRounded(rt, rect, r, theme::rgba(1.0f, 1.0f, 1.0f, 0.085f), 0.75f);

    double clamped = Formatting::clampPercent(percent);
    if (clamped <= 0.01) return;
    float fillW = std::max(h, static_cast<float>(w * clamped / 100.0));
    fillW = std::min(fillW, w);
    D2D1_RECT_F fillRect = D2D1::RectF(rect.left, rect.top, rect.left + fillW, rect.bottom);

    // Soft colored under-glow near active bar tip (only on full-height panel bars so slim pill bars stay razor-clean)
    if (h >= 5.0f) {
        D2D1_GRADIENT_STOP gs[2] = {
            {0.0f, theme::rgba(tint.r, tint.g, tint.b, 0.42f)},
            {1.0f, theme::rgba(tint.r, tint.g, tint.b, 0.0f)},
        };
        ComPtr<ID2D1GradientStopCollection> sc;
        if (SUCCEEDED(rt->CreateGradientStopCollection(gs, 2, &sc))) {
            ComPtr<ID2D1RadialGradientBrush> rb;
            D2D1_POINT_2F tip(fillRect.right - r, (fillRect.top + fillRect.bottom) * 0.5f);
            if (SUCCEEDED(rt->CreateRadialGradientBrush(
                    D2D1::RadialGradientBrushProperties(tip, D2D1::Point2F(0, 0), h * 1.7f, h * 1.05f), sc.Get(), &rb))) {
                rt->FillEllipse(D2D1::Ellipse(tip, h * 1.7f, h * 1.05f), rb.Get());
            }
        }
    }

    // Vibrant vertical gradient fill
    const D2D1_GRADIENT_STOP stops[2] = {
        {0.0f, theme::rgba(std::min(1.0f, tint.r * 1.15f), std::min(1.0f, tint.g * 1.15f), std::min(1.0f, tint.b * 1.15f), 0.96f)},
        {1.0f, theme::rgba(tint.r * 0.85f, tint.g * 0.85f, tint.b * 0.85f, 1.0f)},
    };
    ComPtr<ID2D1GradientStopCollection> sc;
    if (SUCCEEDED(rt->CreateGradientStopCollection(stops, 2, &sc))) {
        ComPtr<ID2D1LinearGradientBrush> lb;
        if (SUCCEEDED(rt->CreateLinearGradientBrush(
                D2D1::LinearGradientBrushProperties(D2D1::Point2F(fillRect.left, fillRect.top), D2D1::Point2F(fillRect.left, fillRect.bottom)),
                sc.Get(), &lb))) {
            rt->FillRoundedRectangle(D2D1::RoundedRect(fillRect, r, r), lb.Get());
        }
    }

    // Top specular glass highlight strip inside capsule
    D2D1_RECT_F specRect = D2D1::RectF(fillRect.left + 1.0f, fillRect.top + 0.6f, fillRect.right - 1.0f, fillRect.top + h * 0.45f);
    if (specRect.right > specRect.left) {
        fillRounded(rt, specRect, r * 0.5f, theme::rgba(1.0f, 1.0f, 1.0f, 0.28f));
    }

    // Animated travelling luminous sheen wave across active bar
    if (sheenPhase >= 0.0f && sheenPhase <= 1.0f && fillW > 12.0f) {
        rt->PushAxisAlignedClip(fillRect, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
        float sx = fillRect.left - 30.0f + (fillW + 60.0f) * sheenPhase;
        const D2D1_GRADIENT_STOP shStops[3] = {
            {0.0f, theme::rgba(1, 1, 1, 0.0f)},
            {0.5f, theme::rgba(1, 1, 1, 0.55f)},
            {1.0f, theme::rgba(1, 1, 1, 0.0f)},
        };
        ComPtr<ID2D1GradientStopCollection> shSc;
        if (SUCCEEDED(rt->CreateGradientStopCollection(shStops, 3, &shSc))) {
            ComPtr<ID2D1LinearGradientBrush> shLb;
            if (SUCCEEDED(rt->CreateLinearGradientBrush(
                    D2D1::LinearGradientBrushProperties(D2D1::Point2F(sx - 24.0f, fillRect.top), D2D1::Point2F(sx + 24.0f, fillRect.bottom)),
                    shSc.Get(), &shLb))) {
                rt->FillRectangle(D2D1::RectF(sx - 24.0f, fillRect.top, sx + 24.0f, fillRect.bottom), shLb.Get());
            }
        }
        rt->PopAxisAlignedClip();
    }

    strokeRounded(rt, fillRect, r, theme::rgba(1.0f, 1.0f, 1.0f, 0.24f), 0.6f);
}

void drawMeterRow(
    ID2D1RenderTarget* rt,
    IDWriteFactory* dw,
    float x, float y, float w,
    const std::string& title,
    const std::string& detail,
    double percent,
    D2D1_COLOR_F baseAccent,
    float sheenPhase) {
    TextStyle titleSt;
    titleSt.size = 12.5f;
    titleSt.weight = DWRITE_FONT_WEIGHT_SEMI_BOLD;
    drawText(rt, dw, title, D2D1::RectF(x, y, x + w * 0.52f, y + 17.0f), theme::kTextPrimary, titleSt);

    TextStyle detSt;
    detSt.size = 11.0f;
    detSt.align = DWRITE_TEXT_ALIGNMENT_TRAILING;
    detSt.tabularDigits = true;
    drawText(rt, dw, detail, D2D1::RectF(x + w * 0.36f, y + 0.5f, x + w, y + 17.0f), theme::kTextSecondary, detSt);

    D2D1_COLOR_F tint = theme::meterTint(percent, baseAccent);
    drawLiquidMeterBar(rt, D2D1::RectF(x, y + 20.0f, x + w, y + 28.0f), percent, tint, sheenPhase);
}

void drawMetricPill(
    ID2D1RenderTarget* rt,
    IDWriteFactory* dw,
    D2D1_RECT_F rect,
    const std::string& label,
    const std::string& value,
    D2D1_COLOR_F valueColor,
    float highlightPulse = 0.0f) {
    fillRounded(rt, rect, 9.0f, theme::rgba(1.0f, 1.0f, 1.0f, 0.052f + highlightPulse * 0.08f));
    strokeRounded(rt, rect, 9.0f,
                  highlightPulse > 0.05f
                      ? theme::rgba(valueColor.r, valueColor.g, valueColor.b, 0.35f + highlightPulse * 0.45f)
                      : theme::rgba(1.0f, 1.0f, 1.0f, 0.085f),
                  0.8f);

    TextStyle lblSt;
    lblSt.size = 10.2f;
    drawText(rt, dw, label, D2D1::RectF(rect.left + 9.0f, rect.top + 5.0f, rect.right - 7.0f, rect.top + 18.0f), theme::kTextSecondary, lblSt);

    TextStyle valSt;
    valSt.size = 13.0f;
    valSt.weight = DWRITE_FONT_WEIGHT_SEMI_BOLD;
    valSt.tabularDigits = true;
    drawText(rt, dw, value, D2D1::RectF(rect.left + 9.0f, rect.top + 19.0f, rect.right - 7.0f, rect.bottom - 5.0f), valueColor, valSt);
}

void drawMiniSparkline(
    ID2D1RenderTarget* rt,
    D2D1_RECT_F rect,
    const std::vector<uint64_t>& values,
    D2D1_COLOR_F accent,
    float pulseBoost = 0.0f) {
    if (values.empty()) return;
    uint64_t maxV = 1;
    for (uint64_t v : values) maxV = std::max(maxV, v);
    size_t n = values.size();
    float totalW = rect.right - rect.left;
    float gap = 2.0f;
    float barW = std::max(2.0f, (totalW - gap * static_cast<float>(n - 1)) / static_cast<float>(n));
    float h = rect.bottom - rect.top;

    for (size_t i = 0; i < n; ++i) {
        float ratio = static_cast<float>(values[i]) / static_cast<float>(maxV);
        float bh = (values[i] == 0) ? 2.0f : std::max(3.5f, h * ratio);
        float bx = rect.left + static_cast<float>(i) * (barW + gap);
        float by = rect.bottom - bh;
        bool isLatest = (i + 1 == n);
        float alpha = (values[i] == 0) ? 0.16f : (0.42f + 0.56f * ratio);
        if (isLatest) alpha = std::min(1.0f, alpha + pulseBoost * 0.45f);
        D2D1_COLOR_F col = isLatest
                               ? theme::rgba(std::min(1.0f, accent.r + 0.15f), std::min(1.0f, accent.g + 0.12f), accent.b, alpha)
                               : theme::rgba(accent.r, accent.g, accent.b, alpha);
        fillRounded(rt, D2D1::RectF(bx, by, bx + barW, rect.bottom), barW * 0.45f, col);
    }
}

void drawTokenCompositionBar(
    ID2D1RenderTarget* rt,
    D2D1_RECT_F rect,
    const AntigravityTokenTotals& t) {
    uint64_t total = t.inputTokens + t.outputTokens + t.thinkingTokens + t.cacheReadTokens;
    float h = rect.bottom - rect.top;
    float r = h * 0.5f;
    fillRounded(rt, rect, r, theme::rgba(1.0f, 1.0f, 1.0f, 0.08f));
    if (total == 0) return;

    struct Seg { uint64_t v; D2D1_COLOR_F c; };
    Seg segs[4] = {
        {t.inputTokens, theme::kTokInput},
        {t.outputTokens, theme::kTokOutput},
        {t.thinkingTokens, theme::kTokThinking},
        {t.cacheReadTokens, theme::kTokCacheRead},
    };
    float w = rect.right - rect.left;
    float x = rect.left;

    rt->PushAxisAlignedClip(rect, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
    for (int i = 0; i < 4; ++i) {
        if (segs[i].v == 0) continue;
        float sw = std::max(3.0f, w * static_cast<float>(segs[i].v) / static_cast<float>(total));
        if (x + sw > rect.right) sw = rect.right - x;
        ComPtr<ID2D1SolidColorBrush> b;
        if (SUCCEEDED(rt->CreateSolidColorBrush(segs[i].c, &b))) {
            rt->FillRectangle(D2D1::RectF(x, rect.top, x + sw - 1.0f, rect.bottom), b.Get());
        }
        x += sw;
    }
    rt->PopAxisAlignedClip();
    strokeRounded(rt, rect, r, theme::rgba(1.0f, 1.0f, 1.0f, 0.14f), 0.6f);
}

void drawGlassPanelSurface(
    ID2D1RenderTarget* rt,
    D2D1_RECT_F cardRect,
    float cornerRadius,
    const UiSnapshot& snap,
    const HudRenderOptions& opt) {
    bool pureFrost = (snap.settings.glassMaterial == GlassMaterial::PureFrostGlass) || opt.screenshotMode;
    float op = std::clamp(snap.settings.glassOpacity, 0.38f, 0.96f);

    // Multi-pass ambient outer drop shadow in PureFrost / Screenshot mode
    if (pureFrost) {
        for (int i = 4; i >= 1; --i) {
            float exp = static_cast<float>(i) * 3.0f;
            float dy = static_cast<float>(i) * 1.4f;
            float a = (0.14f / static_cast<float>(i));
            D2D1_RECT_F sr = D2D1::RectF(cardRect.left - exp, cardRect.top - exp * 0.5f + dy,
                                         cardRect.right + exp, cardRect.bottom + exp + dy);
            fillRounded(rt, sr, cornerRadius + exp * 0.6f, theme::rgba(0.01f, 0.02f, 0.06f, a));
        }
    }

    // Translucent dark Liquid Glass fill (let DWM Acrylic bleed through cleanly when Acrylic/Mica is active!)
    float baseAlpha = pureFrost
                          ? std::clamp(op * 0.94f, 0.50f, 0.96f)
                          : std::clamp(op * 0.64f, 0.22f, 0.80f);
    D2D1_ROUNDED_RECT rr = D2D1::RoundedRect(cardRect, cornerRadius, cornerRadius);

    const D2D1_GRADIENT_STOP bgStops[2] = {
        {0.0f, theme::rgba(0.105f, 0.122f, 0.195f, baseAlpha)},
        {1.0f, theme::rgba(0.062f, 0.072f, 0.122f, std::min(0.96f, baseAlpha + 0.07f))},
    };
    ComPtr<ID2D1GradientStopCollection> sc;
    if (SUCCEEDED(rt->CreateGradientStopCollection(bgStops, 2, &sc))) {
        ComPtr<ID2D1LinearGradientBrush> lb;
        if (SUCCEEDED(rt->CreateLinearGradientBrush(
                D2D1::LinearGradientBrushProperties(D2D1::Point2F(cardRect.left, cardRect.top), D2D1::Point2F(cardRect.right, cardRect.bottom)),
                sc.Get(), &lb))) {
            rt->FillRoundedRectangle(rr, lb.Get());
        }
    }

    // Ambient subtle dual-provider aura blooms inside glass (clipped to rounded card)
    float ambientBreath = (snap.settings.animationQuality == AnimationQuality::FullDynamic)
                              ? (0.5f + 0.5f * std::sin(opt.timeSec * 1.3f))
                              : 0.4f;
    float pulseBoost = opt.pulseIntensity;

    ComPtr<ID2D1RoundedRectangleGeometry> clipGeo;
    ComPtr<ID2D1Factory> fac;
    rt->GetFactory(&fac);
    bool pushedLayer = false;
    if (fac && SUCCEEDED(fac->CreateRoundedRectangleGeometry(rr, &clipGeo))) {
        D2D1_LAYER_PARAMETERS lp = D2D1::LayerParameters(cardRect, clipGeo.Get());
        rt->PushLayer(lp, nullptr);
        pushedLayer = true;
    }

    // Top-left Grok indigo-violet ambient bloom
    {
        float a = 0.075f + 0.03f * ambientBreath;
        D2D1_GRADIENT_STOP gs[2] = {
            {0.0f, theme::rgba(0.42f, 0.48f, 0.98f, a)},
            {1.0f, theme::rgba(0.42f, 0.48f, 0.98f, 0.0f)},
        };
        ComPtr<ID2D1GradientStopCollection> gsc;
        if (SUCCEEDED(rt->CreateGradientStopCollection(gs, 2, &gsc))) {
            ComPtr<ID2D1RadialGradientBrush> rb;
            D2D1_POINT_2F c(cardRect.left + 64.0f, cardRect.top + 18.0f);
            if (SUCCEEDED(rt->CreateRadialGradientBrush(D2D1::RadialGradientBrushProperties(c, {0, 0}, 180.0f, 120.0f), gsc.Get(), &rb))) {
                rt->FillRectangle(cardRect, rb.Get());
            }
        }
    }

    // Bottom-right Antigravity emerald-cyan bloom (flares vividly on live token spike!)
    {
        float a = 0.065f + 0.03f * (1.0f - ambientBreath) + pulseBoost * 0.22f;
        D2D1_GRADIENT_STOP gs[2] = {
            {0.0f, theme::rgba(0.12f, 0.84f, 0.72f, a)},
            {1.0f, theme::rgba(0.12f, 0.84f, 0.72f, 0.0f)},
        };
        ComPtr<ID2D1GradientStopCollection> gsc;
        if (SUCCEEDED(rt->CreateGradientStopCollection(gs, 2, &gsc))) {
            ComPtr<ID2D1RadialGradientBrush> rb;
            D2D1_POINT_2F c(cardRect.right - 56.0f, cardRect.bottom - 24.0f);
            if (SUCCEEDED(rt->CreateRadialGradientBrush(D2D1::RadialGradientBrushProperties(c, {0, 0}, 200.0f, 140.0f), gsc.Get(), &rb))) {
                rt->FillRectangle(cardRect, rb.Get());
            }
        }
    }

    // Top liquid-glass overhead specular reflection arc
    {
        float specH = std::min(76.0f, (cardRect.bottom - cardRect.top) * 0.42f);
        const D2D1_GRADIENT_STOP spStops[2] = {
            {0.0f, theme::rgba(1.0f, 1.0f, 1.0f, 0.135f + opt.hoverIntensity * 0.03f)},
            {1.0f, theme::rgba(1.0f, 1.0f, 1.0f, 0.0f)},
        };
        ComPtr<ID2D1GradientStopCollection> spSc;
        if (SUCCEEDED(rt->CreateGradientStopCollection(spStops, 2, &spSc))) {
            ComPtr<ID2D1LinearGradientBrush> spLb;
            if (SUCCEEDED(rt->CreateLinearGradientBrush(
                    D2D1::LinearGradientBrushProperties(D2D1::Point2F(cardRect.left, cardRect.top), D2D1::Point2F(cardRect.left, cardRect.top + specH)),
                    spSc.Get(), &spLb))) {
                rt->FillRectangle(D2D1::RectF(cardRect.left, cardRect.top, cardRect.right, cardRect.top + specH), spLb.Get());
            }
        }
    }

    // Cursor-tracking Liquid Glass specular sheen spotlight
    if (opt.hoverIntensity > 0.02f && snap.settings.animationQuality != AnimationQuality::Eco &&
        opt.mouseDip.x > -500.0f) {
        const D2D1_GRADIENT_STOP mStops[2] = {
            {0.0f, theme::rgba(0.88f, 0.94f, 1.0f, 0.10f * opt.hoverIntensity)},
            {1.0f, theme::rgba(0.88f, 0.94f, 1.0f, 0.0f)},
        };
        ComPtr<ID2D1GradientStopCollection> mSc;
        if (SUCCEEDED(rt->CreateGradientStopCollection(mStops, 2, &mSc))) {
            ComPtr<ID2D1RadialGradientBrush> mRb;
            if (SUCCEEDED(rt->CreateRadialGradientBrush(
                    D2D1::RadialGradientBrushProperties(opt.mouseDip, {0, 0}, 150.0f, 150.0f), mSc.Get(), &mRb))) {
                rt->FillRectangle(cardRect, mRb.Get());
            }
        }
    }

    // Token pulse traveling wave across the entire glass surface
    if (pulseBoost > 0.01f) {
        float waveX = cardRect.left + (cardRect.right - cardRect.left) * (1.0f - pulseBoost);
        const D2D1_GRADIENT_STOP wStops[3] = {
            {0.0f, theme::rgba(0.16f, 0.88f, 0.72f, 0.0f)},
            {0.5f, theme::rgba(0.16f, 0.88f, 0.72f, 0.22f * pulseBoost)},
            {1.0f, theme::rgba(0.16f, 0.88f, 0.72f, 0.0f)},
        };
        ComPtr<ID2D1GradientStopCollection> wSc;
        if (SUCCEEDED(rt->CreateGradientStopCollection(wStops, 3, &wSc))) {
            ComPtr<ID2D1LinearGradientBrush> wLb;
            if (SUCCEEDED(rt->CreateLinearGradientBrush(
                    D2D1::LinearGradientBrushProperties(D2D1::Point2F(waveX - 60.0f, cardRect.top), D2D1::Point2F(waveX + 60.0f, cardRect.bottom)),
                    wSc.Get(), &wLb))) {
                rt->FillRectangle(cardRect, wLb.Get());
            }
        }
    }

    if (pushedLayer) {
        rt->PopLayer();
    }

    // Crisp outer glass specular rim + subtle inner bezel
    D2D1_COLOR_F rimCol = pulseBoost > 0.05f
                              ? theme::lerpColor(theme::rgba(1, 1, 1, 0.21f), theme::kGeminiEmerald, pulseBoost * 0.65f)
                              : theme::rgba(1.0f, 1.0f, 1.0f, 0.18f + opt.hoverIntensity * 0.08f);
    strokeRounded(rt, cardRect, cornerRadius, rimCol, 1.0f);
    D2D1_RECT_F innerRim = D2D1::RectF(cardRect.left + 1.0f, cardRect.top + 1.0f, cardRect.right - 1.0f, cardRect.bottom - 1.0f);
    strokeRounded(rt, innerRim, std::max(1.0f, cornerRadius - 1.0f), theme::rgba(0.0f, 0.0f, 0.0f, 0.22f), 1.0f);
}

std::string poolDetailText(std::optional<double> cents, std::optional<double> percent) {
    std::string out;
    if (cents && *cents > 0.0) {
        out += "已用 " + Formatting::cents(*cents);
    }
    if (percent) {
        if (!out.empty()) out += " · ";
        out += Formatting::percent1(*percent);
    }
    return out.empty() ? "—" : out;
}

std::string bucketDetailText(const AntigravityQuotaBucket& b) {
    if (!b.usageKnown()) return "不可用";
    std::string out = "已用 " + Formatting::percent1(b.usedPercent());
    if (auto cd = b.countdownText()) {
        out += " · " + *cd + "重置";
    } else if (b.usedPercent() < 0.05) {
        out += " · 满额";
    }
    return out;
}

std::string shortGroupPrefix(const std::string& displayTitle) {
    if (displayTitle == "Gemini Models") return "Gemini";
    return displayTitle;
}

float measureCursorCardHeight(const UiSnapshot& snap, bool detailed) {
    float h = 11.0f + 22.0f + 8.0f + 11.0f; // padding + header + spacing
    if (snap.cursorPhase.isLoading() && !snap.cursor) {
        return h + 38.0f;
    }
    if (snap.cursorPhase.isFailed() && !snap.cursor) {
        return h + 74.0f;
    }
    if (!snap.cursor) {
        return h + 26.0f;
    }
    // Two meter rows (Cursor Models + Other Models)
    h += 28.0f + 9.0f + 28.0f + 9.0f;
    if (detailed && snap.cursor->breakdown && snap.cursor->breakdown->totalTokens() > 0) {
        h += 44.0f + 9.0f;
    }
    if (snap.cursor->breakdown && !snap.cursor->breakdown->topModels.empty()) {
        size_t count = std::min<size_t>(snap.cursor->breakdown->topModels.size(), detailed ? 5 : 2);
        h += 16.0f + static_cast<float>(count) * 18.0f + 8.0f;
    }
    // Billing cycle row
    h += 18.0f;
    if (snap.cursor->usage.spendLimitUsage) {
        const auto& sl = *snap.cursor->usage.spendLimitUsage;
        int lines = 0;
        if (sl.pooledLimit && *sl.pooledLimit > 0) ++lines;
        if (sl.individualLimit && *sl.individualLimit > 0) ++lines;
        if (lines > 0) h += 6.0f + static_cast<float>(lines) * 16.0f;
    }
    return h;
}

float measureAntigravityCardHeight(const UiSnapshot& snap, bool detailed) {
    bool showCompactTop = detailed || (!snap.codex && !snap.resolvedCodexAuthPath);
    float h = 11.0f + 22.0f + 9.0f + 11.0f;
    if (snap.antigravityPhase.isLoading() && !snap.agQuota) {
        h += 38.0f;
    } else if (snap.antigravityPhase.isFailed() && !snap.agQuota) {
        h += 74.0f;
    } else if (snap.agQuota) {
        bool allUntouched = true;
        for (const auto& g : snap.agQuota->groups) {
            if (!g.isUntouched()) { allUntouched = false; break; }
        }
        for (size_t gi = 0; gi < snap.agQuota->groups.size(); ++gi) {
            const auto& g = snap.agQuota->groups[gi];
            if (gi > 0) h += 8.0f;
            if (!detailed && !allUntouched && g.isUntouched()) {
                h += 25.0f;
            } else {
                if (detailed) h += 18.0f;
                h += static_cast<float>(g.buckets.size()) * 28.0f +
                     std::max<float>(0.0f, static_cast<float>(g.buckets.size()) - 1.0f) * 7.0f;
            }
        }
    } else {
        h += 24.0f;
    }

    if (snap.agHistory && snap.agHistory->hasAnyData()) {
        h += 12.0f; // divider + gap
        h += 17.0f + 7.0f; // header row ("本地 Token 消耗")
        h += 44.0f + 8.0f; // 3-col Today / 7d / All-time pills
        h += 7.0f + (showCompactTop ? 8.0f : 2.0f);  // stacked token composition bar
        if (detailed) {
            h += 16.0f + 44.0f + 8.0f; // 4-col breakdown
            h += 32.0f + 8.0f;         // 12h activity sparkline bar card
        }
        bool inc = snap.settings.includeCliTokens;
        const auto& top = snap.agHistory->topModels7Days(inc).empty()
                              ? snap.agHistory->topModelsAllTime(inc)
                              : snap.agHistory->topModels7Days(inc);
        if (showCompactTop && !top.empty()) {
            size_t count = std::min<size_t>(top.size(), detailed ? 5 : 2);
            h += 16.0f + static_cast<float>(count) * 18.0f + 2.0f;
        }
    }
    return h;
}

bool shouldShowCodexInOverview(const UiSnapshot& snap) {
    return snap.codex.has_value() || snap.codexPhase.isLoading() ||
           snap.resolvedCodexAuthPath.has_value() ||
           (snap.codexHistory && snap.codexHistory->hasAnyData());
}

D2D1_COLOR_F gptRemainingColor(double remainingPct) {
    if (remainingPct <= 15.0) return theme::kDangerRed;
    if (remainingPct <= 40.0) return theme::kWarnAmber;
    return theme::kGptMint;
}

std::string gptWindowDetailText(const CodexQuotaWindow& w, double animUsed) {
    double rem = Formatting::clampPercent(100.0 - animUsed);
    std::string out = "余 " + Formatting::percent0(rem) + " · 已用 " + Formatting::percent0(animUsed);
    if (auto cd = w.countdownText()) {
        out += " · " + *cd + "重置";
    }
    return out;
}

std::string gptCreditsDisplay(const CodexCreditsInfo& c) {
    if (c.unlimited) return "无限";
    std::string b = Formatting::trim(c.balance);
    if (b.empty() || b == "0" || b == "0.0" || b == "0.00") return "$0";
    if (b[0] == '$') return b;
    return "$" + b;
}

float measureCodexCardHeight(const UiSnapshot& snap, bool detailed) {
    float h = 11.0f + 22.0f + 9.0f + 11.0f;
    if (snap.codexPhase.isLoading() && !snap.codex) {
        return h + 36.0f;
    }
    if (snap.codexPhase.isFailed() && !snap.codex) {
        return h + 74.0f;
    }
    if (snap.codex) {
        const auto& g = *snap.codex;
        if (detailed) {
            h += 44.0f + 10.0f; // 3-col Hero balance pills
        }
        int winCount = 0;
        if (g.primaryWindow) ++winCount;
        if (g.secondaryWindow) ++winCount;
        if (detailed) {
            if (g.codeReviewWindow) ++winCount;
            winCount += static_cast<int>(g.extraWindows.size());
        }
        if (winCount > 0) {
            h += static_cast<float>(winCount) * 28.0f + static_cast<float>(std::max(0, winCount - 1)) * 8.0f + 8.0f;
        }
        if (detailed && !g.modelAvailability.empty()) {
            h += 22.0f;
        }
        if (g.subscription && g.subscription->hasRenewalDate()) {
            h += 19.0f;
        }
        if (!detailed) {
            // Compact credits / local Codex tokens line
            h += 18.0f;
        }
    } else {
        h += 24.0f;
    }

    if (detailed && snap.codexHistory && snap.codexHistory->hasAnyData()) {
        h += 12.0f; // divider
        h += 17.0f + 7.0f; // section header
        h += 44.0f + 8.0f; // 3-col Today / 7d / All-time pills
        const auto& top = !snap.codexHistory->topModels7Days.empty()
                              ? snap.codexHistory->topModels7Days
                              : snap.codexHistory->topModelsAllTime;
        if (!top.empty()) {
            size_t count = std::min<size_t>(top.size(), 5);
            h += 16.0f + static_cast<float>(count) * 18.0f + 2.0f;
        }
    }
    return h;
}

constexpr float kUsageSummaryCardHeight = 144.0f;

float measureExpandedContentHeight(const UiSnapshot& snap) {
    switch (snap.activeTab) {
        case PanelTab::Overview: {
            float ch = kUsageSummaryCardHeight + 9.0f + measureCursorCardHeight(snap, false) + 9.0f + measureAntigravityCardHeight(snap, false);
            if (shouldShowCodexInOverview(snap)) {
                ch += 9.0f + measureCodexCardHeight(snap, false);
            }
            return ch;
        }
        case PanelTab::Cursor:
            return measureCursorCardHeight(snap, true);
        case PanelTab::Antigravity:
            return measureAntigravityCardHeight(snap, true);
        case PanelTab::Gpt:
            return measureCodexCardHeight(snap, true);
    }
    return 240.0f;
}

} // namespace

D2D1_SIZE_F FloatingHudWindow::measureDesiredDipSize(const UiSnapshot& snap, bool expanded) {
    float margin = (snap.settings.glassMaterial == GlassMaterial::PureFrostGlass) ? kPureFrostMargin : 0.0f;
    if (!expanded) {
        bool hasGpt = shouldShowCodexInOverview(snap);
        float w = 354.0f;
        switch (snap.settings.displayMode) {
            case HudDisplayMode::Both:
                if (!hasGpt) {
                    w = 354.0f;
                } else {
                    // Fixed token slot so the value sits next to the chevron.
                    // 44 icon + 54 Grok + 76 Gemini + 66 GPT + 36 separators + slot + 42 chevron gutter.
                    float tokenSlot = 64.0f;
                    if (snap.settings.clickThrough) tokenSlot += 16.0f;
                    if (snap.agHistory && snap.agHistory->today(snap.settings.includeCliTokens).totalTokens() > 0 &&
                        !snap.agHistory->hourly12(snap.settings.includeCliTokens).empty()) {
                        tokenSlot += 40.0f;
                    }
                    w = 318.0f + tokenSlot;
                }
                break;
            case HudDisplayMode::CursorOnly: w = 256.0f; break;
            case HudDisplayMode::AntigravityOnly: w = 266.0f; break;
            case HudDisplayMode::GptOnly: w = 276.0f; break;
            case HudDisplayMode::TokensOnly: w = 236.0f; break;
        }
        return D2D1::SizeF(w + margin * 2.0f, 54.0f + margin * 2.0f);
    }

    float h = 15.0f; // top padding
    h += 36.0f;      // header
    h += 10.0f + 30.0f + 12.0f; // tab bar + divider
    h += measureExpandedContentHeight(snap);
    h += 12.0f + 30.0f + 14.0f; // divider + footer + bottom padding
    h = std::clamp(h, 240.0f, 860.0f);
    return D2D1::SizeF(kExpandedCardWidth + margin * 2.0f, h + margin * 2.0f);
}

void FloatingHudWindow::renderScene(
    ID2D1RenderTarget* rt,
    ID2D1Factory* d2dFactory,
    IDWriteFactory* dw,
    const UiSnapshot& snap,
    D2D1_SIZE_F dipSize,
    const HudRenderOptions& opt,
    std::vector<HitZone>* outHitZones) {
    if (outHitZones) outHitZones->clear();
    int nextHitId = 1;
    auto addHit = [&](HitZone::Kind kind, D2D1_RECT_F rect) -> bool {
        int id = nextHitId++;
        if (outHitZones) outHitZones->push_back({kind, rect, id});
        return opt.hoveredHitId == id;
    };

    bool pureFrost = (snap.settings.glassMaterial == GlassMaterial::PureFrostGlass) || opt.screenshotMode;
    float margin = pureFrost ? kPureFrostMargin : 0.0f;
    D2D1_RECT_F cardRect = D2D1::RectF(margin, margin, dipSize.width - margin, dipSize.height - margin);
    float cardH = cardRect.bottom - cardRect.top;

    // ==================== COMPACT FLOATING PILL MODE ====================
    if (!opt.expanded) {
        float pillRadius = pureFrost ? (cardH * 0.5f) : 9.0f;
        drawGlassPanelSurface(rt, cardRect, pillRadius, snap, opt);

        float x = cardRect.left + 11.0f;
        float cy = (cardRect.top + cardRect.bottom) * 0.5f;
        // Shift text baseline slightly upward so bottom progress bars have generous breathing room above the lower rim
        float ty = cy - 2.0f;

        // Animated GG icon
        BrandIcon::drawGGIcon(
            rt, d2dFactory,
            D2D1::RectF(x, cy - 13.0f, x + 26.0f, cy + 13.0f),
            opt.sparkleAngleDeg,
            opt.pulseIntensity);
        x += 33.0f;

        // Right expand button
        D2D1_RECT_F expandRect = D2D1::RectF(cardRect.right - 34.0f, cy - 12.0f, cardRect.right - 10.0f, cy + 12.0f);
        bool hovExpand = addHit(HitZone::Kind::ExpandToggle, expandRect);
        fillRounded(rt, expandRect, 8.0f, theme::rgba(1, 1, 1, hovExpand ? 0.14f : 0.055f));
        strokeRounded(rt, expandRect, 8.0f, theme::rgba(1, 1, 1, hovExpand ? 0.24f : 0.09f), 0.75f);
        drawGlyphChevron(rt, d2dFactory, D2D1::Point2F((expandRect.left + expandRect.right) * 0.5f, cy), 4.0f, false,
                         hovExpand ? theme::kTextPrimary : theme::kTextSecondary);

        float rightLimit = expandRect.left - 8.0f;

        auto drawSep = [&](float sx) {
            ComPtr<ID2D1SolidColorBrush> sb;
            if (SUCCEEDED(rt->CreateSolidColorBrush(theme::rgba(1, 1, 1, 0.12f), &sb))) {
                rt->DrawLine(D2D1::Point2F(sx, cy - 12.0f), D2D1::Point2F(sx, cy + 12.0f), sb.Get(), 1.0f);
            }
        };

        auto drawSegment = [&](float sx, float segW, const std::string& label, const std::string& value,
                               double pct, D2D1_COLOR_F accent, bool showBar) {
            // Dot
            ComPtr<ID2D1SolidColorBrush> db;
            if (SUCCEEDED(rt->CreateSolidColorBrush(accent, &db))) {
                rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(sx + 3.5f, ty - 7.5f), 2.8f, 2.8f), db.Get());
            }
            TextStyle lSt;
            lSt.size = 9.8f;
            lSt.weight = DWRITE_FONT_WEIGHT_SEMI_BOLD;
            drawText(rt, dw, label, D2D1::RectF(sx + 9.0f, ty - 15.0f, sx + segW, ty - 2.0f), theme::kTextSecondary, lSt);

            TextStyle vSt;
            vSt.size = 12.0f;
            vSt.weight = DWRITE_FONT_WEIGHT_SEMI_BOLD;
            vSt.tabularDigits = true;
            drawText(rt, dw, value, D2D1::RectF(sx + 1.0f, ty - 1.5f, sx + segW, ty + 13.0f), theme::kTextPrimary, vSt);

            if (showBar) {
                D2D1_RECT_F barR = D2D1::RectF(sx + 1.0f, cardRect.bottom - 10.6f, sx + segW - 2.0f, cardRect.bottom - 8.0f);
                drawLiquidMeterBar(rt, barR, pct, theme::meterTint(pct, accent), opt.sheenPhase);
            }
        };

        bool showC = (snap.settings.displayMode == HudDisplayMode::Both || snap.settings.displayMode == HudDisplayMode::CursorOnly);
        bool showA = (snap.settings.displayMode == HudDisplayMode::Both || snap.settings.displayMode == HudDisplayMode::AntigravityOnly);
        bool showG = (snap.settings.displayMode == HudDisplayMode::GptOnly) ||
                     (snap.settings.displayMode == HudDisplayMode::Both && shouldShowCodexInOverview(snap));
        const AgentOrder pillOrder = normalizedAgentOrder(snap.settings.agentOrder);

        auto drawAgentSegment = [&](AgentId id) {
            if (id == AgentId::Grok && showC) {
                // Collapsed floating pill: strictly first-party Grok pool only (never third-party Other Models)
                std::string cVal = snap.cursor
                                       ? Formatting::percent0(opt.animCursorAuto)
                                       : (snap.cursorPhase.isLoading() ? "…" : "--");
                float segW = (snap.settings.displayMode == HudDisplayMode::Both) ? (showG ? 54.0f : 62.0f) : 78.0f;
                drawSegment(x, segW, "Grok", cVal, opt.animCursorAuto, theme::kCursorBlue, snap.cursor.has_value());
                x += segW + 5.0f;
                drawSep(x);
                x += 7.0f;
            } else if (id == AgentId::Gemini && showA) {
                // Collapsed floating pill: strictly first-party Gemini 5h/weekly only (never Claude/Opus)
                bool hasGemini = snap.agQuota && (snap.agQuota->geminiFiveHourUsed() || snap.agQuota->geminiWeeklyUsed());
                std::string aVal;
                if (hasGemini) {
                    aVal = Formatting::percent0(opt.animAg5h) + "/" + Formatting::percent0(opt.animAgWeekly);
                } else {
                    aVal = snap.antigravityPhase.isLoading() ? "…" : "--";
                }
                double aMax = std::max(opt.animAg5h, opt.animAgWeekly);
                float segW = (snap.settings.displayMode == HudDisplayMode::Both) ? (showG ? 76.0f : 78.0f) : 88.0f;
                drawSegment(x, segW, "Gemini 5h/周", aVal, aMax, theme::kGeminiEmerald, hasGemini);
                x += segW + 5.0f;
                drawSep(x);
                x += 7.0f;
            } else if (id == AgentId::Gpt && showG) {
                double gRem = Formatting::clampPercent(100.0 - opt.animGptUsed);
                std::string gVal;
                if (snap.codex && snap.codex->primaryWindow) {
                    if (snap.codex->secondaryWindow) {
                        double sRem = Formatting::clampPercent(100.0 - opt.animGptSecondaryUsed);
                        gVal = "余" + Formatting::percent0(gRem) + "/" + Formatting::percent0(sRem);
                    } else {
                        gVal = "余" + Formatting::percent0(gRem);
                    }
                } else {
                    gVal = snap.codexPhase.isLoading() ? "…" : "--";
                }
                D2D1_COLOR_F gDot = snap.codex ? gptRemainingColor(gRem) : theme::kGptGold;
                float segW = (snap.settings.displayMode == HudDisplayMode::GptOnly) ? 88.0f : 66.0f;
                drawSegment(x, segW, "GPT 余额", gVal, opt.animGptUsed, gDot, snap.codex.has_value());
                x += segW + 5.0f;
                drawSep(x);
                x += 7.0f;
            }
        };
        for (AgentId id : pillOrder.ids) {
            drawAgentSegment(id);
        }

        // Token consumption telemetry + mini sparkline!
        float tokW = std::max(58.0f, rightLimit - x);
        bool gptTokMode = (snap.settings.displayMode == HudDisplayMode::GptOnly);
        auto mode = snap.settings.displayMode;
        bool countAg = countAntigravityToday(mode);
        bool countGpt = countGptToday(mode);
        bool countGrok = countGrokToday(mode);
        uint64_t agToday = static_cast<uint64_t>(std::max<int64_t>(0LL, std::llround(opt.animTodayTokens)));
        uint64_t gptToday = static_cast<uint64_t>(std::max<int64_t>(0LL, std::llround(opt.animGptTodayTokens)));
        uint64_t grokToday = static_cast<uint64_t>(std::max<int64_t>(0LL, std::llround(opt.animGrokTodayTokens)));
        uint64_t todayTok = (countAg ? agToday : 0) + (countGpt ? gptToday : 0) + (countGrok ? grokToday : 0);
        std::string tokStr = Formatting::tokens(todayTok);

        bool hasSpark = countAg && agToday > 0 && snap.agHistory &&
                        !snap.agHistory->hourly12(snap.settings.includeCliTokens).empty() && tokW >= 96.0f;
        float textAreaW = hasSpark ? (tokW - 38.0f) : tokW;

        // Live pulsing indicator dot next to "Token" (smoothly cross-fades to "+delta" pill during token spike!)
        bool showDelta = (!gptTokMode && opt.deltaToastAlpha > 0.05f && opt.activeDeltaTokens > 0);
        float labelFade = showDelta ? std::max(0.0f, 1.0f - opt.deltaToastAlpha * 1.6f) : 1.0f;

        if (labelFade > 0.02f) {
            float liveDotAlpha = (0.72f + 0.28f * std::sin(opt.timeSec * 3.0f)) * labelFade;
            D2D1_COLOR_F dotC = gptTokMode ? theme::kGptMint : theme::rgba(0.16f, 0.88f, 0.70f, 1.0f);
            ComPtr<ID2D1SolidColorBrush> liveB;
            if (SUCCEEDED(rt->CreateSolidColorBrush(theme::rgba(dotC.r, dotC.g, dotC.b, liveDotAlpha), &liveB))) {
                rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(x + 3.5f, ty - 7.5f), 2.8f, 2.8f), liveB.Get());
            }
            TextStyle lSt;
            lSt.size = 9.8f;
            lSt.weight = DWRITE_FONT_WEIGHT_SEMI_BOLD;
            std::string tokLabel = gptTokMode
                                       ? (snap.settings.clickThrough ? "GPT 今日 🔒" : "GPT 今日")
                                       : (snap.settings.clickThrough ? "今日 Token 🔒" : "今日 Token");
            drawText(rt, dw, tokLabel, D2D1::RectF(x + 9.0f, ty - 15.0f, x + textAreaW + 4.0f, ty - 2.0f),
                     theme::rgba(theme::kTextSecondary.r, theme::kTextSecondary.g, theme::kTextSecondary.b, theme::kTextSecondary.a * labelFade), lSt);
        }

        if (showDelta) {
            std::string deltaStr = Formatting::tokensDelta(opt.activeDeltaTokens);
            float badgeW = std::min(textAreaW - 2.0f, 56.0f);
            D2D1_RECT_F badgeR = D2D1::RectF(x, ty - 15.0f, x + badgeW, ty - 1.5f);
            fillRounded(rt, badgeR, 6.5f, theme::rgba(0.12f, 0.84f, 0.64f, 0.92f * opt.deltaToastAlpha));
            TextStyle dSt;
            dSt.size = 9.4f;
            dSt.weight = DWRITE_FONT_WEIGHT_BOLD;
            dSt.align = DWRITE_TEXT_ALIGNMENT_CENTER;
            dSt.tabularDigits = true;
            drawText(rt, dw, deltaStr, badgeR, theme::rgba(0.02f, 0.14f, 0.10f, opt.deltaToastAlpha), dSt);
        }

        TextStyle vSt;
        vSt.size = 13.0f;
        vSt.weight = DWRITE_FONT_WEIGHT_BOLD;
        vSt.tabularDigits = true;
        D2D1_COLOR_F tokColor = (todayTok > 0) ? theme::kGeminiEmerald : theme::kTextSecondary;
        drawText(rt, dw, tokStr, D2D1::RectF(x + 1.0f, ty - 1.0f, x + textAreaW, ty + 14.0f), tokColor, vSt);

        if (hasSpark) {
            const auto& full12 = snap.agHistory->hourly12(snap.settings.includeCliTokens);
            std::vector<uint64_t> last6(full12.size() >= 6 ? full12.end() - 6 : full12.begin(), full12.end());
            drawMiniSparkline(rt, D2D1::RectF(x + textAreaW + 4.0f, cy - 9.0f, rightLimit - 2.0f, cy + 10.0f),
                              last6, theme::kGeminiCyan, opt.pulseIntensity);
        }
        return;
    }

    // ==================== EXPANDED LIQUID GLASS PANEL MODE ====================
    float panelRadius = pureFrost ? 22.0f : 9.0f;
    drawGlassPanelSurface(rt, cardRect, panelRadius, snap, opt);

    float pad = 15.0f;
    float cx0 = cardRect.left + pad;
    float cx1 = cardRect.right - pad;
    float contentW = cx1 - cx0;
    float y = cardRect.top + pad;

    // ---- 1) HEADER ----
    BrandIcon::drawGGIcon(
        rt, d2dFactory,
        D2D1::RectF(cx0, y + 2.0f, cx0 + 32.0f, y + 34.0f),
        opt.sparkleAngleDeg,
        opt.pulseIntensity);

    TextStyle hTitleSt;
    hTitleSt.size = 15.0f;
    hTitleSt.weight = DWRITE_FONT_WEIGHT_BOLD;
    drawText(rt, dw, "GGUsage", D2D1::RectF(cx0 + 40.0f, y, cx0 + 114.0f, y + 20.0f), theme::kTextPrimary, hTitleSt);

    // "Cursor · AG · GPT" capsule badge
    D2D1_RECT_F tagR = D2D1::RectF(cx0 + 112.0f, y + 2.5f, cx0 + 268.0f, y + 18.5f);
    fillRounded(rt, tagR, 8.0f, theme::rgba(1, 1, 1, 0.085f));
    TextStyle tagSt;
    tagSt.size = 10.0f;
    tagSt.weight = DWRITE_FONT_WEIGHT_MEDIUM;
    tagSt.align = DWRITE_TEXT_ALIGNMENT_CENTER;
    drawText(rt, dw, agentOrderJoined(snap.settings.agentOrder), tagR, theme::kTextSecondary, tagSt);

    TextStyle subSt;
    subSt.size = 10.8f;
    drawText(rt, dw, snap.headerSubtitle(), D2D1::RectF(cx0 + 40.0f, y + 20.0f, cx1 - 84.0f, y + 36.0f), theme::kTextSecondary, subSt);

    // Right header icon buttons: [Pin] [Collapse] [Hide]
    float btnSz = 24.0f;
    float btnGap = 5.0f;
    D2D1_RECT_F closeBtn = D2D1::RectF(cx1 - btnSz, y + 5.0f, cx1, y + 5.0f + btnSz);
    D2D1_RECT_F collapseBtn = D2D1::RectF(closeBtn.left - btnGap - btnSz, y + 5.0f, closeBtn.left - btnGap, y + 5.0f + btnSz);
    D2D1_RECT_F pinBtn = D2D1::RectF(collapseBtn.left - btnGap - btnSz, y + 5.0f, collapseBtn.left - btnGap, y + 5.0f + btnSz);

    bool hovPin = addHit(HitZone::Kind::PinToggle, pinBtn);
    fillRounded(rt, pinBtn, 7.0f,
                snap.settings.alwaysOnTop
                    ? theme::rgba(0.16f, 0.78f, 0.88f, hovPin ? 0.28f : 0.18f)
                    : theme::rgba(1, 1, 1, hovPin ? 0.14f : 0.055f));
    strokeRounded(rt, pinBtn, 7.0f,
                  snap.settings.alwaysOnTop ? theme::rgba(0.16f, 0.82f, 0.90f, 0.42f) : theme::rgba(1, 1, 1, 0.09f), 0.75f);
    drawGlyphPin(rt, d2dFactory, D2D1::Point2F((pinBtn.left + pinBtn.right) * 0.5f, (pinBtn.top + pinBtn.bottom) * 0.5f),
                 5.5f, snap.settings.alwaysOnTop, snap.settings.alwaysOnTop ? theme::kGeminiCyan : theme::kTextSecondary);

    bool hovCol = addHit(HitZone::Kind::ExpandToggle, collapseBtn);
    fillRounded(rt, collapseBtn, 7.0f, theme::rgba(1, 1, 1, hovCol ? 0.15f : 0.055f));
    strokeRounded(rt, collapseBtn, 7.0f, theme::rgba(1, 1, 1, hovCol ? 0.24f : 0.09f), 0.75f);
    drawGlyphChevron(rt, d2dFactory, D2D1::Point2F((collapseBtn.left + collapseBtn.right) * 0.5f, (collapseBtn.top + collapseBtn.bottom) * 0.5f),
                     4.0f, true, hovCol ? theme::kTextPrimary : theme::kTextSecondary);

    bool hovClose = addHit(HitZone::Kind::HideToTray, closeBtn);
    fillRounded(rt, closeBtn, 7.0f, hovClose ? theme::rgba(0.95f, 0.30f, 0.36f, 0.32f) : theme::rgba(1, 1, 1, 0.055f));
    strokeRounded(rt, closeBtn, 7.0f, theme::rgba(1, 1, 1, 0.09f), 0.75f);
    drawGlyphClose(rt, d2dFactory, D2D1::Point2F((closeBtn.left + closeBtn.right) * 0.5f, (closeBtn.top + closeBtn.bottom) * 0.5f),
                   3.8f, hovClose ? theme::kTextPrimary : theme::kTextSecondary);

    y += 36.0f + 10.0f;

    // ---- 2) ANIMATED SLIDING 4-TAB BAR (总览 first, then agents in saved order) ----
    D2D1_RECT_F tabBar = D2D1::RectF(cx0, y, cx1, y + 30.0f);
    fillRounded(rt, tabBar, 10.0f, theme::rgba(1, 1, 1, 0.05f));
    strokeRounded(rt, tabBar, 10.0f, theme::rgba(1, 1, 1, 0.075f), 0.75f);

    float tabPad = 3.0f;
    float tabW = (contentW - tabPad * 2.0f) / 4.0f;
    // Animated frosted active indicator pill!
    float pillX = cx0 + tabPad + opt.tabIndicatorPos * tabW;
    D2D1_RECT_F activePill = D2D1::RectF(pillX, y + tabPad, pillX + tabW, y + 30.0f - tabPad);
    fillRounded(rt, activePill, 8.0f, theme::rgba(1, 1, 1, 0.135f));
    strokeRounded(rt, activePill, 8.0f, theme::rgba(1, 1, 1, 0.16f), 0.75f);

    const AgentOrder tabOrder = normalizedAgentOrder(snap.settings.agentOrder);
    auto tabKindForAgent = [](AgentId id) {
        switch (id) {
            case AgentId::Grok: return HitZone::Kind::TabCursor;
            case AgentId::Gemini: return HitZone::Kind::TabAntigravity;
            case AgentId::Gpt: return HitZone::Kind::TabGpt;
        }
        return HitZone::Kind::TabCursor;
    };
    const char* tabNames[4] = {"总览", agentDisplayName(tabOrder.ids[0]), agentDisplayName(tabOrder.ids[1]),
                               agentDisplayName(tabOrder.ids[2])};
    const HitZone::Kind tabKinds[4] = {
        HitZone::Kind::TabOverview, tabKindForAgent(tabOrder.ids[0]),
        tabKindForAgent(tabOrder.ids[1]), tabKindForAgent(tabOrder.ids[2])};
    for (int i = 0; i < 4; ++i) {
        D2D1_RECT_F tr = D2D1::RectF(cx0 + tabPad + i * tabW, y + tabPad, cx0 + tabPad + (i + 1) * tabW, y + 30.0f - tabPad);
        bool hov = addHit(tabKinds[i], tr);
        bool sel = (panelTabVisualSlot(snap.activeTab, tabOrder) == i);
        if (hov && !sel) {
            fillRounded(rt, tr, 8.0f, theme::rgba(1, 1, 1, 0.045f));
        }
        TextStyle tSt;
        tSt.size = 11.6f;
        tSt.weight = sel ? DWRITE_FONT_WEIGHT_SEMI_BOLD : DWRITE_FONT_WEIGHT_MEDIUM;
        tSt.align = DWRITE_TEXT_ALIGNMENT_CENTER;
        drawText(rt, dw, tabNames[i], tr, sel ? theme::kTextPrimary : theme::kTextSecondary, tSt);
    }

    y += 30.0f + 6.0f;
    // Hairline divider
    {
        ComPtr<ID2D1SolidColorBrush> db;
        if (SUCCEEDED(rt->CreateSolidColorBrush(theme::rgba(1, 1, 1, 0.08f), &db))) {
            rt->DrawLine(D2D1::Point2F(cx0, y), D2D1::Point2F(cx1, y), db.Get(), 1.0f);
        }
    }
    y += 6.0f;

    // ---- 3) PROVIDER CARDS ----
    auto drawCursorCard = [&](float topY, bool detailed) -> float {
        float ch = measureCursorCardHeight(snap, detailed);
        D2D1_RECT_F r = D2D1::RectF(cx0, topY, cx1, topY + ch);
        fillRounded(rt, r, 14.0f, theme::rgba(1, 1, 1, 0.048f));
        strokeRounded(rt, r, 14.0f, theme::rgba(1, 1, 1, 0.085f), 0.85f);

        float ix = r.left + 12.0f;
        float iw = (r.right - r.left) - 24.0f;
        float iy = r.top + 11.0f;

        BrandIcon::drawCursorBadge(rt, d2dFactory, D2D1::RectF(ix, iy + 1.0f, ix + 18.0f, iy + 19.0f));
        TextStyle hdrSt;
        hdrSt.size = 13.0f;
        hdrSt.weight = DWRITE_FONT_WEIGHT_SEMI_BOLD;
        drawText(rt, dw, "Grok", D2D1::RectF(ix + 25.0f, iy, ix + 145.0f, iy + 20.0f), theme::kTextPrimary, hdrSt);

        if (snap.cursor) {
            TextStyle sSt;
            sSt.size = 10.8f;
            sSt.align = DWRITE_TEXT_ALIGNMENT_TRAILING;
            drawText(rt, dw, snap.cursor->subtitle(), D2D1::RectF(ix + 135.0f, iy + 1.0f, ix + iw, iy + 20.0f), theme::kTextSecondary, sSt);
        }
        iy += 22.0f + 8.0f;

        if (snap.cursorPhase.isLoading() && !snap.cursor) {
            TextStyle st;
            st.size = 11.5f;
            st.align = DWRITE_TEXT_ALIGNMENT_CENTER;
            drawText(rt, dw, "正在拉取 Grok 用量…", D2D1::RectF(ix, iy + 6.0f, ix + iw, iy + 28.0f), theme::kTextSecondary, st);
        } else if (snap.cursorPhase.isFailed() && !snap.cursor) {
            TextStyle warnSt;
            warnSt.size = 11.5f;
            warnSt.weight = DWRITE_FONT_WEIGHT_SEMI_BOLD;
            drawText(rt, dw, "⚠ Grok 加载失败", D2D1::RectF(ix, iy, ix + iw, iy + 16.0f), theme::kWarnAmber, warnSt);
            TextStyle msgSt;
            msgSt.size = 10.5f;
            msgSt.singleLine = false;
            msgSt.vAlign = DWRITE_PARAGRAPH_ALIGNMENT_NEAR;
            drawText(rt, dw, snap.cursorPhase.errorMessage, D2D1::RectF(ix, iy + 18.0f, ix + iw, iy + 48.0f), theme::kTextSecondary, msgSt);
            D2D1_RECT_F retryR = D2D1::RectF(ix, iy + 50.0f, ix + 56.0f, iy + 70.0f);
            bool h1 = addHit(HitZone::Kind::RetryCursor, retryR);
            fillRounded(rt, retryR, 6.0f, theme::rgba(1, 1, 1, h1 ? 0.16f : 0.08f));
            TextStyle bSt; bSt.size = 10.5f; bSt.align = DWRITE_TEXT_ALIGNMENT_CENTER;
            drawText(rt, dw, "重试", retryR, theme::kTextPrimary, bSt);
            D2D1_RECT_F cfgR = D2D1::RectF(ix + 64.0f, iy + 50.0f, ix + 140.0f, iy + 70.0f);
            bool h2 = addHit(HitZone::Kind::Settings, cfgR);
            fillRounded(rt, cfgR, 6.0f, theme::rgba(1, 1, 1, h2 ? 0.16f : 0.08f));
            drawText(rt, dw, "配置 Token", cfgR, theme::kTextPrimary, bSt);
        } else if (snap.cursor) {
            const auto& c = *snap.cursor;
            std::optional<double> cCents = c.breakdown ? std::optional<double>(c.breakdown->cursorCents) : std::nullopt;
            std::optional<double> oCents = c.breakdown ? std::optional<double>(c.breakdown->otherCents) : std::nullopt;

            drawMeterRow(rt, dw, ix, iy, iw, "Grok Models",
                         poolDetailText(cCents, c.autoPercent() ? std::optional<double>(opt.animCursorAuto) : std::nullopt),
                         opt.animCursorAuto, theme::kCursorBlue, opt.sheenPhase);
            iy += 28.0f + 9.0f;

            drawMeterRow(rt, dw, ix, iy, iw, "Other Models",
                         poolDetailText(oCents, c.apiPercent() ? std::optional<double>(opt.animCursorApi) : std::nullopt),
                         opt.animCursorApi, theme::kCursorPurple, opt.sheenPhase);
            iy += 28.0f + 9.0f;

            if (detailed && c.breakdown && c.breakdown->totalTokens() > 0) {
                float pw = (iw - 12.0f) / 3.0f;
                drawMetricPill(rt, dw, D2D1::RectF(ix, iy, ix + pw, iy + 44.0f), "周期输入", Formatting::tokens(c.breakdown->totalInputTokens), theme::kTextPrimary);
                drawMetricPill(rt, dw, D2D1::RectF(ix + pw + 6.0f, iy, ix + pw * 2.0f + 6.0f, iy + 44.0f), "周期输出", Formatting::tokens(c.breakdown->totalOutputTokens), theme::kTextPrimary);
                drawMetricPill(rt, dw, D2D1::RectF(ix + (pw + 6.0f) * 2.0f, iy, ix + iw, iy + 44.0f), "周期花费", Formatting::cents(c.breakdown->totalCents()), theme::kCursorBlue);
                iy += 44.0f + 9.0f;
            }

            if (c.breakdown && !c.breakdown->topModels.empty()) {
                TextStyle shSt;
                shSt.size = 10.5f;
                shSt.weight = DWRITE_FONT_WEIGHT_SEMI_BOLD;
                drawText(rt, dw, "Top 模型（按花费）", D2D1::RectF(ix, iy, ix + iw, iy + 15.0f), theme::kTextSecondary, shSt);
                iy += 16.0f;
                size_t limit = std::min<size_t>(c.breakdown->topModels.size(), detailed ? 5 : 2);
                double maxCents = std::max(1.0, c.breakdown->topModels[0].cents);
                for (size_t i = 0; i < limit; ++i) {
                    const auto& m = c.breakdown->topModels[i];
                    if (detailed && m.cents > 0) {
                        float bw = static_cast<float>(iw * std::clamp(m.cents / maxCents, 0.04, 1.0));
                        fillRounded(rt, D2D1::RectF(ix, iy + 1.0f, ix + bw, iy + 16.0f), 4.0f, theme::rgba(0.42f, 0.54f, 0.98f, 0.11f));
                    }
                    TextStyle mSt; mSt.size = 11.0f; mSt.weight = DWRITE_FONT_WEIGHT_MEDIUM;
                    drawText(rt, dw, m.name, D2D1::RectF(ix + (detailed ? 4.0f : 0.0f), iy, ix + iw - 68.0f, iy + 17.0f), theme::kTextPrimary, mSt);
                    TextStyle vSt; vSt.size = 11.0f; vSt.align = DWRITE_TEXT_ALIGNMENT_TRAILING; vSt.tabularDigits = true;
                    drawText(rt, dw, Formatting::cents(m.cents), D2D1::RectF(ix + iw - 70.0f, iy, ix + iw - (detailed ? 4.0f : 0.0f), iy + 17.0f), theme::kTextSecondary, vSt);
                    iy += 18.0f;
                }
                iy += 8.0f;
            }

            // Billing cycle / renewal row
            std::string cycleStr = Formatting::msDate(c.usage.billingCycleStart) + " → " + Formatting::msDate(c.usage.billingCycleEnd);
            TextStyle cycSt; cycSt.size = 10.8f; cycSt.tabularDigits = true;
            drawText(rt, dw, "◷ " + cycleStr, D2D1::RectF(ix, iy, ix + iw - 96.0f, iy + 17.0f), theme::kTextSecondary, cycSt);
            if (auto d = Formatting::daysUntilMs(c.usage.billingCycleEnd)) {
                TextStyle dSt; dSt.size = 10.8f; dSt.align = DWRITE_TEXT_ALIGNMENT_TRAILING; dSt.tabularDigits = true;
                D2D1_COLOR_F dCol = (*d <= 3) ? theme::kWarnAmber : theme::kTextSecondary;
                drawText(rt, dw, std::to_string(*d) + " 天后续费", D2D1::RectF(ix + iw - 100.0f, iy, ix + iw, iy + 17.0f), dCol, dSt);
            }
            iy += 18.0f;

            if (c.usage.spendLimitUsage) {
                const auto& sl = *c.usage.spendLimitUsage;
                iy += 4.0f;
                TextStyle oSt; oSt.size = 10.5f; oSt.tabularDigits = true;
                if (sl.pooledLimit && *sl.pooledLimit > 0) {
                    drawText(rt, dw, "团队池：" + Formatting::cents(sl.pooledUsed.value_or(0)) + " / " + Formatting::cents(*sl.pooledLimit),
                             D2D1::RectF(ix, iy, ix + iw, iy + 15.0f), theme::kTextSecondary, oSt);
                    iy += 16.0f;
                }
                if (sl.individualLimit && *sl.individualLimit > 0) {
                    drawText(rt, dw, "个人按量：" + Formatting::cents(sl.individualUsed.value_or(0)) + " / " + Formatting::cents(*sl.individualLimit),
                             D2D1::RectF(ix, iy, ix + iw, iy + 15.0f), theme::kTextSecondary, oSt);
                }
            }
        } else {
            TextStyle st; st.size = 11.5f;
            drawText(rt, dw, "暂无 Grok 数据，点击刷新", D2D1::RectF(ix, iy, ix + iw, iy + 20.0f), theme::kTextSecondary, st);
        }
        return ch;
    };

    auto drawAntigravityCard = [&](float topY, bool detailed) -> float {
        float ch = measureAntigravityCardHeight(snap, detailed);
        D2D1_RECT_F r = D2D1::RectF(cx0, topY, cx1, topY + ch);
        fillRounded(rt, r, 14.0f, theme::rgba(1, 1, 1, 0.048f));
        strokeRounded(rt, r, 14.0f, theme::rgba(1, 1, 1, 0.085f), 0.85f);

        float ix = r.left + 12.0f;
        float iw = (r.right - r.left) - 24.0f;
        float iy = r.top + 11.0f;

        BrandIcon::drawAntigravityBadge(rt, d2dFactory, D2D1::RectF(ix, iy + 1.0f, ix + 18.0f, iy + 19.0f), opt.sparkleAngleDeg * 0.5f);
        TextStyle hdrSt;
        hdrSt.size = 13.0f;
        hdrSt.weight = DWRITE_FONT_WEIGHT_SEMI_BOLD;
        drawText(rt, dw, "Antigravity 2.0", D2D1::RectF(ix + 25.0f, iy, ix + 155.0f, iy + 20.0f), theme::kTextPrimary, hdrSt);

        // Right Credits badge + agy version
        float rx = ix + iw;
        if (snap.agQuota && snap.agQuota->cliVersion) {
            std::string verStr = "agy " + *snap.agQuota->cliVersion;
            TextStyle vSt; vSt.size = 10.5f; vSt.align = DWRITE_TEXT_ALIGNMENT_TRAILING;
            drawText(rt, dw, verStr, D2D1::RectF(rx - 66.0f, iy + 1.0f, rx, iy + 20.0f), theme::kTextSecondary, vSt);
            rx -= 68.0f;
        }
        auto credits = snap.agCredits ? snap.agCredits : (snap.agQuota ? snap.agQuota->credits : std::nullopt);
        if (credits) {
            std::string crStr = "Credits " + Formatting::credits(credits->remainingCredits);
            D2D1_RECT_F crR = D2D1::RectF(rx - 64.0f, iy + 1.5f, rx, iy + 18.5f);
            fillRounded(rt, crR, 8.0f, theme::rgba(1, 1, 1, 0.085f));
            TextStyle crSt; crSt.size = 10.0f; crSt.weight = DWRITE_FONT_WEIGHT_MEDIUM; crSt.align = DWRITE_TEXT_ALIGNMENT_CENTER; crSt.tabularDigits = true;
            drawText(rt, dw, crStr, crR, theme::kTextSecondary, crSt);
        }
        iy += 22.0f + 9.0f;

        // Subscription quota section
        if (snap.antigravityPhase.isLoading() && !snap.agQuota) {
            TextStyle st; st.size = 11.5f; st.align = DWRITE_TEXT_ALIGNMENT_CENTER;
            drawText(rt, dw, "正在读取 Antigravity 订阅配额…", D2D1::RectF(ix, iy + 6.0f, ix + iw, iy + 28.0f), theme::kTextSecondary, st);
            iy += 38.0f;
        } else if (snap.antigravityPhase.isFailed() && !snap.agQuota) {
            TextStyle warnSt; warnSt.size = 11.5f; warnSt.weight = DWRITE_FONT_WEIGHT_SEMI_BOLD;
            drawText(rt, dw, "⚠ Antigravity 配额暂不可用", D2D1::RectF(ix, iy, ix + iw, iy + 16.0f), theme::kWarnAmber, warnSt);
            TextStyle msgSt; msgSt.size = 10.5f; msgSt.singleLine = false; msgSt.vAlign = DWRITE_PARAGRAPH_ALIGNMENT_NEAR;
            drawText(rt, dw, snap.antigravityPhase.errorMessage, D2D1::RectF(ix, iy + 18.0f, ix + iw, iy + 48.0f), theme::kTextSecondary, msgSt);
            D2D1_RECT_F retryR = D2D1::RectF(ix, iy + 50.0f, ix + 56.0f, iy + 70.0f);
            bool h1 = addHit(HitZone::Kind::RetryAntigravity, retryR);
            fillRounded(rt, retryR, 6.0f, theme::rgba(1, 1, 1, h1 ? 0.16f : 0.08f));
            TextStyle bSt; bSt.size = 10.5f; bSt.align = DWRITE_TEXT_ALIGNMENT_CENTER;
            drawText(rt, dw, "重试", retryR, theme::kTextPrimary, bSt);
            D2D1_RECT_F cfgR = D2D1::RectF(ix + 64.0f, iy + 50.0f, ix + 150.0f, iy + 70.0f);
            bool h2 = addHit(HitZone::Kind::Settings, cfgR);
            fillRounded(rt, cfgR, 6.0f, theme::rgba(1, 1, 1, h2 ? 0.16f : 0.08f));
            drawText(rt, dw, "设置 agy 路径", cfgR, theme::kTextPrimary, bSt);
            iy += 74.0f;
        } else if (snap.agQuota) {
            bool allUntouched = true;
            for (const auto& g : snap.agQuota->groups) {
                if (!g.isUntouched()) { allUntouched = false; break; }
            }
            for (size_t gi = 0; gi < snap.agQuota->groups.size(); ++gi) {
                const auto& g = snap.agQuota->groups[gi];
                if (gi > 0) iy += 8.0f;
                std::string gl = Formatting::toLower(g.displayTitle);
                bool isPartner = (gl.find("claude") != std::string::npos || gl.find("gpt") != std::string::npos);
                D2D1_COLOR_F accent = isPartner ? theme::kPartnerBlue : theme::kGeminiEmerald;

                if (!detailed && !allUntouched && g.isUntouched()) {
                    D2D1_RECT_F rowR = D2D1::RectF(ix, iy, ix + iw, iy + 25.0f);
                    fillRounded(rt, rowR, 7.0f, theme::rgba(1, 1, 1, 0.036f));
                    TextStyle lSt; lSt.size = 11.2f;
                    drawText(rt, dw, g.displayTitle, D2D1::RectF(ix + 9.0f, iy, ix + 135.0f, iy + 25.0f), theme::kTextSecondary, lSt);
                    TextStyle rSt; rSt.size = 10.6f; rSt.align = DWRITE_TEXT_ALIGNMENT_TRAILING; rSt.tabularDigits = true;
                    drawText(rt, dw, "5h 0% · 周 0%（剩余 100%）", D2D1::RectF(ix + 125.0f, iy, ix + iw - 9.0f, iy + 25.0f), theme::kTextSecondary, rSt);
                    iy += 25.0f;
                } else {
                    if (detailed) {
                        TextStyle gSt; gSt.size = 11.2f; gSt.weight = DWRITE_FONT_WEIGHT_SEMI_BOLD;
                        drawText(rt, dw, g.displayTitle, D2D1::RectF(ix, iy, ix + 118.0f, iy + 16.0f), theme::kTextSecondary, gSt);
                        if (g.modelsSummary) {
                            TextStyle mSt; mSt.size = 10.2f; mSt.align = DWRITE_TEXT_ALIGNMENT_TRAILING;
                            drawText(rt, dw, *g.modelsSummary, D2D1::RectF(ix + 116.0f, iy, ix + iw, iy + 16.0f), theme::kTextMuted, mSt);
                        }
                        iy += 18.0f;
                    }
                    for (size_t bi = 0; bi < g.buckets.size(); ++bi) {
                        const auto& b = g.buckets[bi];
                        if (bi > 0) iy += 7.0f;
                        std::string title = detailed
                                                ? windowShortLabel(b.windowKind)
                                                : (shortGroupPrefix(g.displayTitle) + " · " + windowShortLabel(b.windowKind));
                        double pct = b.usageKnown() ? b.usedPercent() : 0.0;
                        // Use smoothly rolled values strictly for the primary first-party Gemini group
                        const bool isPrimaryGemini = (snap.agQuota->primaryGeminiGroup() == &g);
                        if (isPrimaryGemini && b.windowKind == AntigravityWindowKind::FiveHour) {
                            pct = opt.animAg5h;
                        } else if (isPrimaryGemini && b.windowKind == AntigravityWindowKind::Weekly) {
                            pct = opt.animAgWeekly;
                        }
                        drawMeterRow(rt, dw, ix, iy, iw, title, bucketDetailText(b), pct, accent, opt.sheenPhase);
                        iy += 28.0f;
                    }
                }
            }
        } else {
            TextStyle st; st.size = 11.5f;
            drawText(rt, dw, "暂无 Antigravity 订阅配额数据", D2D1::RectF(ix, iy, ix + iw, iy + 20.0f), theme::kTextSecondary, st);
            iy += 24.0f;
        }

        // Local Token Consumption section
        if (snap.agHistory && snap.agHistory->hasAnyData()) {
            const auto& hist = *snap.agHistory;
            bool incCli = snap.settings.includeCliTokens;
            auto today = hist.today(incCli);
            auto week = hist.last7Days(incCli);
            auto all = hist.allTime(incCli);
            const auto& topModels = hist.topModels7Days(incCli).empty()
                                        ? hist.topModelsAllTime(incCli)
                                        : hist.topModels7Days(incCli);

            iy += 5.0f;
            ComPtr<ID2D1SolidColorBrush> divB;
            if (SUCCEEDED(rt->CreateSolidColorBrush(theme::rgba(1, 1, 1, 0.08f), &divB))) {
                rt->DrawLine(D2D1::Point2F(ix, iy), D2D1::Point2F(ix + iw, iy), divB.Get(), 1.0f);
            }
            iy += 7.0f;

            TextStyle lhSt; lhSt.size = 10.8f; lhSt.weight = DWRITE_FONT_WEIGHT_SEMI_BOLD;
            std::string secTitle = incCli ? "本地 Token 消耗（桌面端 + CLI）" : "桌面端 Token 消耗";
            drawText(rt, dw, secTitle, D2D1::RectF(ix, iy, ix + iw - 90.0f, iy + 16.0f), theme::kTextSecondary, lhSt);

            TextStyle sessSt; sessSt.size = 10.4f; sessSt.align = DWRITE_TEXT_ALIGNMENT_TRAILING;
            std::string sessStr = std::to_string(hist.desktopSessionCount) + " 桌面会话";
            drawText(rt, dw, sessStr, D2D1::RectF(ix + iw - 94.0f, iy, ix + iw, iy + 16.0f), theme::kTextMuted, sessSt);
            iy += 17.0f + 7.0f;

            // 3-column MetricPills (Today / 7d / All-time)
            float pw = (iw - 12.0f) / 3.0f;
            uint64_t rToday = static_cast<uint64_t>(std::max<int64_t>(0LL, std::llround(opt.animTodayTokens)));
            uint64_t rWeek  = static_cast<uint64_t>(std::max<int64_t>(0LL, std::llround(opt.animWeekTokens)));
            uint64_t rAll   = static_cast<uint64_t>(std::max<int64_t>(0LL, std::llround(opt.animAllTokens)));

            drawMetricPill(rt, dw, D2D1::RectF(ix, iy, ix + pw, iy + 44.0f),
                           "今日 Token", Formatting::tokens(rToday),
                           rToday > 0 ? theme::kGeminiEmerald : theme::kTextSecondary,
                           opt.pulseIntensity);
            drawMetricPill(rt, dw, D2D1::RectF(ix + pw + 6.0f, iy, ix + pw * 2.0f + 6.0f, iy + 44.0f),
                           "近 7 天", Formatting::tokens(rWeek), theme::kTextPrimary);
            drawMetricPill(rt, dw, D2D1::RectF(ix + (pw + 6.0f) * 2.0f, iy, ix + iw, iy + 44.0f),
                           "累计 (" + std::to_string(all.turns) + "轮)", Formatting::tokens(rAll), theme::kTextPrimary);
            iy += 44.0f + 8.0f;

            // Stacked token composition bar (Input / Output / Thinking / Cache Read)
            const auto& scopeTotals = (week.turns > 0) ? week : all;
            drawTokenCompositionBar(rt, D2D1::RectF(ix, iy, ix + iw, iy + 6.0f), scopeTotals);
            iy += 7.0f + 8.0f;

            if (detailed) {
                TextStyle dLbl; dLbl.size = 10.6f; dLbl.weight = DWRITE_FONT_WEIGHT_SEMI_BOLD;
                drawText(rt, dw, (week.turns > 0) ? "近 7 天明细" : "累计明细", D2D1::RectF(ix, iy, ix + iw, iy + 15.0f), theme::kTextSecondary, dLbl);
                iy += 16.0f;
                float qw = (iw - 18.0f) / 4.0f;
                drawMetricPill(rt, dw, D2D1::RectF(ix, iy, ix + qw, iy + 44.0f), "新输入", Formatting::tokens(scopeTotals.inputTokens), theme::kTokInput);
                drawMetricPill(rt, dw, D2D1::RectF(ix + (qw + 6.0f) * 1.0f, iy, ix + (qw + 6.0f) * 1.0f + qw, iy + 44.0f), "输出", Formatting::tokens(scopeTotals.outputTokens), theme::kTokOutput);
                drawMetricPill(rt, dw, D2D1::RectF(ix + (qw + 6.0f) * 2.0f, iy, ix + (qw + 6.0f) * 2.0f + qw, iy + 44.0f), "思考", Formatting::tokens(scopeTotals.thinkingTokens), theme::kTokThinking);
                drawMetricPill(rt, dw, D2D1::RectF(ix + (qw + 6.0f) * 3.0f, iy, ix + iw, iy + 44.0f), "缓存读", Formatting::tokens(scopeTotals.cacheReadTokens), theme::kTokCacheRead);
                iy += 44.0f + 8.0f;

                // 12-hour live token activity sparkline card
                D2D1_RECT_F spCard = D2D1::RectF(ix, iy, ix + iw, iy + 32.0f);
                fillRounded(rt, spCard, 8.0f, theme::rgba(1, 1, 1, 0.04f));
                TextStyle spLbl; spLbl.size = 10.0f;
                drawText(rt, dw, "近 12 小时 Token 脉冲", D2D1::RectF(ix + 8.0f, iy + 7.0f, ix + 140.0f, iy + 25.0f), theme::kTextSecondary, spLbl);
                drawMiniSparkline(rt, D2D1::RectF(ix + 148.0f, iy + 6.0f, ix + iw - 8.0f, iy + 26.0f),
                                  hist.hourly12(incCli), theme::kGeminiEmerald, opt.pulseIntensity);
                iy += 32.0f + 8.0f;
            }

            bool showCompactTop = detailed || (!snap.codex && !snap.resolvedCodexAuthPath);
            if (showCompactTop && !topModels.empty()) {
                TextStyle tmSt; tmSt.size = 10.6f; tmSt.weight = DWRITE_FONT_WEIGHT_SEMI_BOLD;
                drawText(rt, dw, "Top 模型（本地 Token）", D2D1::RectF(ix, iy, ix + iw, iy + 15.0f), theme::kTextSecondary, tmSt);
                iy += 16.0f;
                size_t limit = std::min<size_t>(topModels.size(), detailed ? 5 : 2);
                uint64_t maxTok = std::max<uint64_t>(1, topModels[0].totals.totalTokens());
                for (size_t i = 0; i < limit; ++i) {
                    const auto& row = topModels[i];
                    if (detailed) {
                        float bw = static_cast<float>(iw * std::clamp(static_cast<double>(row.totals.totalTokens()) / static_cast<double>(maxTok), 0.04, 1.0));
                        fillRounded(rt, D2D1::RectF(ix, iy + 1.0f, ix + bw, iy + 16.0f), 4.0f, theme::rgba(0.16f, 0.82f, 0.68f, 0.10f));
                    }
                    TextStyle mSt; mSt.size = 11.2f; mSt.weight = DWRITE_FONT_WEIGHT_MEDIUM;
                    drawText(rt, dw, row.model, D2D1::RectF(ix + (detailed ? 4.0f : 0.0f), iy, ix + iw - 104.0f, iy + 17.0f), theme::kTextPrimary, mSt);
                    std::string valStr = Formatting::tokens(row.totals.totalTokens());
                    if (detailed) valStr += "  (" + std::to_string(row.totals.turns) + "轮)";
                    TextStyle vSt; vSt.size = 11.0f; vSt.align = DWRITE_TEXT_ALIGNMENT_TRAILING; vSt.tabularDigits = true;
                    drawText(rt, dw, valStr, D2D1::RectF(ix + iw - 110.0f, iy, ix + iw - (detailed ? 4.0f : 0.0f), iy + 17.0f), theme::kTextSecondary, vSt);
                    iy += 18.0f;
                }
            }
        }
        return ch;
    };

    auto drawCodexCard = [&](float topY, bool detailed) -> float {
        float ch = measureCodexCardHeight(snap, detailed);
        D2D1_RECT_F r = D2D1::RectF(cx0, topY, cx1, topY + ch);
        fillRounded(rt, r, 14.0f, theme::rgba(1, 1, 1, 0.048f));
        strokeRounded(rt, r, 14.0f, theme::rgba(1, 1, 1, 0.085f), 0.85f);

        float ix = r.left + 12.0f;
        float iw = (r.right - r.left) - 24.0f;
        float iy = r.top + 11.0f;

        BrandIcon::drawGptBadge(rt, d2dFactory, D2D1::RectF(ix, iy + 1.0f, ix + 18.0f, iy + 19.0f), opt.sparkleAngleDeg * 0.35f);
        TextStyle hdrSt;
        hdrSt.size = 13.0f;
        hdrSt.weight = DWRITE_FONT_WEIGHT_SEMI_BOLD;
        drawText(rt, dw, "GPT · Codex", D2D1::RectF(ix + 25.0f, iy, ix + 132.0f, iy + 20.0f), theme::kTextPrimary, hdrSt);

        if (snap.codex) {
            const auto& g = *snap.codex;
            float rx = ix + iw;
            // Prominent Remaining Balance capsule pill on the right!
            if (auto rem = g.primaryRemainingPercent()) {
                double animRem = Formatting::clampPercent(100.0 - opt.animGptUsed);
                D2D1_COLOR_F rc = gptRemainingColor(animRem);
                std::string pillStr = "余额 " + Formatting::percent0(animRem);
                D2D1_RECT_F pr = D2D1::RectF(rx - 62.0f, iy + 1.0f, rx, iy + 19.0f);
                fillRounded(rt, pr, 9.0f, theme::rgba(rc.r, rc.g, rc.b, 0.20f));
                strokeRounded(rt, pr, 9.0f, theme::rgba(rc.r, rc.g, rc.b, 0.45f), 0.75f);
                TextStyle pSt;
                pSt.size = 10.2f;
                pSt.weight = DWRITE_FONT_WEIGHT_BOLD;
                pSt.align = DWRITE_TEXT_ALIGNMENT_CENTER;
                pSt.tabularDigits = true;
                drawText(rt, dw, pillStr, pr, rc, pSt);
                rx -= 68.0f;
            }
            TextStyle sSt;
            sSt.size = 10.5f;
            sSt.align = DWRITE_TEXT_ALIGNMENT_TRAILING;
            drawText(rt, dw, g.subtitle(), D2D1::RectF(ix + 112.0f, iy + 1.0f, rx, iy + 20.0f), theme::kTextSecondary, sSt);
        }
        iy += 22.0f + 9.0f;

        if (snap.codexPhase.isLoading() && !snap.codex) {
            TextStyle st; st.size = 11.5f; st.align = DWRITE_TEXT_ALIGNMENT_CENTER;
            drawText(rt, dw, "正在拉取 GPT 订阅余额…", D2D1::RectF(ix, iy + 6.0f, ix + iw, iy + 28.0f), theme::kTextSecondary, st);
            return ch;
        }
        if (snap.codexPhase.isFailed() && !snap.codex) {
            TextStyle warnSt; warnSt.size = 11.5f; warnSt.weight = DWRITE_FONT_WEIGHT_SEMI_BOLD;
            drawText(rt, dw, "⚠ GPT 订阅余额暂不可用", D2D1::RectF(ix, iy, ix + iw, iy + 16.0f), theme::kWarnAmber, warnSt);
            TextStyle msgSt; msgSt.size = 10.5f; msgSt.singleLine = false; msgSt.vAlign = DWRITE_PARAGRAPH_ALIGNMENT_NEAR;
            drawText(rt, dw, snap.codexPhase.errorMessage, D2D1::RectF(ix, iy + 18.0f, ix + iw, iy + 48.0f), theme::kTextSecondary, msgSt);
            D2D1_RECT_F retryR = D2D1::RectF(ix, iy + 50.0f, ix + 56.0f, iy + 70.0f);
            bool h1 = addHit(HitZone::Kind::RetryCodex, retryR);
            fillRounded(rt, retryR, 6.0f, theme::rgba(1, 1, 1, h1 ? 0.16f : 0.08f));
            TextStyle bSt; bSt.size = 10.5f; bSt.align = DWRITE_TEXT_ALIGNMENT_CENTER;
            drawText(rt, dw, "重试", retryR, theme::kTextPrimary, bSt);
            D2D1_RECT_F cfgR = D2D1::RectF(ix + 64.0f, iy + 50.0f, ix + 156.0f, iy + 70.0f);
            bool h2 = addHit(HitZone::Kind::Settings, cfgR);
            fillRounded(rt, cfgR, 6.0f, theme::rgba(1, 1, 1, h2 ? 0.16f : 0.08f));
            drawText(rt, dw, "设置 Codex 目录", cfgR, theme::kTextPrimary, bSt);
            return ch;
        }
        if (snap.codex) {
            const auto& g = *snap.codex;
            if (detailed) {
                // 3-column Hero Subscription Balance Pills!
                float pw = (iw - 12.0f) / 3.0f;
                double animRem = Formatting::clampPercent(100.0 - opt.animGptUsed);
                std::string remText = g.primaryWindow ? Formatting::percent1(animRem) : "—";
                D2D1_COLOR_F remCol = g.primaryWindow ? gptRemainingColor(animRem) : theme::kTextSecondary;
                std::string winLbl = g.primaryWindow ? (g.primaryWindow->label + "余额") : "订阅余额";
                drawMetricPill(rt, dw, D2D1::RectF(ix, iy, ix + pw, iy + 44.0f), winLbl, remText, remCol);

                std::string crText = gptCreditsDisplay(g.credits);
                D2D1_COLOR_F crCol = (g.credits.unlimited || g.credits.hasCredits) ? theme::kGptGold : theme::kTextPrimary;
                drawMetricPill(rt, dw, D2D1::RectF(ix + pw + 6.0f, iy, ix + pw * 2.0f + 6.0f, iy + 44.0f), "Credits 余额", crText, crCol);

                std::string rcText = (g.credits.resetCreditsAvailable > 0)
                                         ? (std::to_string(g.credits.resetCreditsAvailable) + " 次")
                                         : "0 次";
                drawMetricPill(rt, dw, D2D1::RectF(ix + (pw + 6.0f) * 2.0f, iy, ix + iw, iy + 44.0f),
                               "重置额度", rcText, g.credits.resetCreditsAvailable > 0 ? theme::kGptMint : theme::kTextSecondary);
                iy += 44.0f + 10.0f;
            }

            bool firstWin = true;
            auto drawWin = [&](const CodexQuotaWindow& w, double usedPct, D2D1_COLOR_F accent) {
                if (!firstWin) iy += 8.0f;
                firstWin = false;
                drawMeterRow(rt, dw, ix, iy, iw, w.label, gptWindowDetailText(w, usedPct), usedPct, accent, opt.sheenPhase);
                iy += 28.0f;
            };

            if (g.primaryWindow) {
                drawWin(*g.primaryWindow, opt.animGptUsed, theme::kGptMint);
            }
            if (g.secondaryWindow) {
                drawWin(*g.secondaryWindow, opt.animGptSecondaryUsed, theme::kGptGold);
            }
            if (detailed) {
                if (g.codeReviewWindow) {
                    drawWin(*g.codeReviewWindow, g.codeReviewWindow->usedPercent, theme::kPartnerBlue);
                }
                for (const auto& ew : g.extraWindows) {
                    drawWin(ew, ew.usedPercent, theme::kGptGold);
                }
            }
            if (!firstWin) iy += 8.0f;

            if (detailed && !g.modelAvailability.empty()) {
                std::string mLine = "专属模型：";
                for (size_t i = 0; i < g.modelAvailability.size(); ++i) {
                    if (i > 0) mLine += " · ";
                    mLine += g.modelAvailability[i].model + (g.modelAvailability[i].available ? " ✓" : " (受限)");
                }
                TextStyle maSt; maSt.size = 10.6f;
                drawText(rt, dw, mLine, D2D1::RectF(ix, iy, ix + iw, iy + 18.0f), theme::kTextSecondary, maSt);
                iy += 22.0f;
            }

            if (g.subscription && g.subscription->hasRenewalDate()) {
                bool urgent = false;
                std::string rightCd = g.subscription->rightCountdown(&urgent);
                TextStyle sLeftSt; sLeftSt.size = 10.6f; sLeftSt.tabularDigits = true;
                drawText(rt, dw, "◷ " + g.subscription->leftLabel(),
                         D2D1::RectF(ix, iy, ix + iw - 96.0f, iy + 17.0f), theme::kTextSecondary, sLeftSt);
                TextStyle sRightSt; sRightSt.size = 10.6f; sRightSt.align = DWRITE_TEXT_ALIGNMENT_TRAILING; sRightSt.tabularDigits = true;
                D2D1_COLOR_F rCol = urgent ? theme::kWarnAmber : theme::kTextSecondary;
                drawText(rt, dw, rightCd, D2D1::RectF(ix + iw - 102.0f, iy, ix + iw, iy + 17.0f), rCol, sRightSt);
                iy += 19.0f;
            }

            if (!detailed) {
                // Compact credits + local Codex tokens summary line
                std::string leftMeta = "Credits " + gptCreditsDisplay(g.credits);
                if (g.credits.resetCreditsAvailable > 0) {
                    leftMeta += " · 重置卡 ×" + std::to_string(g.credits.resetCreditsAvailable);
                }
                TextStyle lSt; lSt.size = 10.5f; lSt.tabularDigits = true;
                drawText(rt, dw, leftMeta, D2D1::RectF(ix, iy, ix + iw * 0.50f, iy + 17.0f), theme::kTextSecondary, lSt);

                if (snap.codexHistory && snap.codexHistory->hasAnyData()) {
                    std::string rMeta = "今日 " + Formatting::tokens(snap.codexHistory->todayTokens) +
                                        " · 7天 " + Formatting::tokens(snap.codexHistory->last7DaysTokens);
                    TextStyle rSt; rSt.size = 10.5f; rSt.align = DWRITE_TEXT_ALIGNMENT_TRAILING; rSt.tabularDigits = true;
                    drawText(rt, dw, rMeta, D2D1::RectF(ix + iw * 0.44f, iy, ix + iw, iy + 17.0f), theme::kGptMint, rSt);
                }
                iy += 18.0f;
            }
        } else {
            TextStyle st; st.size = 11.5f;
            drawText(rt, dw, "暂无 GPT 订阅数据，点击刷新", D2D1::RectF(ix, iy, ix + iw, iy + 20.0f), theme::kTextSecondary, st);
            iy += 24.0f;
        }

        if (detailed && snap.codexHistory && snap.codexHistory->hasAnyData()) {
            const auto& hist = *snap.codexHistory;
            iy += 4.0f;
            ComPtr<ID2D1SolidColorBrush> divB;
            if (SUCCEEDED(rt->CreateSolidColorBrush(theme::rgba(1, 1, 1, 0.08f), &divB))) {
                rt->DrawLine(D2D1::Point2F(ix, iy), D2D1::Point2F(ix + iw, iy), divB.Get(), 1.0f);
            }
            iy += 8.0f;

            TextStyle lhSt; lhSt.size = 10.8f; lhSt.weight = DWRITE_FONT_WEIGHT_SEMI_BOLD;
            drawText(rt, dw, "Codex 本地 Token 消耗", D2D1::RectF(ix, iy, ix + iw - 96.0f, iy + 16.0f), theme::kTextSecondary, lhSt);
            TextStyle sessSt; sessSt.size = 10.4f; sessSt.align = DWRITE_TEXT_ALIGNMENT_TRAILING; sessSt.tabularDigits = true;
            drawText(rt, dw, std::to_string(hist.totalSessions) + " 会话", D2D1::RectF(ix + iw - 98.0f, iy, ix + iw, iy + 16.0f), theme::kTextMuted, sessSt);
            iy += 17.0f + 7.0f;

            float pw = (iw - 12.0f) / 3.0f;
            drawMetricPill(rt, dw, D2D1::RectF(ix, iy, ix + pw, iy + 44.0f), "今日 Token",
                           Formatting::tokens(hist.todayTokens), hist.todayTokens > 0 ? theme::kGptMint : theme::kTextSecondary);
            drawMetricPill(rt, dw, D2D1::RectF(ix + pw + 6.0f, iy, ix + pw * 2.0f + 6.0f, iy + 44.0f), "近 7 天",
                           Formatting::tokens(hist.last7DaysTokens), theme::kTextPrimary);
            drawMetricPill(rt, dw, D2D1::RectF(ix + (pw + 6.0f) * 2.0f, iy, ix + iw, iy + 44.0f), "累计 Token",
                           Formatting::tokens(hist.allTimeTokens), theme::kTextPrimary);
            iy += 44.0f + 8.0f;

            const auto& topModels = !hist.topModels7Days.empty() ? hist.topModels7Days : hist.topModelsAllTime;
            if (!topModels.empty()) {
                TextStyle tmSt; tmSt.size = 10.6f; tmSt.weight = DWRITE_FONT_WEIGHT_SEMI_BOLD;
                drawText(rt, dw, !hist.topModels7Days.empty() ? "Top 模型（近 7 天）" : "Top 模型（累计）",
                         D2D1::RectF(ix, iy, ix + iw, iy + 15.0f), theme::kTextSecondary, tmSt);
                iy += 16.0f;
                size_t limit = std::min<size_t>(topModels.size(), 5);
                uint64_t maxTok = std::max<uint64_t>(1, topModels[0].totalTokens);
                for (size_t i = 0; i < limit; ++i) {
                    const auto& row = topModels[i];
                    float bw = static_cast<float>(iw * std::clamp(static_cast<double>(row.totalTokens) / static_cast<double>(maxTok), 0.04, 1.0));
                    fillRounded(rt, D2D1::RectF(ix, iy + 1.0f, ix + bw, iy + 16.0f), 4.0f, theme::rgba(0.10f, 0.84f, 0.58f, 0.11f));
                    TextStyle mSt; mSt.size = 11.2f; mSt.weight = DWRITE_FONT_WEIGHT_MEDIUM;
                    drawText(rt, dw, row.model, D2D1::RectF(ix + 4.0f, iy, ix + iw - 110.0f, iy + 17.0f), theme::kTextPrimary, mSt);
                    std::string valStr = Formatting::tokens(row.totalTokens) + "  (" + std::to_string(row.sessions) + "次)";
                    TextStyle vSt; vSt.size = 11.0f; vSt.align = DWRITE_TEXT_ALIGNMENT_TRAILING; vSt.tabularDigits = true;
                    drawText(rt, dw, valStr, D2D1::RectF(ix + iw - 116.0f, iy, ix + iw - 4.0f, iy + 17.0f), theme::kTextSecondary, vSt);
                    iy += 18.0f;
                }
            }
        }
        return ch;
    };

    // Scrollable viewport between Tab Bar divider and Footer divider (prevents clipping on small/high-DPI screens!)
    float footerTop = cardRect.bottom - 14.0f - 28.0f;
    D2D1_RECT_F scrollViewport = D2D1::RectF(cx0, y, cx1, footerTop - 9.0f);
    float totalContentH = measureExpandedContentHeight(snap);
    float viewH = std::max(1.0f, scrollViewport.bottom - scrollViewport.top);
    float clampedScroll = std::clamp(opt.scrollY, 0.0f, std::max(0.0f, totalContentH - viewH));

    rt->PushAxisAlignedClip(scrollViewport, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
    float drawY = y - clampedScroll;
    switch (snap.activeTab) {
        case PanelTab::Overview: {
            {
                float ch = kUsageSummaryCardHeight;
                D2D1_RECT_F r = D2D1::RectF(cx0, drawY, cx1, drawY + ch);
                fillRounded(rt, r, 14.0f, theme::rgba(1, 1, 1, 0.048f));
                strokeRounded(rt, r, 14.0f, theme::rgba(1, 1, 1, 0.085f), 0.85f);
                float ix = r.left + 12.0f;
                float iw = (r.right - r.left) - 24.0f;
                float iy = r.top + 11.0f;
                TextStyle titleSt;
                titleSt.size = 13.0f;
                titleSt.weight = DWRITE_FONT_WEIGHT_SEMI_BOLD;
                drawText(rt, dw, "用量", D2D1::RectF(ix, iy, ix + 80.0f, iy + 20.0f), theme::kTextPrimary, titleSt);
                TextStyle hintSt;
                hintSt.size = 10.5f;
                hintSt.align = DWRITE_TEXT_ALIGNMENT_TRAILING;
                drawText(rt, dw, "今日 Token", D2D1::RectF(ix + 80.0f, iy + 1.0f, ix + iw, iy + 20.0f), theme::kTextSecondary, hintSt);
                iy += 28.0f;

                bool inc = snap.settings.includeCliTokens;
                std::string grokText = (snap.cursor && snap.cursor->todayTokens)
                                           ? Formatting::tokens(*snap.cursor->todayTokens)
                                           : "—";
                std::string agText = snap.agHistory
                                         ? Formatting::tokens(snap.agHistory->today(inc).totalTokens())
                                         : "—";
                std::string gptText = snap.codexHistory
                                          ? Formatting::tokens(snap.codexHistory->todayTokens)
                                          : "—";
                uint64_t sum = 0;
                bool any = false;
                if (snap.cursor && snap.cursor->todayTokens) {
                    sum += *snap.cursor->todayTokens;
                    any = true;
                }
                if (snap.agHistory) {
                    sum += snap.agHistory->today(inc).totalTokens();
                    any = true;
                }
                if (snap.codexHistory) {
                    sum += snap.codexHistory->todayTokens;
                    any = true;
                }
                std::string totalText = any ? Formatting::tokens(sum) : "—";

                float pw = (iw - 6.0f) / 2.0f;
                const AgentOrder overviewOrder = normalizedAgentOrder(snap.settings.agentOrder);
                auto pillForAgent = [&](AgentId id, D2D1_RECT_F rect) {
                    switch (id) {
                        case AgentId::Grok:
                            drawMetricPill(rt, dw, rect, "Grok", grokText, theme::kCursorBlue);
                            break;
                        case AgentId::Gemini:
                            drawMetricPill(rt, dw, rect, "Gemini", agText, theme::kGeminiEmerald);
                            break;
                        case AgentId::Gpt:
                            drawMetricPill(rt, dw, rect, "GPT", gptText, theme::kGptMint);
                            break;
                    }
                };
                pillForAgent(overviewOrder.ids[0], D2D1::RectF(ix, iy, ix + pw, iy + 44.0f));
                pillForAgent(overviewOrder.ids[1], D2D1::RectF(ix + pw + 6.0f, iy, ix + iw, iy + 44.0f));
                iy += 50.0f;
                pillForAgent(overviewOrder.ids[2], D2D1::RectF(ix, iy, ix + pw, iy + 44.0f));
                drawMetricPill(rt, dw, D2D1::RectF(ix + pw + 6.0f, iy, ix + iw, iy + 44.0f), "合计", totalText, theme::kTextPrimary);
            }
            drawY += kUsageSummaryCardHeight + 9.0f;
            const AgentOrder cardOrder = normalizedAgentOrder(snap.settings.agentOrder);
            bool drewCard = false;
            for (AgentId id : cardOrder.ids) {
                if (id == AgentId::Gpt && !shouldShowCodexInOverview(snap)) continue;
                if (drewCard) drawY += 9.0f;
                if (id == AgentId::Grok) {
                    drawY += drawCursorCard(drawY, false);
                } else if (id == AgentId::Gemini) {
                    drawY += drawAntigravityCard(drawY, false);
                } else {
                    drawY += drawCodexCard(drawY, false);
                }
                drewCard = true;
            }
            break;
        }
        case PanelTab::Cursor:
            drawCursorCard(drawY, true);
            break;
        case PanelTab::Antigravity:
            drawAntigravityCard(drawY, true);
            break;
        case PanelTab::Gpt:
            drawCodexCard(drawY, true);
            break;
    }
    rt->PopAxisAlignedClip();

    // Subtle frosted scroll thumb only when content actually overflows viewport
    if (totalContentH > viewH + 2.0f) {
        float thumbH = std::max(28.0f, viewH * (viewH / totalContentH));
        float ratio = clampedScroll / std::max(1.0f, totalContentH - viewH);
        float ty = scrollViewport.top + (viewH - thumbH) * ratio;
        fillRounded(rt, D2D1::RectF(cardRect.right - 6.0f, ty, cardRect.right - 3.0f, ty + thumbH),
                    1.5f, theme::rgba(1, 1, 1, 0.22f));
    }

    // ---- 4) FOOTER ----
    {
        ComPtr<ID2D1SolidColorBrush> db;
        if (SUCCEEDED(rt->CreateSolidColorBrush(theme::rgba(1, 1, 1, 0.08f), &db))) {
            rt->DrawLine(D2D1::Point2F(cx0, footerTop - 6.0f), D2D1::Point2F(cx1, footerTop - 6.0f), db.Get(), 1.0f);
        }
    }

    // Refresh button
    D2D1_RECT_F refBtn = D2D1::RectF(cx0, footerTop, cx0 + 70.0f, footerTop + 28.0f);
    bool hovRef = addHit(HitZone::Kind::Refresh, refBtn);
    fillRounded(rt, refBtn, 8.0f, theme::rgba(1, 1, 1, hovRef ? 0.14f : 0.065f));
    strokeRounded(rt, refBtn, 8.0f, theme::rgba(1, 1, 1, hovRef ? 0.22f : 0.10f), 0.75f);
    drawGlyphRefresh(rt, d2dFactory, D2D1::Point2F(refBtn.left + 17.0f, footerTop + 14.0f), 5.2f,
                     opt.refreshSpinDeg, hovRef ? theme::kTextPrimary : theme::kTextSecondary);
    TextStyle refSt; refSt.size = 11.8f; refSt.weight = DWRITE_FONT_WEIGHT_MEDIUM;
    drawText(rt, dw, "刷新", D2D1::RectF(refBtn.left + 29.0f, footerTop, refBtn.right - 4.0f, footerTop + 28.0f), theme::kTextPrimary, refSt);

    // Right footer buttons: [Click-Through Lock] [Settings Gear]
    D2D1_RECT_F gearBtn = D2D1::RectF(cx1 - 30.0f, footerTop, cx1, footerTop + 28.0f);
    D2D1_RECT_F lockBtn = D2D1::RectF(gearBtn.left - 6.0f - 30.0f, footerTop, gearBtn.left - 6.0f, footerTop + 28.0f);

    bool hovLock = addHit(HitZone::Kind::ClickThroughToggle, lockBtn);
    fillRounded(rt, lockBtn, 8.0f,
                snap.settings.clickThrough
                    ? theme::rgba(0.98f, 0.66f, 0.22f, 0.24f)
                    : theme::rgba(1, 1, 1, hovLock ? 0.14f : 0.065f));
    strokeRounded(rt, lockBtn, 8.0f, theme::rgba(1, 1, 1, 0.10f), 0.75f);
    drawGlyphLock(rt, d2dFactory, D2D1::Point2F((lockBtn.left + lockBtn.right) * 0.5f, footerTop + 14.0f),
                  5.8f, snap.settings.clickThrough,
                  snap.settings.clickThrough ? theme::kWarnAmber : theme::kTextSecondary);

    bool hovGear = addHit(HitZone::Kind::Settings, gearBtn);
    fillRounded(rt, gearBtn, 8.0f, theme::rgba(1, 1, 1, hovGear ? 0.16f : 0.065f));
    strokeRounded(rt, gearBtn, 8.0f, theme::rgba(1, 1, 1, hovGear ? 0.24f : 0.10f), 0.75f);
    drawGlyphGear(rt, d2dFactory, D2D1::Point2F((gearBtn.left + gearBtn.right) * 0.5f, footerTop + 14.0f),
                  6.2f, hovGear ? theme::kTextPrimary : theme::kTextSecondary);

    // Updated timestamp + live indicator
    std::string updStr = (snap.lastUpdatedUnix > 0)
                             ? ("更新于 " + Formatting::localTimeHMS(snap.lastUpdatedUnix))
                             : (snap.isAnyLoading() ? "正在同步…" : "未更新");
    TextStyle uSt; uSt.size = 11.0f; uSt.align = DWRITE_TEXT_ALIGNMENT_TRAILING; uSt.tabularDigits = true;
    drawText(rt, dw, updStr, D2D1::RectF(refBtn.right + 8.0f, footerTop, lockBtn.left - 10.0f, footerTop + 28.0f), theme::kTextSecondary, uSt);
}

// =========================================================================
// Live FloatingHudWindow Lifecycle, DirectComposition & Event Handling
// =========================================================================

FloatingHudWindow::FloatingHudWindow(AppState& state, Callbacks callbacks)
    : state_(state),
      callbacks_(std::move(callbacks)),
      lastTick_(std::chrono::steady_clock::now()) {
    snap_ = state_.snapshot();
    expanded_ = snap_.settings.startExpanded;
    auto sz = measureDesiredDipSize(snap_, expanded_);
    dipWidth_ = sz.width;
    dipHeight_ = sz.height;
    widthSpring_.snap(dipWidth_);
    heightSpring_.snap(dipHeight_);
    tabSpring_.snap(static_cast<float>(panelTabVisualSlot(snap_.activeTab, snap_.settings.agentOrder)));
}

FloatingHudWindow::~FloatingHudWindow() {
    stopAnimLoop();
    if (hwnd_) {
        KillTimer(hwnd_, kTimerRefresh);
        KillTimer(hwnd_, kTimerLocalFast);
        DestroyWindow(hwnd_);
        hwnd_ = nullptr;
    }
    discardGraphics();
}

bool FloatingHudWindow::create(HINSTANCE hInst) {
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_DBLCLKS;
    wc.lpfnWndProc = staticWndProc;
    wc.hInstance = hInst;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = kHudWindowClass;
    RegisterClassExW(&wc);

    DWORD exStyle = WS_EX_NOREDIRECTIONBITMAP | WS_EX_TOOLWINDOW;
    if (snap_.settings.alwaysOnTop) exStyle |= WS_EX_TOPMOST;
    if (snap_.settings.clickThrough) exStyle |= WS_EX_TRANSPARENT;

    DWORD style = WS_POPUP | WS_CLIPCHILDREN;
    if (snap_.settings.glassMaterial != GlassMaterial::PureFrostGlass) {
        // WS_THICKFRAME + WM_NCCALCSIZE(0) enables true Windows 11 DWM Acrylic/Mica blur without visible borders
        style |= WS_THICKFRAME;
    }

    hwnd_ = CreateWindowExW(
        exStyle,
        kHudWindowClass,
        L"GGUsage HUD",
        style,
        0, 0,
        static_cast<int>(dipWidth_),
        static_cast<int>(dipHeight_),
        nullptr, nullptr, hInst, this);
    if (!hwnd_) return false;

    UINT dpi = GetDpiForWindow(hwnd_);
    dpiScale_ = (dpi > 0) ? (static_cast<float>(dpi) / 96.0f) : 1.0f;

    DwmGlass::applyFloatingBackdrop(hwnd_, snap_.settings.glassMaterial, snap_.settings.glassOpacity);

    if (!initGraphics()) {
        Diagnostics::log("FloatingHudWindow: initGraphics failed");
        return false;
    }

    positionInitialWindow();
    syncTargetsFromSnapshot(true);
    restartDataTimers();

    if (snap_.settings.showFloatingHud) {
        show(false);
    }
    return true;
}

bool FloatingHudWindow::initGraphics() {
    discardGraphics();

    UINT flags = D3D11_CREATE_DEVICE_BGRA_SUPPORT;
    D3D_FEATURE_LEVEL levels[] = {D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_1};
    HRESULT hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, flags, levels, static_cast<UINT>(std::size(levels)),
                                   D3D11_SDK_VERSION, &d3dDevice_, nullptr, nullptr);
    if (FAILED(hr)) {
        hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, flags, levels, static_cast<UINT>(std::size(levels)),
                               D3D11_SDK_VERSION, &d3dDevice_, nullptr, nullptr);
    }
    if (FAILED(hr)) return false;

    if (FAILED(d3dDevice_.As(&dxgiDevice_))) return false;
    if (FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, IID_PPV_ARGS(&d2dFactory_)))) return false;
    if (FAILED(d2dFactory_->CreateDevice(dxgiDevice_.Get(), &d2dDevice_))) return false;
    if (FAILED(d2dDevice_->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE, &d2dContext_))) return false;
    d2dContext_->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);

    if (FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                                   reinterpret_cast<IUnknown**>(dwriteFactory_.GetAddressOf())))) return false;

    if (FAILED(DCompositionCreateDevice(dxgiDevice_.Get(), IID_PPV_ARGS(&dcompDevice_)))) return false;
    if (FAILED(dcompDevice_->CreateTargetForHwnd(hwnd_, TRUE, &dcompTarget_))) return false;
    if (FAILED(dcompDevice_->CreateVisual(&dcompVisual_))) return false;

    UINT pw = std::max(1u, static_cast<UINT>(std::ceil(dipWidth_ * dpiScale_)));
    UINT ph = std::max(1u, static_cast<UINT>(std::ceil(dipHeight_ * dpiScale_)));
    return resizeSwapChain(pw, ph);
}

void FloatingHudWindow::discardGraphics() {
    targetBitmap_.Reset();
    swapChain_.Reset();
    dcompVisual_.Reset();
    dcompTarget_.Reset();
    dcompDevice_.Reset();
    d2dContext_.Reset();
    d2dDevice_.Reset();
    d2dFactory_.Reset();
    dxgiDevice_.Reset();
    d3dDevice_.Reset();
}

bool FloatingHudWindow::resizeSwapChain(UINT physW, UINT physH) {
    if (!dxgiDevice_ || !d2dContext_ || !dcompDevice_) return false;
    physW = std::max(1u, physW);
    physH = std::max(1u, physH);

    if (swapChain_ && swapW_ == physW && swapH_ == physH && targetBitmap_) {
        return true;
    }

    targetBitmap_.Reset();
    d2dContext_->SetTarget(nullptr);

    if (!swapChain_) {
        ComPtr<IDXGIAdapter> adapter;
        ComPtr<IDXGIFactory2> factory2;
        if (FAILED(dxgiDevice_->GetAdapter(&adapter))) return false;
        if (FAILED(adapter->GetParent(IID_PPV_ARGS(&factory2)))) return false;

        DXGI_SWAP_CHAIN_DESC1 desc{};
        desc.Width = physW;
        desc.Height = physH;
        desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        desc.SampleDesc.Count = 1;
        desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        desc.BufferCount = 2;
        desc.Scaling = DXGI_SCALING_STRETCH;
        desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
        desc.AlphaMode = DXGI_ALPHA_MODE_PREMULTIPLIED;

        if (FAILED(factory2->CreateSwapChainForComposition(dxgiDevice_.Get(), &desc, nullptr, &swapChain_))) {
            return false;
        }
        dcompVisual_->SetContent(swapChain_.Get());
        dcompTarget_->SetRoot(dcompVisual_.Get());
    } else {
        HRESULT hr = swapChain_->ResizeBuffers(0, physW, physH, DXGI_FORMAT_UNKNOWN, 0);
        if (FAILED(hr)) {
            return initGraphics();
        }
    }

    ComPtr<IDXGISurface> surface;
    if (FAILED(swapChain_->GetBuffer(0, IID_PPV_ARGS(&surface)))) return false;

    D2D1_BITMAP_PROPERTIES1 bp = D2D1::BitmapProperties1(
        D2D1_BITMAP_OPTIONS_TARGET | D2D1_BITMAP_OPTIONS_CANNOT_DRAW,
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED),
        96.0f * dpiScale_, 96.0f * dpiScale_);

    if (FAILED(d2dContext_->CreateBitmapFromDxgiSurface(surface.Get(), &bp, &targetBitmap_))) {
        return false;
    }
    d2dContext_->SetTarget(targetBitmap_.Get());
    d2dContext_->SetDpi(96.0f * dpiScale_, 96.0f * dpiScale_);
    swapW_ = physW;
    swapH_ = physH;
    return true;
}

void FloatingHudWindow::renderFrame() {
    if (!hwnd_ || !visible_) return;
    if (!d2dContext_ || !swapChain_) {
        if (!initGraphics()) return;
    }

    UINT physW = std::max(1u, static_cast<UINT>(std::ceil(dipWidth_ * dpiScale_)));
    UINT physH = std::max(1u, static_cast<UINT>(std::ceil(dipHeight_ * dpiScale_)));
    if (!resizeSwapChain(physW, physH)) return;

    HudRenderOptions opt;
    opt.expanded = expanded_;
    opt.timeSec = clockSec_;
    opt.sparkleAngleDeg = sparkleAngle_;
    opt.refreshSpinDeg = refreshSpin_;
    opt.pulseIntensity = tokenPulseWave_.intensity();
    opt.sheenPhase = sheenWave_.isActive() ? sheenWave_.progress : -1.0f;
    opt.hoverIntensity = hoverSpring_.value;
    opt.mouseDip = mouseDip_;
    opt.hoveredHitId = hoveredHitId_;
    opt.tabIndicatorPos = tabSpring_.value;
    opt.animCursorAuto = rollCursorAuto_.current;
    opt.animCursorApi = rollCursorApi_.current;
    opt.animAg5h = rollAg5h_.current;
    opt.animAgWeekly = rollAgWeekly_.current;
    opt.animGptUsed = rollGptUsed_.current;
    opt.animGptSecondaryUsed = rollGptSecondaryUsed_.current;
    opt.animGptTodayTokens = rollGptTodayTokens_.current;
    opt.animGrokTodayTokens = rollGrokTodayTokens_.current;
    opt.animTodayTokens = rollTodayTokens_.current;
    opt.animWeekTokens = rollWeekTokens_.current;
    opt.animAllTokens = rollAllTokens_.current;
    opt.activeDeltaTokens = activeDeltaTokens_;
    opt.deltaToastAlpha = tokenPulseWave_.intensity();
    opt.scrollY = scrollY_;

    d2dContext_->BeginDraw();
    d2dContext_->Clear(D2D1::ColorF(0, 0, 0, 0));
    applyLayerOpacity(opacitySpring_.value);
    renderScene(d2dContext_.Get(), d2dFactory_.Get(), dwriteFactory_.Get(), snap_,
                D2D1::SizeF(dipWidth_, dipHeight_), opt, &hitZones_);
    HRESULT hr = d2dContext_->EndDraw();

    if (hr == D2DERR_RECREATE_TARGET) {
        initGraphics();
        return;
    }
    hr = swapChain_->Present(1, 0);
    if (hr == DXGI_ERROR_DEVICE_REMOVED || hr == DXGI_ERROR_DEVICE_RESET) {
        initGraphics();
        return;
    }
    dcompDevice_->Commit();
}

void FloatingHudWindow::show(bool activate) {
    if (!hwnd_) return;
    visible_ = true;
    ShowWindow(hwnd_, activate ? SW_SHOW : SW_SHOWNOACTIVATE);
    if (snap_.settings.alwaysOnTop) {
        SetWindowPos(hwnd_, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    }
    updateIdleOpacity();
    renderFrame();
    ensureAnimLoopRunning();
}

void FloatingHudWindow::hide() {
    if (!hwnd_) return;
    visible_ = false;
    stopAnimLoop();
    ShowWindow(hwnd_, SW_HIDE);
}

bool FloatingHudWindow::isVisible() const {
    return hwnd_ && visible_ && IsWindowVisible(hwnd_);
}

void FloatingHudWindow::setExpanded(bool expanded) {
    if (expanded_ == expanded) return;
    expanded_ = expanded;

    // Determine screen edge anchor before morphing so card stays inside screen bounds
    RECT rc{};
    GetWindowRect(hwnd_, &rc);
    HMONITOR mon = MonitorFromWindow(hwnd_, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi{sizeof(mi)};
    if (!expanded_) {
        // Collapse keeps the expanded top edge. The capsule must not drop
        // to the bottom of the panel.
        anchorBottom_ = false;
    }
    if (GetMonitorInfoW(mon, &mi)) {
        int midX = (rc.left + rc.right) / 2;
        int midY = (rc.top + rc.bottom) / 2;
        anchorRight_ = (midX > (mi.rcWork.left + mi.rcWork.right) / 2);
        if (expanded_) {
            anchorBottom_ = midY > (mi.rcWork.top + mi.rcWork.bottom) / 2;
        }
    }

    auto target = measureDesiredDipSize(snap_, expanded_);
    bool instant = (snap_.settings.animationQuality == AnimationQuality::Eco);
    widthSpring_.setTarget(target.width, instant);
    heightSpring_.setTarget(target.height, instant);
    if (instant) {
        updateWindowGeometry(target.width, target.height, true);
    }
    sheenWave_.trigger(0.85f);
    if (expanded_) {
        state_.refreshLocalTokensFastAsync();
        // Own the foreground so the next click outside is a real focus loss.
        SetForegroundWindow(hwnd_);
    } else if (hwnd_) {
        KillTimer(hwnd_, kTimerCollapse);
    }
    updateIdleOpacity();
    ensureAnimLoopRunning();
    renderFrame();
}

void FloatingHudWindow::applySettings(const AppSettings& s) {
    bool materialChanged = (snap_.settings.glassMaterial != s.glassMaterial);
    bool modeChanged = (snap_.settings.displayMode != s.displayMode || snap_.settings.includeCliTokens != s.includeCliTokens);
    bool intervalChanged = (snap_.settings.refreshIntervalSec != s.refreshIntervalSec);
    snap_.settings = s;

    if (!hwnd_) return;

    // Update frameless DWM style + Topmost & Click-Through extended window styles
    LONG_PTR style = GetWindowLongPtrW(hwnd_, GWL_STYLE);
    if (s.glassMaterial != GlassMaterial::PureFrostGlass) style |= WS_THICKFRAME;
    else style &= ~WS_THICKFRAME;
    SetWindowLongPtrW(hwnd_, GWL_STYLE, style);

    LONG_PTR ex = GetWindowLongPtrW(hwnd_, GWL_EXSTYLE);
    if (s.clickThrough) ex |= WS_EX_TRANSPARENT;
    else ex &= ~WS_EX_TRANSPARENT;
    SetWindowLongPtrW(hwnd_, GWL_EXSTYLE, ex);

    SetWindowPos(hwnd_, s.alwaysOnTop ? HWND_TOPMOST : HWND_NOTOPMOST,
                 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_FRAMECHANGED);

    DwmGlass::applyFloatingBackdrop(hwnd_, s.glassMaterial, s.glassOpacity);
    layeredAlpha_ = 0;
    updateIdleOpacity();

    if (materialChanged || modeChanged) {
        auto target = measureDesiredDipSize(snap_, expanded_);
        widthSpring_.setTarget(target.width, true);
        heightSpring_.setTarget(target.height, true);
        updateWindowGeometry(target.width, target.height, true);
    }

    if (intervalChanged) {
        restartDataTimers();
    }

    if (s.showFloatingHud && !visible_) show(false);
    else if (!s.showFloatingHud && visible_) hide();

    syncTargetsFromSnapshot(false);
    renderFrame();
    ensureAnimLoopRunning();
}

void FloatingHudWindow::onStateUpdated(bool tokenPulse) {
    UiSnapshot next = state_.snapshot();
    bool tabChanged = (next.activeTab != snap_.activeTab);
    bool dataLoaded = (!snap_.cursor && next.cursor) || (!snap_.agQuota && next.agQuota) || (!snap_.codex && next.codex);
    snap_ = std::move(next);
    if (tabChanged) scrollY_ = 0.0f;

    if (tokenPulse || snap_.lastTokenPulseSeq != lastSeenPulseSeq_) {
        lastSeenPulseSeq_ = snap_.lastTokenPulseSeq;
        activeDeltaTokens_ = snap_.lastTokenDelta;
        tokenPulseWave_.trigger(2.6f);
        sheenWave_.trigger(1.1f);
    } else if (dataLoaded) {
        sheenWave_.trigger(1.0f);
    }

    syncTargetsFromSnapshot(false);

    auto target = measureDesiredDipSize(snap_, expanded_);
    bool instant = (snap_.settings.animationQuality == AnimationQuality::Eco);
    widthSpring_.setTarget(target.width, instant);
    heightSpring_.setTarget(target.height, instant);
    if (instant || tabChanged) {
        if (instant) updateWindowGeometry(target.width, target.height, true);
    }

    if (callbacks_.onTrayRefreshNeeded) {
        callbacks_.onTrayRefreshNeeded();
    }

    if (visible_) {
        ensureAnimLoopRunning();
        renderFrame();
    }
}

void FloatingHudWindow::syncTargetsFromSnapshot(bool instant) {
    bool eco = instant || (snap_.settings.animationQuality == AnimationQuality::Eco);
    tabSpring_.setTarget(static_cast<float>(panelTabVisualSlot(snap_.activeTab, snap_.settings.agentOrder)), eco);

    if (snap_.cursor) {
        rollCursorAuto_.setTarget(snap_.cursor->autoPercent().value_or(0.0), eco);
        rollCursorApi_.setTarget(snap_.cursor->apiPercent().value_or(0.0), eco);
    } else {
        rollCursorAuto_.setTarget(0.0, eco);
        rollCursorApi_.setTarget(0.0, eco);
    }
    if (snap_.agQuota) {
        rollAg5h_.setTarget(snap_.agQuota->geminiFiveHourUsed().value_or(0.0), eco);
        rollAgWeekly_.setTarget(snap_.agQuota->geminiWeeklyUsed().value_or(0.0), eco);
    } else {
        rollAg5h_.setTarget(0.0, eco);
        rollAgWeekly_.setTarget(0.0, eco);
    }
    if (snap_.codex) {
        rollGptUsed_.setTarget(snap_.codex->primaryWindow ? snap_.codex->primaryWindow->usedPercent : 0.0, eco);
        rollGptSecondaryUsed_.setTarget(snap_.codex->secondaryWindow ? snap_.codex->secondaryWindow->usedPercent : 0.0, eco);
    } else {
        rollGptUsed_.setTarget(0.0, eco);
        rollGptSecondaryUsed_.setTarget(0.0, eco);
    }
    if (snap_.codexHistory) {
        rollGptTodayTokens_.setTarget(static_cast<double>(snap_.codexHistory->todayTokens), eco);
    }
    if (snap_.cursor && snap_.cursor->todayTokens) {
        rollGrokTodayTokens_.setTarget(static_cast<double>(*snap_.cursor->todayTokens), eco);
    } else {
        rollGrokTodayTokens_.setTarget(0.0, eco);
    }
    if (snap_.agHistory) {
        bool inc = snap_.settings.includeCliTokens;
        rollTodayTokens_.setTarget(static_cast<double>(snap_.agHistory->today(inc).totalTokens()), eco);
        rollWeekTokens_.setTarget(static_cast<double>(snap_.agHistory->last7Days(inc).totalTokens()), eco);
        rollAllTokens_.setTarget(static_cast<double>(snap_.agHistory->allTime(inc).totalTokens()), eco);
    }
}

void FloatingHudWindow::updateWindowGeometry(float newDipW, float newDipH, bool preserveAnchor) {
    if (!hwnd_) return;
    newDipW = std::max(140.0f, newDipW);
    newDipH = std::max(40.0f, newDipH);

    RECT oldRc{};
    GetWindowRect(hwnd_, &oldRc);
    int physW = static_cast<int>(std::ceil(newDipW * dpiScale_));
    int physH = static_cast<int>(std::ceil(newDipH * dpiScale_));

    int nx = oldRc.left;
    int ny = oldRc.top;
    if (preserveAnchor) {
        if (anchorRight_) nx = oldRc.right - physW;
        if (anchorBottom_) ny = oldRc.bottom - physH;
    }

    // Clamp cleanly inside current monitor work area (also caps height so content scrolls smoothly on smaller screens)
    HMONITOR mon = MonitorFromWindow(hwnd_, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi{sizeof(mi)};
    if (GetMonitorInfoW(mon, &mi)) {
        int pad = static_cast<int>(8.0f * dpiScale_);
        int maxWorkH = std::max(240, static_cast<int>(mi.rcWork.bottom - mi.rcWork.top) - pad * 2);
        if (physH > maxWorkH) {
            physH = maxWorkH;
            newDipH = static_cast<float>(physH) / dpiScale_;
        }
        if (preserveAnchor && anchorBottom_) {
            ny = oldRc.bottom - physH;
        }
        nx = std::clamp(nx, static_cast<int>(mi.rcWork.left) + pad,
                        std::max(static_cast<int>(mi.rcWork.left) + pad, static_cast<int>(mi.rcWork.right) - physW - pad));
        ny = std::clamp(ny, static_cast<int>(mi.rcWork.top) + pad,
                        std::max(static_cast<int>(mi.rcWork.top) + pad, static_cast<int>(mi.rcWork.bottom) - physH - pad));
    }

    dipWidth_ = newDipW;
    dipHeight_ = newDipH;
    float margin = (snap_.settings.glassMaterial == GlassMaterial::PureFrostGlass) ? kPureFrostMargin : 0.0f;
    float viewH = std::max(1.0f, (dipHeight_ - margin * 2.0f) - (15.0f + 36.0f + 10.0f + 30.0f + 12.0f + 14.0f + 28.0f + 9.0f));
    maxScrollY_ = expanded_ ? std::max(0.0f, measureExpandedContentHeight(snap_) - viewH) : 0.0f;
    scrollY_ = std::clamp(scrollY_, 0.0f, maxScrollY_);
    SetWindowPos(hwnd_, nullptr, nx, ny, physW, physH, SWP_NOZORDER | SWP_NOACTIVATE);
}

void FloatingHudWindow::positionInitialWindow() {
    if (!hwnd_) return;
    int physW = static_cast<int>(std::ceil(dipWidth_ * dpiScale_));
    int physH = static_cast<int>(std::ceil(dipHeight_ * dpiScale_));

    int x = 0, y = 0;
    if (snap_.settings.hasSavedPosition) {
        x = snap_.settings.savedX;
        y = snap_.settings.savedY;
        POINT pt{x + physW / 2, y + physH / 2};
        HMONITOR mon = MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST);
        MONITORINFO mi{sizeof(mi)};
        if (GetMonitorInfoW(mon, &mi)) {
            x = std::clamp(x, static_cast<int>(mi.rcWork.left), static_cast<int>(mi.rcWork.right) - physW);
            y = std::clamp(y, static_cast<int>(mi.rcWork.top), static_cast<int>(mi.rcWork.bottom) - physH);
        }
    } else {
        // Default elegant top-right desktop placement
        HMONITOR mon = MonitorFromPoint(POINT{0, 0}, MONITOR_DEFAULTTOPRIMARY);
        MONITORINFO mi{sizeof(mi)};
        GetMonitorInfoW(mon, &mi);
        int margin = static_cast<int>(18.0f * dpiScale_);
        x = mi.rcWork.right - physW - margin;
        y = mi.rcWork.top + margin;
    }

    SetWindowPos(hwnd_, snap_.settings.alwaysOnTop ? HWND_TOPMOST : HWND_NOTOPMOST,
                 x, y, physW, physH, SWP_NOACTIVATE | SWP_FRAMECHANGED);
}

void FloatingHudWindow::snapToNearestScreenEdge() {
    if (!hwnd_) return;
    RECT rc{};
    GetWindowRect(hwnd_, &rc);
    int w = rc.right - rc.left;
    int h = rc.bottom - rc.top;
    int x = rc.left;
    int y = rc.top;

    HMONITOR mon = MonitorFromWindow(hwnd_, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi{sizeof(mi)};
    if (GetMonitorInfoW(mon, &mi)) {
        if (snap_.settings.snapToEdges) {
            int snapDist = static_cast<int>(24.0f * dpiScale_);
            int edgeMargin = static_cast<int>(12.0f * dpiScale_);
            if (std::abs(x - mi.rcWork.left) <= snapDist) x = mi.rcWork.left + edgeMargin;
            else if (std::abs(rc.right - mi.rcWork.right) <= snapDist) x = mi.rcWork.right - w - edgeMargin;
            if (std::abs(y - mi.rcWork.top) <= snapDist) y = mi.rcWork.top + edgeMargin;
            else if (std::abs(rc.bottom - mi.rcWork.bottom) <= snapDist) y = mi.rcWork.bottom - h - edgeMargin;
        }
        x = std::clamp(x, static_cast<int>(mi.rcWork.left), std::max(static_cast<int>(mi.rcWork.left), static_cast<int>(mi.rcWork.right) - w));
        y = std::clamp(y, static_cast<int>(mi.rcWork.top), std::max(static_cast<int>(mi.rcWork.top), static_cast<int>(mi.rcWork.bottom) - h));
    }

    if (x != rc.left || y != rc.top) {
        SetWindowPos(hwnd_, nullptr, x, y, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    }
    state_.saveWindowPosition(x, y);
}

void FloatingHudWindow::restartDataTimers() {
    if (!hwnd_) return;
    KillTimer(hwnd_, kTimerRefresh);
    KillTimer(hwnd_, kTimerLocalFast);
    UINT intervalMs = static_cast<UINT>(std::clamp(snap_.settings.refreshIntervalSec, 30, 600)) * 1000u;
    SetTimer(hwnd_, kTimerRefresh, intervalMs, nullptr);
    // Ultra-fast incremental SQLite local token check every 10s (<1ms CPU thanks to mtime+wal cache!)
    SetTimer(hwnd_, kTimerLocalFast, 10000u, nullptr);
}

bool FloatingHudWindow::capsuleShouldDim() const {
    if (expanded_ || !visible_ || snap_.settings.clickThrough) return false;
    if (mouseInside_) return false;
    return GetForegroundWindow() != hwnd_;
}

void FloatingHudWindow::applyLayerOpacity(float opacity) {
    if (!hwnd_) return;
    BYTE alpha = static_cast<BYTE>(std::lround(std::clamp(opacity, 0.0f, 1.0f) * 255.0f));
    if (alpha == layeredAlpha_) return;
    layeredAlpha_ = alpha;
    LONG_PTR ex = GetWindowLongPtrW(hwnd_, GWL_EXSTYLE);
    if ((ex & WS_EX_LAYERED) == 0) {
        SetWindowLongPtrW(hwnd_, GWL_EXSTYLE, ex | WS_EX_LAYERED);
    }
    SetLayeredWindowAttributes(hwnd_, 0, alpha, LWA_ALPHA);
}

void FloatingHudWindow::updateIdleOpacity() {
    if (!hwnd_ || !visible_) return;
    constexpr float kIdleOpacity = 0.20f;
    float target = capsuleShouldDim() ? kIdleOpacity : 1.0f;
    bool instant = !opacityInitialized_ || snap_.settings.animationQuality == AnimationQuality::Eco;
    opacityInitialized_ = true;
    opacitySpring_.setTarget(target, instant);
    applyLayerOpacity(opacitySpring_.value);
    if (!opacitySpring_.isSettled()) ensureAnimLoopRunning();
}

void FloatingHudWindow::ensureAnimLoopRunning() {
    if (!hwnd_ || !visible_ || animTimerRunning_) return;
    lastTick_ = std::chrono::steady_clock::now();
    // 16ms (~60fps) for silky GPU animations, automatically stopped when settled!
    SetTimer(hwnd_, kTimerAnim, 16, nullptr);
    animTimerRunning_ = true;
}

void FloatingHudWindow::stopAnimLoop() {
    if (hwnd_ && animTimerRunning_) {
        KillTimer(hwnd_, kTimerAnim);
    }
    animTimerRunning_ = false;
}

bool FloatingHudWindow::stepAnimations(float dt) {
    bool active = false;
    clockSec_ += dt;

    if (snap_.isAnyLoading()) {
        refreshSpin_ = std::fmod(refreshSpin_ + dt * 320.0f, 360.0f);
        sparkleAngle_ = std::fmod(sparkleAngle_ + dt * 160.0f, 360.0f);
        active = true;
    } else if (tokenPulseWave_.isActive()) {
        sparkleAngle_ = std::fmod(sparkleAngle_ + dt * 210.0f, 360.0f);
    } else if (snap_.settings.animationQuality == AnimationQuality::FullDynamic) {
        sparkleAngle_ = std::fmod(sparkleAngle_ + dt * 14.0f, 360.0f);
        active = true;
    }

    active |= hoverSpring_.step(dt);
    active |= opacitySpring_.step(dt);
    active |= tabSpring_.step(dt);

    bool geomChanged = widthSpring_.step(dt);
    geomChanged |= heightSpring_.step(dt);
    if (geomChanged) {
        updateWindowGeometry(widthSpring_.value, heightSpring_.value, true);
        active = true;
    }

    active |= rollCursorAuto_.step(dt);
    active |= rollCursorApi_.step(dt);
    active |= rollAg5h_.step(dt);
    active |= rollAgWeekly_.step(dt);
    active |= rollGptUsed_.step(dt);
    active |= rollGptSecondaryUsed_.step(dt);
    active |= rollGptTodayTokens_.step(dt);
    active |= rollGrokTodayTokens_.step(dt);
    active |= rollTodayTokens_.step(dt);
    active |= rollWeekTokens_.step(dt);
    active |= rollAllTokens_.step(dt);
    active |= tokenPulseWave_.step(dt);
    active |= sheenWave_.step(dt);

    return active;
}

HitZone FloatingHudWindow::findHit(float dipX, float dipY) const {
    for (auto it = hitZones_.rbegin(); it != hitZones_.rend(); ++it) {
        if (dipX >= it->rect.left && dipX <= it->rect.right &&
            dipY >= it->rect.top && dipY <= it->rect.bottom) {
            return *it;
        }
    }
    return {};
}

void FloatingHudWindow::handleHitAction(HitZone::Kind kind) {
    switch (kind) {
        case HitZone::Kind::ExpandToggle:
            toggleExpanded();
            break;
        case HitZone::Kind::TabOverview:
            state_.setActiveTab(PanelTab::Overview);
            break;
        case HitZone::Kind::TabCursor:
            state_.setActiveTab(PanelTab::Cursor);
            break;
        case HitZone::Kind::TabAntigravity:
            state_.setActiveTab(PanelTab::Antigravity);
            break;
        case HitZone::Kind::TabGpt:
            state_.setActiveTab(PanelTab::Gpt);
            break;
        case HitZone::Kind::Refresh:
            sheenWave_.trigger(1.0f);
            state_.refreshAll();
            ensureAnimLoopRunning();
            break;
        case HitZone::Kind::RetryCursor:
            state_.refreshCursorAsync();
            break;
        case HitZone::Kind::RetryAntigravity:
            state_.refreshAntigravityAsync();
            break;
        case HitZone::Kind::RetryCodex:
            state_.refreshCodexAsync();
            break;
        case HitZone::Kind::Settings:
            if (callbacks_.onOpenSettings) callbacks_.onOpenSettings();
            break;
        case HitZone::Kind::PinToggle: {
            auto s = state_.settings();
            s.alwaysOnTop = !s.alwaysOnTop;
            state_.updateSettings(s, true);
            break;
        }
        case HitZone::Kind::ClickThroughToggle: {
            auto s = state_.settings();
            s.clickThrough = !s.clickThrough;
            state_.updateSettings(s, true);
            break;
        }
        case HitZone::Kind::HideToTray: {
            auto s = state_.settings();
            s.showFloatingHud = false;
            state_.updateSettings(s, false);
            hide();
            break;
        }
        case HitZone::Kind::None:
            break;
    }
}

LRESULT CALLBACK FloatingHudWindow::staticWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    FloatingHudWindow* self = nullptr;
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
        self = static_cast<FloatingHudWindow*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        self->hwnd_ = hwnd;
    } else {
        self = reinterpret_cast<FloatingHudWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }
    if (self) return self->wndProc(msg, wParam, lParam);
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

LRESULT FloatingHudWindow::wndProc(UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        case WM_NCCALCSIZE:
            if (wParam == TRUE) return 0;
            break;

        case WM_ERASEBKGND:
            return 1;

        case WM_PAINT: {
            PAINTSTRUCT ps{};
            BeginPaint(hwnd_, &ps);
            renderFrame();
            EndPaint(hwnd_, &ps);
            return 0;
        }

        case WM_NCHITTEST: {
            // In PureFrostGlass mode, transparent shadow margins pass mouse clicks right through!
            if (snap_.settings.glassMaterial == GlassMaterial::PureFrostGlass) {
                POINT pt{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
                ScreenToClient(hwnd_, &pt);
                float dx = static_cast<float>(pt.x) / dpiScale_;
                float dy = static_cast<float>(pt.y) / dpiScale_;
                if (dx < kPureFrostMargin || dy < kPureFrostMargin ||
                    dx > dipWidth_ - kPureFrostMargin || dy > dipHeight_ - kPureFrostMargin) {
                    return HTTRANSPARENT;
                }
            }
            return HTCLIENT;
        }

        case WM_MOUSEMOVE: {
            if (!trackingMouse_) {
                TRACKMOUSEEVENT tme{sizeof(tme), TME_LEAVE, hwnd_, 0};
                TrackMouseEvent(&tme);
                trackingMouse_ = true;
            }
            float dx = static_cast<float>(GET_X_LPARAM(lParam)) / dpiScale_;
            float dy = static_cast<float>(GET_Y_LPARAM(lParam)) / dpiScale_;
            mouseDip_ = D2D1::Point2F(dx, dy);

            if (dragging_) {
                POINT cur{};
                GetCursorPos(&cur);
                int deltaX = cur.x - dragStartScreen_.x;
                int deltaY = cur.y - dragStartScreen_.y;
                if (std::abs(deltaX) > 3 || std::abs(deltaY) > 3) {
                    dragMoved_ = true;
                }
                SetWindowPos(hwnd_, nullptr, dragStartWin_.x + deltaX, dragStartWin_.y + deltaY,
                             0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
                return 0;
            }

            if (!mouseInside_) {
                mouseInside_ = true;
                hoverSpring_.setTarget(1.0f, snap_.settings.animationQuality == AnimationQuality::Eco);
                updateIdleOpacity();
                ensureAnimLoopRunning();
            }

            auto hit = findHit(dx, dy);
            int newHoverId = (hit.kind == HitZone::Kind::None) ? -1 : hit.id;
            if (newHoverId != hoveredHitId_) {
                hoveredHitId_ = newHoverId;
                SetCursor(LoadCursorW(nullptr, (newHoverId != -1) ? IDC_HAND : IDC_ARROW));
            }
            if (snap_.settings.animationQuality != AnimationQuality::Eco || newHoverId != -1) {
                renderFrame();
            }
            return 0;
        }

        case WM_MOUSELEAVE:
            trackingMouse_ = false;
            mouseInside_ = false;
            hoveredHitId_ = -1;
            mouseDip_ = D2D1::Point2F(-999.0f, -999.0f);
            hoverSpring_.setTarget(0.0f, snap_.settings.animationQuality == AnimationQuality::Eco);
            updateIdleOpacity();
            ensureAnimLoopRunning();
            renderFrame();
            return 0;

        case WM_LBUTTONDOWN: {
            float dx = static_cast<float>(GET_X_LPARAM(lParam)) / dpiScale_;
            float dy = static_cast<float>(GET_Y_LPARAM(lParam)) / dpiScale_;
            auto hit = findHit(dx, dy);
            if (hit.kind != HitZone::Kind::None) {
                handleHitAction(hit.kind);
                return 0;
            }
            // Start smooth window drag
            dragging_ = true;
            dragMoved_ = false;
            GetCursorPos(&dragStartScreen_);
            RECT rc{};
            GetWindowRect(hwnd_, &rc);
            dragStartWin_ = {rc.left, rc.top};
            SetCapture(hwnd_);
            return 0;
        }

        case WM_LBUTTONUP:
            if (dragging_) {
                dragging_ = false;
                ReleaseCapture();
                if (dragMoved_) {
                    snapToNearestScreenEdge();
                }
            }
            return 0;

        case WM_CAPTURECHANGED:
            dragging_ = false;
            return 0;

        case WM_LBUTTONDBLCLK: {
            float dx = static_cast<float>(GET_X_LPARAM(lParam)) / dpiScale_;
            float dy = static_cast<float>(GET_Y_LPARAM(lParam)) / dpiScale_;
            if (findHit(dx, dy).kind == HitZone::Kind::None) {
                toggleExpanded();
            }
            return 0;
        }

        case WM_RBUTTONUP: {
            // Right-clicking floating HUD opens the same native dark glass menu as the tray icon
            if (callbacks_.onTrayMessage) {
                callbacks_.onTrayMessage(WM_CONTEXTMENU, 0);
            }
            return 0;
        }

        case WM_MOUSEWHEEL: {
            if (expanded_ && maxScrollY_ > 0.5f) {
                short delta = GET_WHEEL_DELTA_WPARAM(wParam);
                scrollY_ = std::clamp(scrollY_ - static_cast<float>(delta) * 0.35f, 0.0f, maxScrollY_);
                renderFrame();
            }
            return 0;
        }

        case WM_DPICHANGED: {
            UINT newDpi = HIWORD(wParam);
            dpiScale_ = (newDpi > 0) ? (static_cast<float>(newDpi) / 96.0f) : 1.0f;
            auto* suggested = reinterpret_cast<RECT*>(lParam);
            if (suggested) {
                int pw = static_cast<int>(std::ceil(dipWidth_ * dpiScale_));
                int ph = static_cast<int>(std::ceil(dipHeight_ * dpiScale_));
                SetWindowPos(hwnd_, nullptr, suggested->left, suggested->top, pw, ph, SWP_NOZORDER | SWP_NOACTIVATE);
            }
            renderFrame();
            if (callbacks_.onTrayRefreshNeeded) callbacks_.onTrayRefreshNeeded();
            return 0;
        }

        case WM_TIMER:
            if (wParam == kTimerAnim) {
                auto now = std::chrono::steady_clock::now();
                float dt = std::chrono::duration<float>(now - lastTick_).count();
                lastTick_ = now;
                bool keepRunning = stepAnimations(dt);
                renderFrame();
                if (!keepRunning) {
                    stopAnimLoop();
                }
                return 0;
            }
            if (wParam == kTimerRefresh) {
                state_.refreshAll();
                return 0;
            }
            if (wParam == kTimerLocalFast) {
                if (visible_) {
                    state_.refreshLocalTokensFastAsync();
                }
                return 0;
            }
            if (wParam == kTimerCollapse) {
                HWND fg = GetForegroundWindow();
                wchar_t cls[32]{};
                if (fg) GetClassNameW(fg, cls, 32);
                // Popup menus borrow activation; keep waiting until they close.
                if (wcscmp(cls, L"#32768") == 0) return 0;
                KillTimer(hwnd_, kTimerCollapse);
                if (expanded_ && visible_ && fg != hwnd_) {
                    if (dragging_) {
                        dragging_ = false;
                        ReleaseCapture();
                    }
                    setExpanded(false);
                }
                return 0;
            }
            break;

        case WM_ACTIVATE:
            if (LOWORD(wParam) == WA_INACTIVE) {
                if (expanded_ && visible_) {
                    SetTimer(hwnd_, kTimerCollapse, 50, nullptr);
                }
            } else {
                KillTimer(hwnd_, kTimerCollapse);
            }
            updateIdleOpacity();
            break;

        case WM_APP_STATE_UPDATED:
            onStateUpdated(false);
            return 0;

        case WM_APP_TOKEN_PULSE:
            onStateUpdated(true);
            return 0;

        case WM_APP_SETTINGS_CHANGED:
            applySettings(state_.settings());
            if (callbacks_.onTrayRefreshNeeded) callbacks_.onTrayRefreshNeeded();
            return 0;

        case WM_APP_TRAY_CALLBACK:
            if (callbacks_.onTrayMessage) {
                callbacks_.onTrayMessage(static_cast<UINT>(LOWORD(lParam)), lParam);
            }
            return 0;

        case WM_APP_RESTORE_HUD: {
            auto s = state_.settings();
            if (s.clickThrough || !s.showFloatingHud) {
                s.clickThrough = false;
                s.showFloatingHud = true;
                state_.updateSettings(s, true);
            }
            show(true);
            sheenWave_.trigger(0.95f);
            ensureAnimLoopRunning();
            return 0;
        }

        case WM_KEYDOWN:
            if (wParam == VK_ESCAPE && expanded_) {
                setExpanded(false);
                return 0;
            }
            break;

        case WM_DESTROY:
            stopAnimLoop();
            return 0;
    }

    // Handle TaskbarCreated broadcast so tray icon survives explorer.exe restart
    static const UINT s_taskbarCreated = RegisterWindowMessageW(L"TaskbarCreated");
    if (msg == s_taskbarCreated && s_taskbarCreated != 0) {
        if (callbacks_.onTrayMessage) {
            callbacks_.onTrayMessage(s_taskbarCreated, 0);
        }
        return 0;
    }

    return DefWindowProcW(hwnd_, msg, wParam, lParam);
}

} // namespace gg
