#include "UI/SettingsWindow.h"
#include "Core/Formatting.h"
#include "UI/BrandIcon.h"
#include "UI/DwmGlass.h"
#include "UI/Theme.h"

#include <commctrl.h>
#include <commdlg.h>
#include <windowsx.h>

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

namespace gg {

using Microsoft::WRL::ComPtr;

namespace {

constexpr wchar_t kSettingsClass[] = L"GGUsageSettingsGlassClass";

void drawText(
    ID2D1RenderTarget* rt,
    IDWriteFactory* dw,
    const std::string& utf8,
    D2D1_RECT_F rect,
    D2D1_COLOR_F color,
    float size = 12.0f,
    DWRITE_FONT_WEIGHT weight = DWRITE_FONT_WEIGHT_REGULAR,
    DWRITE_TEXT_ALIGNMENT align = DWRITE_TEXT_ALIGNMENT_LEADING,
    bool singleLine = true) {
    if (utf8.empty() || rect.right <= rect.left || rect.bottom <= rect.top) return;
    ComPtr<IDWriteTextFormat> fmt;
    if (FAILED(dw->CreateTextFormat(L"Segoe UI Variable Text", nullptr, weight,
                                    DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
                                    size, L"zh-CN", &fmt))) {
        if (FAILED(dw->CreateTextFormat(L"Microsoft YaHei UI", nullptr, weight,
                                        DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
                                        size, L"zh-CN", &fmt))) {
            return;
        }
    }
    fmt->SetTextAlignment(align);
    fmt->SetParagraphAlignment(singleLine ? DWRITE_PARAGRAPH_ALIGNMENT_CENTER : DWRITE_PARAGRAPH_ALIGNMENT_NEAR);
    if (singleLine) {
        fmt->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
        DWRITE_TRIMMING trim{DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0};
        ComPtr<IDWriteInlineObject> el;
        if (SUCCEEDED(dw->CreateEllipsisTrimmingSign(fmt.Get(), &el))) fmt->SetTrimming(&trim, el.Get());
    } else {
        fmt->SetWordWrapping(DWRITE_WORD_WRAPPING_WRAP);
    }

    std::wstring w = Formatting::toWide(utf8);
    ComPtr<ID2D1SolidColorBrush> b;
    if (SUCCEEDED(rt->CreateSolidColorBrush(color, &b))) {
        rt->DrawTextW(w.c_str(), static_cast<UINT32>(w.size()), fmt.Get(), rect, b.Get(),
                      D2D1_DRAW_TEXT_OPTIONS_CLIP);
    }
}

void fillRR(ID2D1RenderTarget* rt, D2D1_RECT_F r, float rad, D2D1_COLOR_F c) {
    ComPtr<ID2D1SolidColorBrush> b;
    if (SUCCEEDED(rt->CreateSolidColorBrush(c, &b))) {
        rt->FillRoundedRectangle(D2D1::RoundedRect(r, rad, rad), b.Get());
    }
}

void strokeRR(ID2D1RenderTarget* rt, D2D1_RECT_F r, float rad, D2D1_COLOR_F c, float w = 1.0f) {
    ComPtr<ID2D1SolidColorBrush> b;
    if (SUCCEEDED(rt->CreateSolidColorBrush(c, &b))) {
        rt->DrawRoundedRectangle(D2D1::RoundedRect(r, rad, rad), b.Get(), w);
    }
}

void drawToggleSwitch(
    ID2D1RenderTarget* rt,
    IDWriteFactory* dw,
    D2D1_RECT_F rowRect,
    const std::string& label,
    bool on,
    bool hovered) {
    fillRR(rt, rowRect, 8.0f, theme::rgba(1, 1, 1, hovered ? 0.09f : 0.042f));
    strokeRR(rt, rowRect, 8.0f, theme::rgba(1, 1, 1, hovered ? 0.16f : 0.07f), 0.75f);

    drawText(rt, dw, label, D2D1::RectF(rowRect.left + 9.0f, rowRect.top, rowRect.right - 44.0f, rowRect.bottom),
             theme::kTextPrimary, 11.4f, DWRITE_FONT_WEIGHT_REGULAR);

    float cy = (rowRect.top + rowRect.bottom) * 0.5f;
    D2D1_RECT_F track = D2D1::RectF(rowRect.right - 38.0f, cy - 8.5f, rowRect.right - 8.0f, cy + 8.5f);
    fillRR(rt, track, 8.5f, on ? theme::rgba(0.16f, 0.80f, 0.68f, 0.90f) : theme::rgba(1, 1, 1, 0.16f));
    strokeRR(rt, track, 8.5f, on ? theme::rgba(0.30f, 0.92f, 0.80f, 0.50f) : theme::rgba(1, 1, 1, 0.14f), 0.75f);

    float knobX = on ? (track.right - 8.5f) : (track.left + 8.5f);
    ComPtr<ID2D1SolidColorBrush> kb;
    if (SUCCEEDED(rt->CreateSolidColorBrush(theme::rgba(1, 1, 1, 0.96f), &kb))) {
        rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(knobX, cy), 6.2f, 6.2f), kb.Get());
    }
}

std::string getEditTextUtf8(HWND edit) {
    if (!edit) return {};
    int len = GetWindowTextLengthW(edit);
    if (len <= 0) return {};
    std::wstring buf(static_cast<size_t>(len + 1), L'\0');
    int got = GetWindowTextW(edit, buf.data(), len + 1);
    buf.resize(static_cast<size_t>(std::max(0, got)));
    return Formatting::toUtf8(buf);
}

} // namespace

