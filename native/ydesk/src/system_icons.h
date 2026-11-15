// YDesk's own dock tiles, drawn in code (original artwork): the Windows
// button (opens Start, like Finder sits first on a Mac dock) and Apps.
#pragma once

#include "gpu.h"

namespace ydesk {

inline void FillTile(ID2D1DeviceContext* dc, float size, D2D1_COLOR_F top, D2D1_COLOR_F bottom) {
    D2D1_GRADIENT_STOP stops[] = {{0.0f, top}, {1.0f, bottom}};
    winrt::com_ptr<ID2D1GradientStopCollection> collection;
    dc->CreateGradientStopCollection(stops, 2, collection.put());
    winrt::com_ptr<ID2D1LinearGradientBrush> brush;
    dc->CreateLinearGradientBrush({D2D1::Point2F(0, 0), D2D1::Point2F(0, size)}, collection.get(), brush.put());
    float inset = size * 0.04f, radius = size * 0.225f;
    D2D1_ROUNDED_RECT tile{D2D1::RectF(inset, inset, size - inset, size - inset), radius, radius};
    dc->FillRoundedRectangle(tile, brush.get());
    // A faint light edge, like the glass around it.
    winrt::com_ptr<ID2D1SolidColorBrush> edge;
    dc->CreateSolidColorBrush(D2D1::ColorF(1, 1, 1, 0.22f), edge.put());
    dc->DrawRoundedRectangle(tile, edge.get(), std::max(1.0f, size / 96));
}

// The Windows logo exactly as the Start button shows it: four panes in one
// light-to-deep blue sweep, no tile behind it.
inline wuc::CompositionDrawingSurface DrawStartTile(Gpu const& gpu, int px) {
    auto surface = gpu.NewSurface(px, px);
    float s = static_cast<float>(px);
    gpu.Paint(surface, [&](ID2D1DeviceContext* dc) {
        float logo = s * 0.74f, gap = logo * 0.055f, pane = (logo - gap) / 2, r = logo * 0.02f;
        float x0 = (s - logo) / 2, y0 = (s - logo) / 2;
        D2D1_GRADIENT_STOP stops[] = {{0.0f, D2D1::ColorF(0.49f, 0.85f, 1.0f)}, {0.55f, D2D1::ColorF(0.13f, 0.57f, 0.92f)},
                                      {1.0f, D2D1::ColorF(0.02f, 0.38f, 0.78f)}};
        winrt::com_ptr<ID2D1GradientStopCollection> collection;
        dc->CreateGradientStopCollection(stops, 3, collection.put());
        winrt::com_ptr<ID2D1LinearGradientBrush> blue;
        dc->CreateLinearGradientBrush({D2D1::Point2F(x0, y0), D2D1::Point2F(x0 + logo, y0 + logo)}, collection.get(), blue.put());
        for (int row = 0; row < 2; row++) {
            for (int col = 0; col < 2; col++) {
                float x = x0 + col * (pane + gap), y = y0 + row * (pane + gap);
                dc->FillRoundedRectangle({D2D1::RectF(x, y, x + pane, y + pane), r, r}, blue.get());
            }
        }
    });
    return surface;
}

// One pane of the Windows logo (0 top-left, 1 top-right, 2 bottom-left,
// 3 bottom-right) on a full-size transparent surface, in the logo's shared
// light-to-deep blue sweep: the four panes laid over each other are the logo,
// and each can move on its own (the press animation). Also where its centre is.
inline float StartPaneCenter(int pane, bool y) {
    float logo = 0.74f, gap = logo * 0.055f, size = (logo - gap) / 2, origin = (1 - logo) / 2;
    int index = y ? pane / 2 : pane % 2;
    return origin + index * (size + gap) + size / 2;
}
inline wuc::CompositionDrawingSurface DrawStartPane(Gpu const& gpu, int px, int pane) {
    auto surface = gpu.NewSurface(px, px);
    float s = static_cast<float>(px);
    gpu.Paint(surface, [&](ID2D1DeviceContext* dc) {
        float logo = s * 0.74f, gap = logo * 0.055f, size = (logo - gap) / 2, r = logo * 0.02f;
        float x0 = (s - logo) / 2, y0 = (s - logo) / 2;
        D2D1_GRADIENT_STOP stops[] = {{0.0f, D2D1::ColorF(0.49f, 0.85f, 1.0f)}, {0.55f, D2D1::ColorF(0.13f, 0.57f, 0.92f)},
                                      {1.0f, D2D1::ColorF(0.02f, 0.38f, 0.78f)}};
        winrt::com_ptr<ID2D1GradientStopCollection> collection;
        dc->CreateGradientStopCollection(stops, 3, collection.put());
        winrt::com_ptr<ID2D1LinearGradientBrush> blue;
        dc->CreateLinearGradientBrush({D2D1::Point2F(x0, y0), D2D1::Point2F(x0 + logo, y0 + logo)}, collection.get(), blue.put());
        float x = x0 + (pane % 2) * (size + gap), y = y0 + (pane / 2) * (size + gap);
        dc->FillRoundedRectangle({D2D1::RectF(x, y, x + size, y + size), r, r}, blue.get());
    });
    return surface;
}

inline wuc::CompositionDrawingSurface DrawAppsTile(Gpu const& gpu, int px) {
    auto surface = gpu.NewSurface(px, px);
    float s = static_cast<float>(px);
    gpu.Paint(surface, [&](ID2D1DeviceContext* dc) {
        FillTile(dc, s, D2D1::ColorF(0.95f, 0.96f, 1.0f, 0.94f), D2D1::ColorF(0.80f, 0.85f, 0.95f, 0.94f));
        D2D1_COLOR_F colors[9] = {
            D2D1::ColorF(0.33f, 0.56f, 0.98f), D2D1::ColorF(0.22f, 0.78f, 0.74f), D2D1::ColorF(0.58f, 0.45f, 0.95f),
            D2D1::ColorF(0.98f, 0.52f, 0.45f), D2D1::ColorF(0.98f, 0.76f, 0.30f), D2D1::ColorF(0.36f, 0.80f, 0.45f),
            D2D1::ColorF(0.96f, 0.45f, 0.70f), D2D1::ColorF(0.35f, 0.72f, 0.98f), D2D1::ColorF(0.40f, 0.42f, 0.88f)};
        float cell = s * 0.155f, gap = s * 0.06f, r = s * 0.045f;
        float origin = (s - 3 * cell - 2 * gap) / 2;
        for (int i = 0; i < 9; i++) {
            winrt::com_ptr<ID2D1SolidColorBrush> brush;
            dc->CreateSolidColorBrush(colors[i], brush.put());
            float x = origin + (i % 3) * (cell + gap), y = origin + (i / 3) * (cell + gap);
            dc->FillRoundedRectangle({D2D1::RectF(x, y, x + cell, y + cell), r, r}, brush.get());
        }
    });
    return surface;
}

// A frosted tile with one Segoe Fluent Icons glyph (quick settings, notifications).
inline wuc::CompositionDrawingSurface DrawGlyphTile(Gpu const& gpu, int px, wchar_t const* glyph, D2D1_COLOR_F top, D2D1_COLOR_F bottom) {
    auto surface = gpu.NewSurface(px, px);
    float s = static_cast<float>(px);
    gpu.Paint(surface, [&](ID2D1DeviceContext* dc) {
        FillTile(dc, s, top, bottom);
        winrt::com_ptr<IDWriteTextFormat> format;
        if (FAILED(gpu.DWrite()->CreateTextFormat(L"Segoe Fluent Icons", nullptr, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL,
                                                  DWRITE_FONT_STRETCH_NORMAL, s * 0.44f, L"", format.put()))) return;
        format->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        format->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        winrt::com_ptr<ID2D1SolidColorBrush> white;
        dc->CreateSolidColorBrush(D2D1::ColorF(1, 1, 1, 0.95f), white.put());
        dc->DrawTextW(glyph, static_cast<UINT32>(wcslen(glyph)), format.get(), D2D1::RectF(0, 0, s, s), white.get());
    });
    return surface;
}

}  // namespace ydesk