void SettingsWindow::renderScene(
    ID2D1RenderTarget* rt,
    ID2D1Factory* d2dFactory,
    IDWriteFactory* dw,
    const UiSnapshot& snap,
    const std::string& cursorMsg,
    const std::string& agyMsg,
    const std::string& codexMsg,
    int hoveredId,
    bool screenshotPlaceholders,
    std::vector<SettingsHitZone>* outZones,
    D2D1_RECT_F* outCursorEditRect,
    D2D1_RECT_F* outAgyEditRect,
    D2D1_RECT_F* outCodexEditRect,
    D2D1_RECT_F* outSliderTrackRect) {
    if (outZones) outZones->clear();
    int nextId = 1;
    auto addZone = [&](SettingsHitZone::Kind kind, D2D1_RECT_F r, int val = 0) -> bool {
        int id = nextId++;
        if (outZones) outZones->push_back({kind, val, r, id});
        return hoveredId == id;
    };

    const auto& s = snap.settings;
    D2D1_RECT_F full = D2D1::RectF(0, 0, kDipWidth, kDipHeight);

    // Translucent obsidian glass background
    const D2D1_GRADIENT_STOP bgStops[2] = {
        {0.0f, theme::rgba(0.095f, 0.112f, 0.180f, screenshotPlaceholders ? 0.96f : 0.78f)},
        {1.0f, theme::rgba(0.055f, 0.065f, 0.112f, screenshotPlaceholders ? 0.98f : 0.86f)},
    };
    ComPtr<ID2D1GradientStopCollection> sc;
    if (SUCCEEDED(rt->CreateGradientStopCollection(bgStops, 2, &sc))) {
        ComPtr<ID2D1LinearGradientBrush> lb;
        if (SUCCEEDED(rt->CreateLinearGradientBrush(
                D2D1::LinearGradientBrushProperties({0, 0}, {kDipWidth, kDipHeight}), sc.Get(), &lb))) {
            rt->FillRectangle(full, lb.Get());
        }
    }

    // Top soft specular sheen
    const D2D1_GRADIENT_STOP topSp[2] = {
        {0.0f, theme::rgba(1, 1, 1, 0.10f)},
        {1.0f, theme::rgba(1, 1, 1, 0.0f)},
    };
    ComPtr<ID2D1GradientStopCollection> tsc;
    if (SUCCEEDED(rt->CreateGradientStopCollection(topSp, 2, &tsc))) {
        ComPtr<ID2D1LinearGradientBrush> tlb;
        if (SUCCEEDED(rt->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties({0, 0}, {0, 72.0f}), tsc.Get(), &tlb))) {
            rt->FillRectangle(D2D1::RectF(0, 0, kDipWidth, 72.0f), tlb.Get());
        }
    }

    float pad = 16.0f;
    float x0 = pad;
    float x1 = kDipWidth - pad;
    float w = x1 - x0;
    float y = 14.0f;

    // ---- HEADER ----
    BrandIcon::drawGGIcon(rt, d2dFactory, D2D1::RectF(x0, y + 1.0f, x0 + 28.0f, y + 29.0f));
    drawText(rt, dw, "GGUsage 偏好设置", D2D1::RectF(x0 + 36.0f, y, x1 - 40.0f, y + 18.0f),
             theme::kTextPrimary, 14.5f, DWRITE_FONT_WEIGHT_BOLD);
    drawText(rt, dw, "原生 Direct2D 液态玻璃 · Windows " GGUSAGE_VERSION_STR,
             D2D1::RectF(x0 + 36.0f, y + 18.0f, x1 - 40.0f, y + 32.0f), theme::kTextSecondary, 10.5f);

    D2D1_RECT_F closeR = D2D1::RectF(x1 - 26.0f, y + 3.0f, x1, y + 29.0f);
    bool hovClose = addZone(SettingsHitZone::Kind::Close, closeR);
    fillRR(rt, closeR, 7.0f, hovClose ? theme::rgba(0.95f, 0.30f, 0.36f, 0.38f) : theme::rgba(1, 1, 1, 0.065f));
    strokeRR(rt, closeR, 7.0f, theme::rgba(1, 1, 1, 0.10f), 0.75f);
    drawText(rt, dw, "✕", closeR, theme::kTextPrimary, 11.5f, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_CENTER);

    y += 40.0f;

    auto drawSegmented = [&](float topY, const std::string& label, const std::vector<std::string>& opts,
                             int selected, SettingsHitZone::Kind kind, const int* values = nullptr) -> float {
        drawText(rt, dw, label, D2D1::RectF(x0 + 12.0f, topY, x1 - 12.0f, topY + 15.0f),
                 theme::kTextSecondary, 10.8f, DWRITE_FONT_WEIGHT_SEMI_BOLD);
        float barY = topY + 18.0f;
        D2D1_RECT_F bar = D2D1::RectF(x0 + 12.0f, barY, x1 - 12.0f, barY + 26.0f);
        fillRR(rt, bar, 8.0f, theme::rgba(1, 1, 1, 0.05f));
        strokeRR(rt, bar, 8.0f, theme::rgba(1, 1, 1, 0.075f), 0.75f);

        float iw = (bar.right - bar.left) - 6.0f;
        float itemW = iw / static_cast<float>(opts.size());
        for (size_t i = 0; i < opts.size(); ++i) {
            D2D1_RECT_F ir = D2D1::RectF(bar.left + 3.0f + static_cast<float>(i) * itemW, bar.top + 3.0f,
                                         bar.left + 3.0f + static_cast<float>(i + 1) * itemW, bar.bottom - 3.0f);
            int value = values ? values[i] : static_cast<int>(i);
            bool hov = addZone(kind, ir, value);
            bool sel = (value == selected);
            if (sel) {
                fillRR(rt, ir, 6.0f, theme::rgba(0.28f, 0.56f, 0.96f, 0.32f));
                strokeRR(rt, ir, 6.0f, theme::rgba(0.45f, 0.72f, 1.00f, 0.42f), 0.75f);
            } else if (hov) {
                fillRR(rt, ir, 6.0f, theme::rgba(1, 1, 1, 0.07f));
            }
            drawText(rt, dw, opts[i], ir, sel ? theme::kTextPrimary : theme::kTextSecondary,
                     11.0f, sel ? DWRITE_FONT_WEIGHT_SEMI_BOLD : DWRITE_FONT_WEIGHT_REGULAR, DWRITE_TEXT_ALIGNMENT_CENTER);
        }
        return barY + 26.0f;
    };

    // ---- CARD 1: Floating HUD & Visuals ----
    D2D1_RECT_F card1 = D2D1::RectF(x0, y, x1, y + 506.0f);
    fillRR(rt, card1, 14.0f, theme::rgba(1, 1, 1, 0.048f));
    strokeRR(rt, card1, 14.0f, theme::rgba(1, 1, 1, 0.09f), 0.85f);

    float cy = card1.top + 11.0f;
    drawText(rt, dw, "悬浮窗与玻璃动效", D2D1::RectF(x0 + 12.0f, cy, x1 - 12.0f, cy + 18.0f),
             theme::kTextPrimary, 12.5f, DWRITE_FONT_WEIGHT_SEMI_BOLD);
    cy += 24.0f;

    const AgentOrder settingsOrder = normalizedAgentOrder(s.agentOrder);
    std::vector<std::string> displayModeLabels = {"全部"};
    int displayModeValues[5] = {
        static_cast<int>(HudDisplayMode::Both), 0, 0, 0,
        static_cast<int>(HudDisplayMode::TokensOnly),
    };
    for (int i = 0; i < 3; ++i) {
        displayModeLabels.push_back(agentDisplayName(settingsOrder.ids[i]));
        displayModeValues[i + 1] = static_cast<int>(displayModeForAgent(settingsOrder.ids[i]));
    }
    displayModeLabels.push_back("Token");
    cy = drawSegmented(cy, "悬浮胶囊显示", displayModeLabels,
                       static_cast<int>(s.displayMode), SettingsHitZone::Kind::DisplayMode, displayModeValues) + 9.0f;

    drawText(rt, dw, "Agent 显示顺序", D2D1::RectF(x0 + 12.0f, cy, x1 - 12.0f, cy + 15.0f),
             theme::kTextSecondary, 10.8f, DWRITE_FONT_WEIGHT_SEMI_BOLD);
    cy += 18.0f;
    for (int i = 0; i < 3; ++i) {
        D2D1_RECT_F row = D2D1::RectF(x0 + 12.0f, cy, x1 - 12.0f, cy + 26.0f);
        fillRR(rt, row, 8.0f, theme::rgba(1, 1, 1, 0.042f));
        strokeRR(rt, row, 8.0f, theme::rgba(1, 1, 1, 0.07f), 0.75f);
        drawText(rt, dw, std::to_string(i + 1) + "  " + agentDisplayName(settingsOrder.ids[i]),
                 D2D1::RectF(row.left + 9.0f, row.top, row.right - 72.0f, row.bottom),
                 theme::kTextPrimary, 11.4f, DWRITE_FONT_WEIGHT_REGULAR);

        D2D1_RECT_F upR = D2D1::RectF(row.right - 64.0f, row.top + 3.0f, row.right - 36.0f, row.bottom - 3.0f);
        D2D1_RECT_F downR = D2D1::RectF(row.right - 32.0f, row.top + 3.0f, row.right - 4.0f, row.bottom - 3.0f);
        bool canUp = i > 0;
        bool canDown = i < 2;
        bool hovUp = canUp && addZone(SettingsHitZone::Kind::AgentOrderUp, upR, i);
        bool hovDown = canDown && addZone(SettingsHitZone::Kind::AgentOrderDown, downR, i);
        fillRR(rt, upR, 6.0f, theme::rgba(1, 1, 1, canUp ? (hovUp ? 0.16f : 0.07f) : 0.03f));
        fillRR(rt, downR, 6.0f, theme::rgba(1, 1, 1, canDown ? (hovDown ? 0.16f : 0.07f) : 0.03f));
        drawText(rt, dw, "↑", upR, canUp ? theme::kTextPrimary : theme::kTextMuted, 12.0f,
                 DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_CENTER);
        drawText(rt, dw, "↓", downR, canDown ? theme::kTextPrimary : theme::kTextMuted, 12.0f,
                 DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_CENTER);
        cy += 28.0f;
    }
    cy += 9.0f;

    cy = drawSegmented(cy, "窗口玻璃材质", {"液态亚克力", "云母玻璃", "纯透磨砂"},
                       static_cast<int>(s.glassMaterial), SettingsHitZone::Kind::GlassMaterial) + 9.0f;

    cy = drawSegmented(cy, "动态动画与性能", {"极致动效", "轻量流畅", "极简节能"},
                       static_cast<int>(s.animationQuality), SettingsHitZone::Kind::AnimQuality) + 9.0f;

    // Opacity slider
    int pctOp = static_cast<int>(std::lround(s.glassOpacity * 100.0f));
    drawText(rt, dw, "玻璃不透明度", D2D1::RectF(x0 + 12.0f, cy, x0 + 140.0f, cy + 16.0f),
             theme::kTextSecondary, 10.8f, DWRITE_FONT_WEIGHT_SEMI_BOLD);
    drawText(rt, dw, std::to_string(pctOp) + "%", D2D1::RectF(x1 - 70.0f, cy, x1 - 12.0f, cy + 16.0f),
             theme::kGeminiEmerald, 11.2f, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_TRAILING);

    float trackY = cy + 25.0f;
    D2D1_RECT_F track = D2D1::RectF(x0 + 14.0f, trackY - 3.0f, x1 - 14.0f, trackY + 3.0f);
    D2D1_RECT_F trackHit = D2D1::RectF(track.left - 6.0f, trackY - 12.0f, track.right + 6.0f, trackY + 12.0f);
    addZone(SettingsHitZone::Kind::OpacitySlider, trackHit);
    if (outSliderTrackRect) *outSliderTrackRect = track;

    fillRR(rt, track, 3.0f, theme::rgba(1, 1, 1, 0.13f));
    float norm = std::clamp((s.glassOpacity - 0.38f) / (0.96f - 0.38f), 0.0f, 1.0f);
    float thumbX = track.left + (track.right - track.left) * norm;
    fillRR(rt, D2D1::RectF(track.left, track.top, thumbX, track.bottom), 3.0f, theme::kGeminiEmerald);

    ComPtr<ID2D1SolidColorBrush> thB;
    if (SUCCEEDED(rt->CreateSolidColorBrush(theme::rgba(1, 1, 1, 0.96f), &thB))) {
        rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(thumbX, trackY), 7.5f, 7.5f), thB.Get());
    }
    cy = trackY + 15.0f;

    // Refresh interval selector
    int refIdx = 1;
    if (s.refreshIntervalSec <= 30) refIdx = 0;
    else if (s.refreshIntervalSec <= 60) refIdx = 1;
    else if (s.refreshIntervalSec <= 120) refIdx = 2;
    else refIdx = 3;
    cy = drawSegmented(cy, "后台数据刷新间隔", {"30 秒", "1 分钟", "2 分钟", "5 分钟"},
                       refIdx, SettingsHitZone::Kind::RefreshInterval) + 11.0f;

    // 2x3 Toggle grid
    float colW = (w - 24.0f - 8.0f) * 0.5f;
    struct ToggleItem { const char* title; bool val; SettingsHitZone::Kind kind; };
    ToggleItem toggles[6] = {
        {"显示桌面悬浮窗", s.showFloatingHud, SettingsHitZone::Kind::ToggleShowHud},
        {"窗口始终置顶", s.alwaysOnTop, SettingsHitZone::Kind::ToggleTopmost},
        {"鼠标穿透锁定", s.clickThrough, SettingsHitZone::Kind::ToggleClickThrough},
        {"屏幕边缘吸附", s.snapToEdges, SettingsHitZone::Kind::ToggleSnap},
        {"启动时展开面板", s.startExpanded, SettingsHitZone::Kind::ToggleStartExpanded},
        {"开机自动启动", s.launchAtStartup, SettingsHitZone::Kind::ToggleStartup},
    };
    for (int i = 0; i < 6; ++i) {
        int col = i % 2;
        int row = i / 2;
        float tx = x0 + 12.0f + col * (colW + 8.0f);
        float ty = cy + row * 31.0f;
        D2D1_RECT_F tr = D2D1::RectF(tx, ty, tx + colW, ty + 26.0f);
        bool hov = addZone(toggles[i].kind, tr);
        drawToggleSwitch(rt, dw, tr, toggles[i].title, toggles[i].val, hov);
    }

    float grokCardY = card1.bottom + 10.0f;
    float geminiCardY = grokCardY;
    float gptCardY = grokCardY;
    float cardsCursor = card1.bottom + 10.0f;
    for (int i = 0; i < 3; ++i) {
        switch (settingsOrder.ids[i]) {
            case AgentId::Grok:
                grokCardY = cardsCursor;
                cardsCursor += 100.0f + 10.0f;
                break;
            case AgentId::Gemini:
                geminiCardY = cardsCursor;
                cardsCursor += 120.0f + 10.0f;
                break;
            case AgentId::Gpt:
                gptCardY = cardsCursor;
                cardsCursor += 90.0f + 10.0f;
                break;
        }
    }
    float lastCardBottom = cardsCursor - 10.0f;
    y = grokCardY;

    // ---- Grok token ----
    D2D1_RECT_F card2 = D2D1::RectF(x0, y, x1, y + 100.0f);
    fillRR(rt, card2, 14.0f, theme::rgba(1, 1, 1, 0.048f));
    strokeRR(rt, card2, 14.0f, theme::rgba(1, 1, 1, 0.09f), 0.85f);

    float c2y = card2.top + 10.0f;
    BrandIcon::drawCursorBadge(rt, d2dFactory, D2D1::RectF(x0 + 12.0f, c2y + 1.0f, x0 + 28.0f, c2y + 17.0f));
    drawText(rt, dw, "Grok Token（" + snap.cursorTokenSource + "）",
             D2D1::RectF(x0 + 34.0f, c2y, x1 - 12.0f, c2y + 18.0f),
             theme::kTextPrimary, 12.0f, DWRITE_FONT_WEIGHT_SEMI_BOLD);
    c2y += 23.0f;

    D2D1_RECT_F cEditR = D2D1::RectF(x0 + 12.0f, c2y, x1 - 12.0f, c2y + 26.0f);
    fillRR(rt, cEditR, 7.0f, theme::rgba(0.04f, 0.05f, 0.09f, 0.85f));
    strokeRR(rt, cEditR, 7.0f, theme::rgba(1, 1, 1, 0.16f), 0.85f);
    if (outCursorEditRect) *outCursorEditRect = D2D1::RectF(cEditR.left + 6.0f, cEditR.top + 4.0f, cEditR.right - 6.0f, cEditR.bottom - 4.0f);
    if (screenshotPlaceholders) {
        drawText(rt, dw, "粘贴 Grok accessToken（可选，默认自动读取）",
                 D2D1::RectF(cEditR.left + 8.0f, cEditR.top, cEditR.right - 8.0f, cEditR.bottom),
                 theme::kTextMuted, 11.0f);
    }
    c2y += 32.0f;

    D2D1_RECT_F saveTokR = D2D1::RectF(x0 + 12.0f, c2y, x0 + 116.0f, c2y + 24.0f);
    bool hSaveTok = addZone(SettingsHitZone::Kind::SaveCursorToken, saveTokR);
    fillRR(rt, saveTokR, 7.0f, theme::rgba(0.32f, 0.56f, 0.98f, hSaveTok ? 0.36f : 0.24f));
    strokeRR(rt, saveTokR, 7.0f, theme::rgba(0.45f, 0.70f, 1.0f, 0.38f), 0.75f);
    drawText(rt, dw, "加密保存 Token", saveTokR, theme::kTextPrimary, 11.0f, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_CENTER);

    D2D1_RECT_F clrTokR = D2D1::RectF(x0 + 124.0f, c2y, x0 + 224.0f, c2y + 24.0f);
    bool hClrTok = addZone(SettingsHitZone::Kind::ClearCursorToken, clrTokR);
    fillRR(rt, clrTokR, 7.0f, theme::rgba(1, 1, 1, hClrTok ? 0.14f : 0.07f));
    strokeRR(rt, clrTokR, 7.0f, theme::rgba(1, 1, 1, 0.11f), 0.75f);
    drawText(rt, dw, "自动读取本地", clrTokR, theme::kTextPrimary, 11.0f, DWRITE_FONT_WEIGHT_REGULAR, DWRITE_TEXT_ALIGNMENT_CENTER);

    if (!cursorMsg.empty()) {
        drawText(rt, dw, cursorMsg, D2D1::RectF(x0 + 232.0f, c2y, x1 - 10.0f, c2y + 24.0f),
                 theme::kGeminiEmerald, 10.4f);
    }

    y = geminiCardY;

    // ---- Gemini (Antigravity) data source ----
    D2D1_RECT_F card3 = D2D1::RectF(x0, y, x1, y + 120.0f);
    fillRR(rt, card3, 14.0f, theme::rgba(1, 1, 1, 0.048f));
    strokeRR(rt, card3, 14.0f, theme::rgba(1, 1, 1, 0.09f), 0.85f);

    float c3y = card3.top + 10.0f;
    BrandIcon::drawAntigravityBadge(rt, d2dFactory, D2D1::RectF(x0 + 12.0f, c3y + 1.0f, x0 + 28.0f, c3y + 17.0f));
    drawText(rt, dw, "Antigravity 2.0 数据源",
             D2D1::RectF(x0 + 34.0f, c3y, x0 + 190.0f, c3y + 18.0f),
             theme::kTextPrimary, 12.0f, DWRITE_FONT_WEIGHT_SEMI_BOLD);

    std::string agyStatus = snap.resolvedAgyPath
                                ? ("agy: " + Formatting::abbreviateHomePath(*snap.resolvedAgyPath))
                                : "agy CLI：未检测到";
    drawText(rt, dw, agyStatus, D2D1::RectF(x0 + 180.0f, c3y + 1.0f, x1 - 12.0f, c3y + 17.0f),
             theme::kTextSecondary, 10.2f, DWRITE_FONT_WEIGHT_REGULAR, DWRITE_TEXT_ALIGNMENT_TRAILING);
    c3y += 23.0f;

    D2D1_RECT_F aEditR = D2D1::RectF(x0 + 12.0f, c3y, x1 - 154.0f, c3y + 26.0f);
    fillRR(rt, aEditR, 7.0f, theme::rgba(0.04f, 0.05f, 0.09f, 0.85f));
    strokeRR(rt, aEditR, 7.0f, theme::rgba(1, 1, 1, 0.16f), 0.85f);
    if (outAgyEditRect) *outAgyEditRect = D2D1::RectF(aEditR.left + 6.0f, aEditR.top + 4.0f, aEditR.right - 6.0f, aEditR.bottom - 4.0f);
    if (screenshotPlaceholders) {
        drawText(rt, dw, s.customAgyPath.empty() ? "自定义 agy.exe 路径（留空自动发现）" : s.customAgyPath,
                 D2D1::RectF(aEditR.left + 8.0f, aEditR.top, aEditR.right - 8.0f, aEditR.bottom),
                 theme::kTextMuted, 10.6f);
    }

    D2D1_RECT_F browseR = D2D1::RectF(aEditR.right + 6.0f, c3y, aEditR.right + 50.0f, c3y + 26.0f);
    bool hBr = addZone(SettingsHitZone::Kind::BrowseAgyPath, browseR);
    fillRR(rt, browseR, 7.0f, theme::rgba(1, 1, 1, hBr ? 0.15f : 0.075f));
    strokeRR(rt, browseR, 7.0f, theme::rgba(1, 1, 1, 0.12f), 0.75f);
    drawText(rt, dw, "浏览", browseR, theme::kTextPrimary, 10.8f, DWRITE_FONT_WEIGHT_REGULAR, DWRITE_TEXT_ALIGNMENT_CENTER);

    D2D1_RECT_F saveAgyR = D2D1::RectF(browseR.right + 5.0f, c3y, browseR.right + 49.0f, c3y + 26.0f);
    bool hSa = addZone(SettingsHitZone::Kind::SaveAgyPath, saveAgyR);
    fillRR(rt, saveAgyR, 7.0f, theme::rgba(0.16f, 0.80f, 0.68f, hSa ? 0.34f : 0.22f));
    strokeRR(rt, saveAgyR, 7.0f, theme::rgba(0.24f, 0.88f, 0.76f, 0.36f), 0.75f);
    drawText(rt, dw, "保存", saveAgyR, theme::kTextPrimary, 10.8f, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_CENTER);

    D2D1_RECT_F rstAgyR = D2D1::RectF(saveAgyR.right + 5.0f, c3y, x1 - 12.0f, c3y + 26.0f);
    bool hRa = addZone(SettingsHitZone::Kind::ResetAgyPath, rstAgyR);
    fillRR(rt, rstAgyR, 7.0f, theme::rgba(1, 1, 1, hRa ? 0.15f : 0.075f));
    strokeRR(rt, rstAgyR, 7.0f, theme::rgba(1, 1, 1, 0.12f), 0.75f);
    drawText(rt, dw, "自动", rstAgyR, theme::kTextPrimary, 10.8f, DWRITE_FONT_WEIGHT_REGULAR, DWRITE_TEXT_ALIGNMENT_CENTER);

    c3y += 33.0f;

    D2D1_RECT_F cliRow = D2D1::RectF(x0 + 12.0f, c3y, x1 - 12.0f, c3y + 26.0f);
    bool hCli = addZone(SettingsHitZone::Kind::ToggleIncludeCli, cliRow);
    drawToggleSwitch(rt, dw, cliRow, "本地 Token 统计包含 CLI 会话 (~/.gemini/antigravity-cli)", s.includeCliTokens, hCli);

    if (!agyMsg.empty()) {
        drawText(rt, dw, agyMsg, D2D1::RectF(x0 + 14.0f, c3y + 28.0f, x1 - 12.0f, c3y + 44.0f),
                 theme::kGeminiEmerald, 10.4f);
    }

    y = gptCardY;

    // ---- CARD 4: GPT · Codex Data Source ----
    D2D1_RECT_F card4 = D2D1::RectF(x0, y, x1, y + 90.0f);
    fillRR(rt, card4, 14.0f, theme::rgba(1, 1, 1, 0.048f));
    strokeRR(rt, card4, 14.0f, theme::rgba(1, 1, 1, 0.09f), 0.85f);

    float c4y = card4.top + 10.0f;
    BrandIcon::drawGptBadge(rt, d2dFactory, D2D1::RectF(x0 + 12.0f, c4y + 1.0f, x0 + 28.0f, c4y + 17.0f));
    drawText(rt, dw, "GPT · Codex 订阅余额",
             D2D1::RectF(x0 + 34.0f, c4y, x0 + 188.0f, c4y + 18.0f),
             theme::kTextPrimary, 12.0f, DWRITE_FONT_WEIGHT_SEMI_BOLD);

    std::string codexStatus = snap.resolvedCodexAuthPath
                                  ? ("auth: " + Formatting::abbreviateHomePath(*snap.resolvedCodexAuthPath))
                                  : "Codex 登录：未检测到";
    drawText(rt, dw, codexStatus, D2D1::RectF(x0 + 184.0f, c4y + 1.0f, x1 - 12.0f, c4y + 17.0f),
             theme::kTextSecondary, 10.2f, DWRITE_FONT_WEIGHT_REGULAR, DWRITE_TEXT_ALIGNMENT_TRAILING);
    c4y += 23.0f;

    D2D1_RECT_F gEditR = D2D1::RectF(x0 + 12.0f, c4y, x1 - 154.0f, c4y + 26.0f);
    fillRR(rt, gEditR, 7.0f, theme::rgba(0.04f, 0.05f, 0.09f, 0.85f));
    strokeRR(rt, gEditR, 7.0f, theme::rgba(1, 1, 1, 0.16f), 0.85f);
    if (outCodexEditRect) *outCodexEditRect = D2D1::RectF(gEditR.left + 6.0f, gEditR.top + 4.0f, gEditR.right - 6.0f, gEditR.bottom - 4.0f);
    if (screenshotPlaceholders) {
        drawText(rt, dw, s.customCodexPath.empty() ? "自定义 .codex 目录或 auth.json（留空自动发现）" : s.customCodexPath,
                 D2D1::RectF(gEditR.left + 8.0f, gEditR.top, gEditR.right - 8.0f, gEditR.bottom),
                 theme::kTextMuted, 10.6f);
    }

    D2D1_RECT_F browseCodexR = D2D1::RectF(gEditR.right + 6.0f, c4y, gEditR.right + 50.0f, c4y + 26.0f);
    bool hBrC = addZone(SettingsHitZone::Kind::BrowseCodexPath, browseCodexR);
    fillRR(rt, browseCodexR, 7.0f, theme::rgba(1, 1, 1, hBrC ? 0.15f : 0.075f));
    strokeRR(rt, browseCodexR, 7.0f, theme::rgba(1, 1, 1, 0.12f), 0.75f);
    drawText(rt, dw, "浏览", browseCodexR, theme::kTextPrimary, 10.8f, DWRITE_FONT_WEIGHT_REGULAR, DWRITE_TEXT_ALIGNMENT_CENTER);

    D2D1_RECT_F saveCodexR = D2D1::RectF(browseCodexR.right + 5.0f, c4y, browseCodexR.right + 49.0f, c4y + 26.0f);
    bool hSaC = addZone(SettingsHitZone::Kind::SaveCodexPath, saveCodexR);
    fillRR(rt, saveCodexR, 7.0f, theme::rgba(0.16f, 0.82f, 0.65f, hSaC ? 0.34f : 0.22f));
    strokeRR(rt, saveCodexR, 7.0f, theme::rgba(0.24f, 0.90f, 0.74f, 0.36f), 0.75f);
    drawText(rt, dw, "保存", saveCodexR, theme::kTextPrimary, 10.8f, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_CENTER);

    D2D1_RECT_F rstCodexR = D2D1::RectF(saveCodexR.right + 5.0f, c4y, x1 - 12.0f, c4y + 26.0f);
    bool hRaC = addZone(SettingsHitZone::Kind::ResetCodexPath, rstCodexR);
    fillRR(rt, rstCodexR, 7.0f, theme::rgba(1, 1, 1, hRaC ? 0.15f : 0.075f));
    strokeRR(rt, rstCodexR, 7.0f, theme::rgba(1, 1, 1, 0.12f), 0.75f);
    drawText(rt, dw, "自动", rstCodexR, theme::kTextPrimary, 10.8f, DWRITE_FONT_WEIGHT_REGULAR, DWRITE_TEXT_ALIGNMENT_CENTER);

    c4y += 31.0f;
    if (!codexMsg.empty()) {
        drawText(rt, dw, codexMsg, D2D1::RectF(x0 + 14.0f, c4y, x1 - 12.0f, c4y + 16.0f),
                 theme::kGptMint, 10.4f);
    } else {
        drawText(rt, dw, "只读复用本机 Codex / ChatGPT 登录态查询订阅配额余额与本地 Token。",
                 D2D1::RectF(x0 + 14.0f, c4y, x1 - 12.0f, c4y + 16.0f),
                 theme::kTextMuted, 10.1f);
    }

    // Footer privacy notice
    drawText(rt, dw,
             "所有凭据仅加密存于本机 Windows 凭据管理器 / DPAPI；本地数据库均以只读方式访问。",
             D2D1::RectF(x0 + 2.0f, lastCardBottom + 8.0f, x1 - 2.0f, kDipHeight - 8.0f),
             theme::kTextMuted, 10.0f, DWRITE_FONT_WEIGHT_REGULAR, DWRITE_TEXT_ALIGNMENT_CENTER, true);
}

// =========================================================================
// Live Settings Window Implementation
// =========================================================================

SettingsWindow::SettingsWindow(AppState& state) : state_(state) {
    editBgBrush_ = CreateSolidBrush(RGB(12, 15, 26));
}

SettingsWindow::~SettingsWindow() {
    closeWindow();
    if (editFont_) DeleteObject(editFont_);
    if (editBgBrush_) DeleteObject(editBgBrush_);
}

void SettingsWindow::showOrFocus(HINSTANCE hInst) {
    cursorMessage_.clear();
    agyMessage_.clear();
    codexMessage_.clear();
    if (hwnd_ && IsWindow(hwnd_)) {
        if (editAgy_) {
            SetWindowTextW(editAgy_, Formatting::toWide(state_.settings().customAgyPath).c_str());
        }
        if (editCodex_) {
            SetWindowTextW(editCodex_, Formatting::toWide(state_.settings().customCodexPath).c_str());
        }
        ShowWindow(hwnd_, SW_SHOW);
        SetForegroundWindow(hwnd_);
        refreshFromState();
        return;
    }

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = staticWndProc;
    wc.hInstance = hInst;
    wc.hIcon = LoadIconW(hInst, MAKEINTRESOURCEW(101));
    wc.hIconSm = LoadIconW(hInst, MAKEINTRESOURCEW(101));
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = kSettingsClass;
    RegisterClassExW(&wc);

    D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, IID_PPV_ARGS(&d2dFactory_));
    DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                        reinterpret_cast<IUnknown**>(dwriteFactory_.GetAddressOf()));

    HMONITOR mon = MonitorFromPoint(POINT{0, 0}, MONITOR_DEFAULTTOPRIMARY);
    MONITORINFO mi{sizeof(mi)};
    GetMonitorInfoW(mon, &mi);

    // Create borderless modern Acrylic dialog window (WS_THICKFRAME + WM_NCCALCSIZE(0) enables true Win11 Acrylic)
    hwnd_ = CreateWindowExW(
        WS_EX_APPWINDOW,
        kSettingsClass,
        L"GGUsage 偏好设置",
        WS_POPUP | WS_THICKFRAME | WS_CLIPCHILDREN | WS_SYSMENU,
        0, 0,
        static_cast<int>(kDipWidth),
        static_cast<int>(kDipHeight),
        nullptr, nullptr, hInst, this);
    if (!hwnd_) return;

    UINT dpi = GetDpiForWindow(hwnd_);
    dpiScale_ = (dpi > 0) ? (static_cast<float>(dpi) / 96.0f) : 1.0f;

    int pw = static_cast<int>(std::ceil(kDipWidth * dpiScale_));
    int ph = static_cast<int>(std::ceil(kDipHeight * dpiScale_));
    int cx = mi.rcWork.left + (mi.rcWork.right - mi.rcWork.left - pw) / 2;
    int cy = std::max<int>(mi.rcWork.top, mi.rcWork.top + (mi.rcWork.bottom - mi.rcWork.top - ph) / 2);
    SetWindowPos(hwnd_, HWND_TOPMOST, cx, cy, pw, ph, SWP_SHOWWINDOW | SWP_FRAMECHANGED);

    DwmGlass::applySettingsBackdrop(hwnd_, state_.settings().glassMaterial);

    // Native dark EDIT controls for seamless Chinese IME, paste, and password masking
    editCursor_ = CreateWindowExW(
        0, L"EDIT", L"",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL | ES_PASSWORD,
        0, 0, 100, 20, hwnd_, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kIdCursorEdit)), hInst, nullptr);
    SendMessageW(editCursor_, EM_SETCUEBANNER, TRUE,
                 reinterpret_cast<LPARAM>(L"粘贴 Grok accessToken（可选，默认自动读取）"));

    editAgy_ = CreateWindowExW(
        0, L"EDIT", Formatting::toWide(state_.settings().customAgyPath).c_str(),
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL,
        0, 0, 100, 20, hwnd_, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kIdAgyEdit)), hInst, nullptr);
    SendMessageW(editAgy_, EM_SETCUEBANNER, TRUE,
                 reinterpret_cast<LPARAM>(L"自定义 agy.exe 路径（留空自动发现）"));

    editCodex_ = CreateWindowExW(
        0, L"EDIT", Formatting::toWide(state_.settings().customCodexPath).c_str(),
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL,
        0, 0, 100, 20, hwnd_, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kIdCodexEdit)), hInst, nullptr);
    SendMessageW(editCodex_, EM_SETCUEBANNER, TRUE,
                 reinterpret_cast<LPARAM>(L"自定义 .codex 目录或 auth.json（留空自动发现）"));

    updateEditFonts();
    ensureRenderTarget();
    render();
    layoutNativeEdits();
    SetForegroundWindow(hwnd_);
}

void SettingsWindow::closeWindow() {
    if (hwnd_ && IsWindow(hwnd_)) {
        DestroyWindow(hwnd_);
    }
    hwnd_ = nullptr;
    editCursor_ = nullptr;
    editAgy_ = nullptr;
    editCodex_ = nullptr;
    renderTarget_.Reset();
}

void SettingsWindow::refreshFromState() {
    if (!hwnd_ || !IsWindow(hwnd_)) return;
    DwmGlass::applySettingsBackdrop(hwnd_, state_.settings().glassMaterial);
    render();
}

void SettingsWindow::updateEditFonts() {
    if (editFont_) DeleteObject(editFont_);
    int heightPx = -static_cast<int>(std::lround(11.5f * dpiScale_));
    editFont_ = CreateFontW(
        heightPx, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
        DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
    if (editCursor_) SendMessageW(editCursor_, WM_SETFONT, reinterpret_cast<WPARAM>(editFont_), TRUE);
    if (editAgy_) SendMessageW(editAgy_, WM_SETFONT, reinterpret_cast<WPARAM>(editFont_), TRUE);
    if (editCodex_) SendMessageW(editCodex_, WM_SETFONT, reinterpret_cast<WPARAM>(editFont_), TRUE);
}

bool SettingsWindow::ensureRenderTarget() {
    if (!hwnd_ || !d2dFactory_) return false;
    if (renderTarget_) return true;
    RECT rc{};
    GetClientRect(hwnd_, &rc);
    D2D1_SIZE_U sz = D2D1::SizeU(std::max<UINT>(1, rc.right - rc.left), std::max<UINT>(1, rc.bottom - rc.top));
    D2D1_RENDER_TARGET_PROPERTIES props = D2D1::RenderTargetProperties(
        D2D1_RENDER_TARGET_TYPE_DEFAULT,
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED),
        96.0f * dpiScale_, 96.0f * dpiScale_);
    D2D1_HWND_RENDER_TARGET_PROPERTIES hprops = D2D1::HwndRenderTargetProperties(hwnd_, sz);
    HRESULT hr = d2dFactory_->CreateHwndRenderTarget(props, hprops, &renderTarget_);
    if (SUCCEEDED(hr)) {
        renderTarget_->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
    }
    return SUCCEEDED(hr);
}

void SettingsWindow::layoutNativeEdits() {
    if (!hwnd_ || !d2dFactory_ || !dwriteFactory_) return;
    // Render pass already calculates exact rects, or compute them directly
    if (!renderTarget_) ensureRenderTarget();
    if (!renderTarget_) return;
    render();
}

void SettingsWindow::render() {
    if (!ensureRenderTarget()) return;
    RECT rc{};
    GetClientRect(hwnd_, &rc);
    D2D1_SIZE_U sz = D2D1::SizeU(std::max<UINT>(1, rc.right - rc.left), std::max<UINT>(1, rc.bottom - rc.top));
    renderTarget_->Resize(sz);
    renderTarget_->SetDpi(96.0f * dpiScale_, 96.0f * dpiScale_);

    auto snap = state_.snapshot();
    D2D1_RECT_F cursorEditR{}, agyEditR{}, codexEditR{};

    renderTarget_->BeginDraw();
    renderTarget_->Clear(D2D1::ColorF(0, 0, 0, 0));
    renderScene(renderTarget_.Get(), d2dFactory_.Get(), dwriteFactory_.Get(), snap,
                cursorMessage_, agyMessage_, codexMessage_, hoveredId_, false,
                &zones_, &cursorEditR, &agyEditR, &codexEditR, &sliderTrackRect_);
    HRESULT hr = renderTarget_->EndDraw();
    if (hr == D2DERR_RECREATE_TARGET) {
        renderTarget_.Reset();
    }

    auto moveEdit = [&](HWND edit, D2D1_RECT_F dipR) {
        if (!edit || dipR.right <= dipR.left) return;
        int x = static_cast<int>(std::lround(dipR.left * dpiScale_));
        int y = static_cast<int>(std::lround(dipR.top * dpiScale_));
        int w = static_cast<int>(std::lround((dipR.right - dipR.left) * dpiScale_));
        int h = static_cast<int>(std::lround((dipR.bottom - dipR.top) * dpiScale_));
        RECT cur{};
        GetWindowRect(edit, &cur);
        MapWindowPoints(HWND_DESKTOP, hwnd_, reinterpret_cast<LPPOINT>(&cur), 2);
        if (cur.left != x || cur.top != y || (cur.right - cur.left) != w || (cur.bottom - cur.top) != h) {
            MoveWindow(edit, x, y, w, h, TRUE);
        }
    };
    moveEdit(editCursor_, cursorEditR);
    moveEdit(editAgy_, agyEditR);
    moveEdit(editCodex_, codexEditR);
}

void SettingsWindow::updateOpacityFromDipX(float dipX) {
    float w = sliderTrackRect_.right - sliderTrackRect_.left;
    if (w <= 1.0f) return;
    float norm = std::clamp((dipX - sliderTrackRect_.left) / w, 0.0f, 1.0f);
    float op = 0.38f + norm * (0.96f - 0.38f);
    auto s = state_.settings();
    if (std::abs(s.glassOpacity - op) >= 0.005f) {
        s.glassOpacity = op;
        state_.updateSettings(s, true);
        render();
    }
}

void SettingsWindow::browseForAgyExe() {
    wchar_t fileBuf[MAX_PATH * 2]{};
    OPENFILENAMEW ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = hwnd_;
    ofn.lpstrFilter = L"Antigravity CLI (agy.exe)\0agy.exe;*.exe\0所有文件 (*.*)\0*.*\0";
    ofn.lpstrFile = fileBuf;
    ofn.nMaxFile = static_cast<DWORD>(std::size(fileBuf));
    ofn.lpstrTitle = L"选择 agy.exe 路径";
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
    if (GetOpenFileNameW(&ofn)) {
        SetWindowTextW(editAgy_, fileBuf);
        agyMessage_ = state_.saveCustomAgyPath(Formatting::toUtf8(fileBuf));
        render();
    }
}

void SettingsWindow::browseForCodexAuth() {
    wchar_t fileBuf[MAX_PATH * 2]{};
    OPENFILENAMEW ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = hwnd_;
    ofn.lpstrFilter = L"Codex Auth (auth.json)\0auth.json;*.json\0所有文件 (*.*)\0*.*\0";
    ofn.lpstrFile = fileBuf;
    ofn.nMaxFile = static_cast<DWORD>(std::size(fileBuf));
    ofn.lpstrTitle = L"选择 Codex auth.json 文件";
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
    if (GetOpenFileNameW(&ofn)) {
        SetWindowTextW(editCodex_, fileBuf);
        codexMessage_ = state_.saveCustomCodexPath(Formatting::toUtf8(fileBuf));
        render();
    }
}

void SettingsWindow::handleZoneClick(const SettingsHitZone& z) {
    auto s = state_.settings();
    switch (z.kind) {
        case SettingsHitZone::Kind::Close:
            closeWindow();
            return;
        case SettingsHitZone::Kind::DisplayMode:
            s.displayMode = static_cast<HudDisplayMode>(z.value);
            state_.updateSettings(s, true);
            break;
        case SettingsHitZone::Kind::AgentOrderUp:
            if (!s.agentOrder.isValid()) s.agentOrder = AgentOrder{};
            s.agentOrder.moveIndex(z.value, -1);
            state_.updateSettings(s, true);
            break;
        case SettingsHitZone::Kind::AgentOrderDown:
            if (!s.agentOrder.isValid()) s.agentOrder = AgentOrder{};
            s.agentOrder.moveIndex(z.value, 1);
            state_.updateSettings(s, true);
            break;
        case SettingsHitZone::Kind::GlassMaterial:
            s.glassMaterial = static_cast<GlassMaterial>(z.value);
            state_.updateSettings(s, true);
            DwmGlass::applySettingsBackdrop(hwnd_, s.glassMaterial);
            break;
        case SettingsHitZone::Kind::AnimQuality:
            s.animationQuality = static_cast<AnimationQuality>(z.value);
            state_.updateSettings(s, true);
            break;
        case SettingsHitZone::Kind::RefreshInterval: {
            static constexpr int kIntervals[4] = {30, 60, 120, 300};
            s.refreshIntervalSec = kIntervals[std::clamp(z.value, 0, 3)];
            state_.updateSettings(s, true);
            break;
        }
        case SettingsHitZone::Kind::ToggleShowHud:
            s.showFloatingHud = !s.showFloatingHud;
            state_.updateSettings(s, true);
            break;
        case SettingsHitZone::Kind::ToggleTopmost:
            s.alwaysOnTop = !s.alwaysOnTop;
            state_.updateSettings(s, true);
            break;
        case SettingsHitZone::Kind::ToggleClickThrough:
            s.clickThrough = !s.clickThrough;
            state_.updateSettings(s, true);
            break;
        case SettingsHitZone::Kind::ToggleSnap:
            s.snapToEdges = !s.snapToEdges;
            state_.updateSettings(s, true);
            break;
        case SettingsHitZone::Kind::ToggleStartExpanded:
            s.startExpanded = !s.startExpanded;
            state_.updateSettings(s, true);
            break;
        case SettingsHitZone::Kind::ToggleStartup:
            s.launchAtStartup = !s.launchAtStartup;
            state_.updateSettings(s, true);
            break;
        case SettingsHitZone::Kind::ToggleIncludeCli:
            s.includeCliTokens = !s.includeCliTokens;
            state_.updateSettings(s, true);
            break;
        case SettingsHitZone::Kind::SaveCursorToken: {
            std::string tok = getEditTextUtf8(editCursor_);
            cursorMessage_ = state_.saveManualCursorToken(tok);
            if (cursorMessage_.find("✓") != std::string::npos) {
                SetWindowTextW(editCursor_, L"");
            }
            break;
        }
        case SettingsHitZone::Kind::ClearCursorToken:
            cursorMessage_ = state_.clearManualCursorToken();
            SetWindowTextW(editCursor_, L"");
            break;
        case SettingsHitZone::Kind::BrowseAgyPath:
            browseForAgyExe();
            return;
        case SettingsHitZone::Kind::SaveAgyPath: {
            std::string p = getEditTextUtf8(editAgy_);
            agyMessage_ = state_.saveCustomAgyPath(p);
            break;
        }
        case SettingsHitZone::Kind::ResetAgyPath:
            SetWindowTextW(editAgy_, L"");
            agyMessage_ = state_.resetCustomAgyPath();
            break;
        case SettingsHitZone::Kind::BrowseCodexPath:
            browseForCodexAuth();
            return;
        case SettingsHitZone::Kind::SaveCodexPath: {
            std::string p = getEditTextUtf8(editCodex_);
            codexMessage_ = state_.saveCustomCodexPath(p);
            break;
        }
        case SettingsHitZone::Kind::ResetCodexPath:
            SetWindowTextW(editCodex_, L"");
            codexMessage_ = state_.resetCustomCodexPath();
            break;
        default:
            return;
    }
    render();
}

LRESULT CALLBACK SettingsWindow::staticWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    SettingsWindow* self = nullptr;
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
        self = static_cast<SettingsWindow*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        self->hwnd_ = hwnd;
    } else {
        self = reinterpret_cast<SettingsWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }
    if (self) return self->wndProc(msg, wParam, lParam);
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

LRESULT SettingsWindow::wndProc(UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        case WM_NCCALCSIZE:
            if (wParam == TRUE) return 0;
            break;

        case WM_NCHITTEST:
            return HTCLIENT;

        case WM_ERASEBKGND:
            return 1;

        case WM_PAINT: {
            PAINTSTRUCT ps{};
            BeginPaint(hwnd_, &ps);
            render();
            EndPaint(hwnd_, &ps);
            return 0;
        }

        case WM_CTLCOLOREDIT: {
            HDC hdc = reinterpret_cast<HDC>(wParam);
            SetTextColor(hdc, RGB(238, 242, 255));
            SetBkColor(hdc, RGB(12, 15, 26));
            return reinterpret_cast<LRESULT>(editBgBrush_);
        }

        case WM_MOUSEMOVE: {
            if (!trackingMouse_) {
                TRACKMOUSEEVENT tme{sizeof(tme), TME_LEAVE, hwnd_, 0};
                TrackMouseEvent(&tme);
                trackingMouse_ = true;
            }
            float dx = static_cast<float>(GET_X_LPARAM(lParam)) / dpiScale_;
            float dy = static_cast<float>(GET_Y_LPARAM(lParam)) / dpiScale_;

            if (draggingSlider_) {
                updateOpacityFromDipX(dx);
                return 0;
            }
            if (draggingTitle_) {
                POINT cur{};
                GetCursorPos(&cur);
                SetWindowPos(hwnd_, nullptr,
                             dragStartWin_.x + (cur.x - dragStartScreen_.x),
                             dragStartWin_.y + (cur.y - dragStartScreen_.y),
                             0, 0, SWP_NOSIZE | SWP_NOZORDER);
                return 0;
            }

            int nextHover = -1;
            for (const auto& z : zones_) {
                if (dx >= z.rect.left && dx <= z.rect.right && dy >= z.rect.top && dy <= z.rect.bottom) {
                    nextHover = z.id;
                    break;
                }
            }
            if (nextHover != hoveredId_) {
                hoveredId_ = nextHover;
                SetCursor(LoadCursorW(nullptr, (hoveredId_ != -1) ? IDC_HAND : IDC_ARROW));
                render();
            }
            return 0;
        }

        case WM_MOUSELEAVE:
            trackingMouse_ = false;
            if (hoveredId_ != -1) {
                hoveredId_ = -1;
                render();
            }
            return 0;

        case WM_LBUTTONDOWN: {
            float dx = static_cast<float>(GET_X_LPARAM(lParam)) / dpiScale_;
            float dy = static_cast<float>(GET_Y_LPARAM(lParam)) / dpiScale_;
            for (const auto& z : zones_) {
                if (dx >= z.rect.left && dx <= z.rect.right && dy >= z.rect.top && dy <= z.rect.bottom) {
                    if (z.kind == SettingsHitZone::Kind::OpacitySlider) {
                        draggingSlider_ = true;
                        SetCapture(hwnd_);
                        updateOpacityFromDipX(dx);
                    } else {
                        handleZoneClick(z);
                    }
                    return 0;
                }
            }
            // Allow dragging window by header or empty space
            draggingTitle_ = true;
            GetCursorPos(&dragStartScreen_);
            RECT rc{};
            GetWindowRect(hwnd_, &rc);
            dragStartWin_ = {rc.left, rc.top};
            SetCapture(hwnd_);
            return 0;
        }

        case WM_LBUTTONUP:
            if (draggingSlider_ || draggingTitle_) {
                draggingSlider_ = false;
                draggingTitle_ = false;
                ReleaseCapture();
            }
            return 0;

        case WM_CAPTURECHANGED:
            draggingSlider_ = false;
            draggingTitle_ = false;
            return 0;

        case WM_KEYDOWN:
            if (wParam == VK_ESCAPE) {
                closeWindow();
                return 0;
            }
            break;

        case WM_DPICHANGED: {
            UINT newDpi = HIWORD(wParam);
            dpiScale_ = (newDpi > 0) ? (static_cast<float>(newDpi) / 96.0f) : 1.0f;
            int pw = static_cast<int>(std::ceil(kDipWidth * dpiScale_));
            int ph = static_cast<int>(std::ceil(kDipHeight * dpiScale_));
            auto* sug = reinterpret_cast<RECT*>(lParam);
            SetWindowPos(hwnd_, nullptr, sug ? sug->left : 0, sug ? sug->top : 0, pw, ph, SWP_NOZORDER);
            updateEditFonts();
            render();
            return 0;
        }

        case WM_CLOSE:
            closeWindow();
            return 0;

        case WM_DESTROY:
            hwnd_ = nullptr;
            editCursor_ = nullptr;
            editAgy_ = nullptr;
            editCodex_ = nullptr;
            renderTarget_.Reset();
            return 0;
    }
    return DefWindowProcW(hwnd_, msg, wParam, lParam);
}

} // namespace gg
