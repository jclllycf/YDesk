// The status bar's own icons, drawn as geometry with round caps and joins
// (user 2026-11-24, after the Mac menu bar: rounder icons; Segoe Fluent Icons'
// outlines are hairlines with square ends). Each icon has a fixed box in dips,
// the same for all of its states, so the bar does not move as a level changes.
// Unlit steps (Wi-Fi arcs, speaker waves, signal bars) stay faintly visible,
// as the Mac's variable icons do.
#pragma once

#include <d2d1_1.h>
#include <d2d1_1helper.h>
#include <winrt/base.h>

#include <algorithm>
#include <cmath>
#include <numbers>

namespace ydesk {

enum class BarIcon { TaskManager, Folder, More, Wifi, Ethernet, Cellular, Offline, Globe, Speaker, Battery, Play, Pause, Up, Down };

struct BarIconState {
    BarIcon icon = BarIcon::Globe;
    // Wifi: lit arcs 0..3; Cellular: lit bars 0..4; Speaker: waves 0..3, -1 muted, -2 no output; Battery: percent.
    int level = 0;
    bool charging = false;
};

// macOS 26's menu bar (user, 2026-11-29, with two reference screenshots): the bar has no background, and its symbols are a
// size larger and bolder. Every icon is drawn at kBarIconScale and its strokes at kBarIconWeight.
inline constexpr float kBarIconScale = 1.06f, kBarIconWeight = 0.92f;  // (2026-11-29 later: the reference's symbols are not heavy)

// The icon's box in dips (width, height).
inline D2D1_SIZE_F BarIconBoxBase(BarIcon icon) {
    switch (icon) {
        case BarIcon::Battery: return {25.0f, 12.0f};
        case BarIcon::More: return {11.0f, 14.0f};
        case BarIcon::Up:
        case BarIcon::Down: return {9.0f, 14.0f};
        case BarIcon::Speaker: return {18.0f, 16.0f};
        case BarIcon::Wifi:
        case BarIcon::Offline: return {17.0f, 16.0f};
        case BarIcon::Ethernet: return {18.0f, 16.0f};
        case BarIcon::Folder: return {17.0f, 15.0f};
        case BarIcon::Play:
        case BarIcon::Pause: return {14.0f, 14.0f};
        default: return {16.0f, 16.0f};
    }
}
inline D2D1_SIZE_F BarIconBox(BarIcon icon) {
    auto b = BarIconBoxBase(icon);
    return {b.width * kBarIconScale, b.height * kBarIconScale};
}

// Windows' Wi-Fi signal (0..5 bars) as lit arcs over the always-lit dot.
inline int WifiArcs(int bars) { return std::clamp(bars - 1, 0, 3); }
// Mobile signal (0..5 bars) as lit bars of four.
inline int CellularBars(int bars) { return std::clamp((std::clamp(bars, 0, 5) * 4 + 4) / 5, 0, 4); }
inline int SpeakerWaves(int volume, bool muted) {
    if (volume < 0) return -2;
    if (muted || volume == 0) return -1;
    return volume < 34 ? 1 : volume < 67 ? 2 : 3;
}
// The share of the battery's inner bar that is filled; any charge keeps a sliver.
inline float BatteryFill(int percent) {
    if (percent <= 0) return 0;
    return std::max(0.1f, std::min(percent, 100) / 100.0f);
}
inline bool BatteryLow(int percent, bool charging) { return !charging && percent >= 0 && percent <= 20; }

// Draws one icon into a surface already cleared (Gpu::Paint), in dips times `scale`.
class BarIconPainter {
public:
    BarIconPainter(ID2D1DeviceContext* dc, float scale, D2D1_COLOR_F ink) : m_dc(dc), m_ink(ink) {
        dc->GetFactory(m_factory.put());
        D2D1_MATRIX_3X2_F base{};
        dc->GetTransform(&base);
        dc->SetTransform(D2D1::Matrix3x2F::Scale(scale * kBarIconScale, scale * kBarIconScale) * base);
        dc->SetAntialiasMode(D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
        m_factory->CreateStrokeStyle(D2D1::StrokeStyleProperties(D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND,
                                                                 D2D1_LINE_JOIN_ROUND), nullptr, 0, m_round.put());
    }

    // Where what was painted starts and ends, in dips of the (scaled) box: the bar spaces what is seen, not the boxes.
    float InkLeft() const { return m_left > m_right ? 0 : std::max(0.0f, m_left * kBarIconScale); }
    float InkRight() const { return m_left > m_right ? 0 : m_right * kBarIconScale; }

    void Paint(BarIconState const& s) {
        switch (s.icon) {
            case BarIcon::TaskManager: {
                Stroke(RoundRect(1.3f, 1.3f, 14.7f, 14.7f, 4.0f).get(), 1.45f);
                D2D1_POINT_2F pulse[] = {{3.7f, 8.6f}, {5.6f, 8.6f}, {6.9f, 5.3f}, {9.1f, 11.3f}, {10.4f, 8.6f}, {12.3f, 8.6f}};
                Stroke(Poly(pulse, false).get(), 1.45f);
                break;
            }
            case BarIcon::Folder: Folder(); break;
            case BarIcon::More: {
                D2D1_POINT_2F chevron[] = {{2.0f, 5.4f}, {5.5f, 8.9f}, {9.0f, 5.4f}};
                Stroke(Poly(chevron, false).get(), 1.8f);
                break;
            }
            case BarIcon::Wifi: Wifi(std::clamp(s.level, 0, 3), 1.0f); break;
            case BarIcon::Offline: {
                Wifi(0, 0.3f);
                Slash(2.6f, 2.2f, 14.4f, 14.4f, 1.0f);
                break;
            }
            case BarIcon::Ethernet: {
                D2D1_POINT_2F left[] = {{5.0f, 4.4f}, {1.6f, 8.0f}, {5.0f, 11.6f}};
                D2D1_POINT_2F right[] = {{13.0f, 4.4f}, {16.4f, 8.0f}, {13.0f, 11.6f}};
                Stroke(Poly(left, false).get(), 1.7f);
                Stroke(Poly(right, false).get(), 1.7f);
                for (float x : {6.9f, 9.0f, 11.1f}) Dot(x, 8.0f, 1.05f, 1.0f);
                break;
            }
            case BarIcon::Cellular: {
                int lit = std::clamp(s.level, 0, 4);
                for (int i = 0; i < 4; i++) {
                    float x = 1.4f + i * 3.8f, h = 3.6f + i * 2.4f;
                    Fill(RoundRect(x, 13.6f - h, x + 2.6f, 13.6f, 1.2f).get(), i < lit ? 1.0f : 0.3f);
                }
                break;
            }
            case BarIcon::Globe: {
                Stroke(Ellipse(8, 8, 6.3f, 6.3f).get(), 1.4f);
                Stroke(Ellipse(8, 8, 2.6f, 6.3f).get(), 1.3f);
                D2D1_POINT_2F equator[] = {{1.9f, 8.0f}, {14.1f, 8.0f}};
                Stroke(Poly(equator, false).get(), 1.3f);
                break;
            }
            case BarIcon::Speaker: Speaker(s.level); break;
            case BarIcon::Battery: Battery(s.level, s.charging); break;
            case BarIcon::Play: {
                D2D1_POINT_2F play[] = {{3.6f, 2.2f}, {12.0f, 7.0f}, {3.6f, 11.8f}};
                auto g = Poly(play, true);
                Fill(g.get(), 1.0f);
                Stroke(g.get(), 1.6f);
                break;
            }
            case BarIcon::Pause:
                Fill(RoundRect(2.8f, 2.4f, 5.6f, 11.6f, 1.3f).get(), 1.0f);
                Fill(RoundRect(8.4f, 2.4f, 11.2f, 11.6f, 1.3f).get(), 1.0f);
                break;
            case BarIcon::Up: {
                D2D1_POINT_2F shaft[] = {{4.5f, 12.0f}, {4.5f, 2.4f}};
                D2D1_POINT_2F head[] = {{1.3f, 5.6f}, {4.5f, 2.4f}, {7.7f, 5.6f}};
                Stroke(Poly(shaft, false).get(), 1.6f);
                Stroke(Poly(head, false).get(), 1.6f);
                break;
            }
            case BarIcon::Down: {
                D2D1_POINT_2F shaft[] = {{4.5f, 2.0f}, {4.5f, 11.6f}};
                D2D1_POINT_2F head[] = {{1.3f, 8.4f}, {4.5f, 11.6f}, {7.7f, 8.4f}};
                Stroke(Poly(shaft, false).get(), 1.6f);
                Stroke(Poly(head, false).get(), 1.6f);
                break;
            }
        }
    }

private:
    using Geometry = winrt::com_ptr<ID2D1Geometry>;

    winrt::com_ptr<ID2D1SolidColorBrush> Ink(float alpha) const {
        winrt::com_ptr<ID2D1SolidColorBrush> brush;
        m_dc->CreateSolidColorBrush(D2D1::ColorF(m_ink.r, m_ink.g, m_ink.b, m_ink.a * alpha), brush.put());
        return brush;
    }
    void Stroke(ID2D1Geometry* g, float width, float alpha = 1.0f) {
        if (!g) return;
        m_dc->DrawGeometry(g, Ink(alpha).get(), width * kBarIconWeight, m_round.get());
        D2D1_RECT_F r{};
        if (SUCCEEDED(g->GetWidenedBounds(width * kBarIconWeight, m_round.get(), nullptr, &r))) Seen(r);
    }
    void Fill(ID2D1Geometry* g, float alpha) {
        if (!g) return;
        m_dc->FillGeometry(g, Ink(alpha).get());
        D2D1_RECT_F r{};
        if (SUCCEEDED(g->GetBounds(nullptr, &r))) Seen(r);
    }
    void Seen(D2D1_RECT_F r) { m_left = std::min(m_left, r.left); m_right = std::max(m_right, r.right); }
    void Dot(float x, float y, float r, float alpha) { Seen({x - r, y - r, x + r, y + r}); m_dc->FillEllipse(D2D1::Ellipse(D2D1::Point2F(x, y), r, r), Ink(alpha).get()); }
    // Clears what is already drawn under `g` (filled) and a `halo` wide band around it: the gap
    // a slash or a bolt keeps from what it crosses. Antialiased edges clear in proportion.
    void Cut(ID2D1Geometry* g, float halo, bool fill) {
        if (!g) return;
        winrt::com_ptr<ID2D1SolidColorBrush> clear;
        m_dc->CreateSolidColorBrush(D2D1::ColorF(0, 0, 0, 0), clear.put());
        m_dc->SetPrimitiveBlend(D2D1_PRIMITIVE_BLEND_COPY);
        if (fill) m_dc->FillGeometry(g, clear.get());
        if (halo > 0) m_dc->DrawGeometry(g, clear.get(), halo, m_round.get());
        m_dc->SetPrimitiveBlend(D2D1_PRIMITIVE_BLEND_SOURCE_OVER);
    }

    Geometry RoundRect(float l, float t, float r, float b, float radius) const {
        winrt::com_ptr<ID2D1RoundedRectangleGeometry> g;
        radius = std::min({radius, (r - l) / 2, (b - t) / 2});
        m_factory->CreateRoundedRectangleGeometry(D2D1::RoundedRect(D2D1::RectF(l, t, r, b), radius, radius), g.put());
        return g.as<ID2D1Geometry>();
    }
    Geometry Ellipse(float x, float y, float rx, float ry) const {
        winrt::com_ptr<ID2D1EllipseGeometry> g;
        m_factory->CreateEllipseGeometry(D2D1::Ellipse(D2D1::Point2F(x, y), rx, ry), g.put());
        return g.as<ID2D1Geometry>();
    }
    template <size_t N>
    Geometry Poly(D2D1_POINT_2F const (&points)[N], bool closed) const {
        winrt::com_ptr<ID2D1PathGeometry> path;
        m_factory->CreatePathGeometry(path.put());
        winrt::com_ptr<ID2D1GeometrySink> sink;
        path->Open(sink.put());
        sink->BeginFigure(points[0], closed ? D2D1_FIGURE_BEGIN_FILLED : D2D1_FIGURE_BEGIN_HOLLOW);
        for (size_t i = 1; i < N; i++) sink->AddLine(points[i]);
        sink->EndFigure(closed ? D2D1_FIGURE_END_CLOSED : D2D1_FIGURE_END_OPEN);
        sink->Close();
        return path.as<ID2D1Geometry>();
    }
    // An open arc about (cx, cy), from `from` to `to` degrees (0 = right, clockwise on screen).
    Geometry Arc(float cx, float cy, float r, float from, float to) const {
        auto at = [&](float deg) {
            float a = deg * std::numbers::pi_v<float> / 180;
            return D2D1::Point2F(cx + r * std::cos(a), cy + r * std::sin(a));
        };
        winrt::com_ptr<ID2D1PathGeometry> path;
        m_factory->CreatePathGeometry(path.put());
        winrt::com_ptr<ID2D1GeometrySink> sink;
        path->Open(sink.put());
        sink->BeginFigure(at(from), D2D1_FIGURE_BEGIN_HOLLOW);
        sink->AddArc(D2D1::ArcSegment(at(to), D2D1::SizeF(r, r), 0, D2D1_SWEEP_DIRECTION_CLOCKWISE,
                                      to - from > 180 ? D2D1_ARC_SIZE_LARGE : D2D1_ARC_SIZE_SMALL));
        sink->EndFigure(D2D1_FIGURE_END_OPEN);
        sink->Close();
        return path.as<ID2D1Geometry>();
    }

    void Slash(float x0, float y0, float x1, float y1, float alpha) {
        D2D1_POINT_2F line[] = {{x0, y0}, {x1, y1}};
        auto g = Poly(line, false);
        Cut(g.get(), 4.4f, false);
        Stroke(g.get(), 1.7f, alpha);
    }

    // macOS 26's Wi-Fi (user, 2026-11-29): a solid fan, a small wedge at its point and three bands over it, the bands past
    // `lit` faint. Each band a filled ring sector with round ends.
    void Wifi(int lit, float alpha) {
        constexpr float cx = 8.5f, cy = 14.0f, from = -135, to = -45;
        auto sector = [&](float r0, float r1) {
            auto at = [&](float r, float deg) {
                float a = deg * std::numbers::pi_v<float> / 180;
                return D2D1::Point2F(cx + r * std::cos(a), cy + r * std::sin(a));
            };
            winrt::com_ptr<ID2D1PathGeometry> path;
            m_factory->CreatePathGeometry(path.put());
            winrt::com_ptr<ID2D1GeometrySink> sink;
            path->Open(sink.put());
            if (r0 <= 0) {
                sink->BeginFigure(D2D1::Point2F(cx, cy), D2D1_FIGURE_BEGIN_FILLED);
                sink->AddLine(at(r1, from));
            } else {
                sink->BeginFigure(at(r0, from), D2D1_FIGURE_BEGIN_FILLED);
                sink->AddLine(at(r1, from));
            }
            sink->AddArc(D2D1::ArcSegment(at(r1, to), D2D1::SizeF(r1, r1), 0, D2D1_SWEEP_DIRECTION_CLOCKWISE, D2D1_ARC_SIZE_SMALL));
            if (r0 > 0) {
                sink->AddLine(at(r0, to));
                sink->AddArc(D2D1::ArcSegment(at(r0, from), D2D1::SizeF(r0, r0), 0, D2D1_SWEEP_DIRECTION_COUNTER_CLOCKWISE, D2D1_ARC_SIZE_SMALL));
            }
            sink->EndFigure(D2D1_FIGURE_END_CLOSED);
            sink->Close();
            return path.as<ID2D1Geometry>();
        };
        auto wedge = sector(0, 3.0f);
        Fill(wedge.get(), alpha);
        Stroke(wedge.get(), 0.35f, alpha);  // (only softens its corners)
        float const r0[] = {4.5f, 7.2f, 9.9f}, r1[] = {5.7f, 8.4f, 11.1f};  // (thin bands, wide gaps)
        for (int i = 0; i < 3; i++) {
            float a = alpha * (i < lit ? 1.0f : 0.3f);
            auto band = sector(r0[i], r1[i]);
            Fill(band.get(), a);
            Stroke(band.get(), 0.35f, a);
        }
    }

    // A filled speaker; waves 1..3 lit by level, the rest faint; muted or without output (dimmed): a cross.
    void Speaker(int level) {
        float alpha = level == -2 ? 0.45f : 1.0f;
        Fill(RoundRect(1.2f, 5.4f, 4.6f, 10.6f, 1.2f).get(), alpha);
        D2D1_POINT_2F cone[] = {{3.9f, 5.4f}, {7.8f, 2.4f}, {7.8f, 13.6f}, {3.9f, 10.6f}};
        auto body = Poly(cone, true);
        Fill(body.get(), alpha);
        Stroke(body.get(), 1.2f, alpha);
        if (level >= 0) {
            float const radii[] = {5.0f, 7.4f, 9.8f};
            for (int i = 0; i < 3; i++) Stroke(Arc(6.2f, 8.0f, radii[i], -42, 42).get(), 1.8f, i < level ? 1.0f : 0.3f);
        } else {  // a round-ended cross where the waves were (a slash hid most of so small a speaker)
            D2D1_POINT_2F a[] = {{11.0f, 5.6f}, {15.8f, 10.4f}};
            D2D1_POINT_2F b[] = {{15.8f, 5.6f}, {11.0f, 10.4f}};
            Stroke(Poly(a, false).get(), 1.75f);
            Stroke(Poly(b, false).get(), 1.75f);
        }
    }

    // The Mac's battery: an outline with a nub, filled to the charge (red when low), a bolt while charging.
    void Battery(int percent, bool charging) {
        Stroke(RoundRect(0.8f, 0.8f, 21.4f, 11.2f, 3.6f).get(), 1.15f, 0.62f);  // (macOS 26: a firmer outline)
        Fill(RoundRect(22.2f, 4.1f, 23.9f, 7.9f, 0.85f).get(), 0.62f);
        float fill = BatteryFill(percent);
        if (fill > 0) {
            winrt::com_ptr<ID2D1SolidColorBrush> brush;
            D2D1_COLOR_F color = BatteryLow(percent, charging) ? D2D1::ColorF(1.0f, 0.27f, 0.23f, m_ink.a) : m_ink;
            m_dc->CreateSolidColorBrush(color, brush.put());
            if (auto g = RoundRect(2.4f, 2.4f, 2.4f + 16.6f * fill, 9.6f, 1.8f)) m_dc->FillGeometry(g.get(), brush.get());
        }
        if (charging) {
            D2D1_POINT_2F bolt[] = {{12.4f, 1.2f}, {8.0f, 6.6f}, {10.8f, 6.6f}, {9.8f, 10.8f}, {14.2f, 5.4f}, {11.4f, 5.4f}};
            auto g = Poly(bolt, true);
            Cut(g.get(), 2.6f, true);
            Fill(g.get(), 1.0f);
            Stroke(g.get(), 0.6f);
        }
    }

    // An outline folder with its tab and front flap.
    void Folder() {
        winrt::com_ptr<ID2D1PathGeometry> path;
        m_factory->CreatePathGeometry(path.put());
        winrt::com_ptr<ID2D1GeometrySink> sink;
        path->Open(sink.put());
        auto arc = [&](float x, float y) {
            sink->AddArc(D2D1::ArcSegment(D2D1::Point2F(x, y), D2D1::SizeF(1.8f, 1.8f), 0, D2D1_SWEEP_DIRECTION_CLOCKWISE, D2D1_ARC_SIZE_SMALL));
        };
        sink->BeginFigure(D2D1::Point2F(1.5f, 11.6f), D2D1_FIGURE_BEGIN_HOLLOW);
        sink->AddLine(D2D1::Point2F(1.5f, 3.8f));
        arc(3.3f, 2.0f);
        sink->AddLine(D2D1::Point2F(6.2f, 2.0f));
        sink->AddLine(D2D1::Point2F(7.9f, 3.7f));
        sink->AddLine(D2D1::Point2F(13.7f, 3.7f));
        arc(15.5f, 5.5f);
        sink->AddLine(D2D1::Point2F(15.5f, 11.6f));
        arc(13.7f, 13.4f);
        sink->AddLine(D2D1::Point2F(3.3f, 13.4f));
        arc(1.5f, 11.6f);
        sink->EndFigure(D2D1_FIGURE_END_CLOSED);
        sink->Close();
        Stroke(path.as<ID2D1Geometry>().get(), 1.45f);
        D2D1_POINT_2F flap[] = {{1.5f, 6.0f}, {15.5f, 6.0f}};
        Stroke(Poly(flap, false).get(), 1.45f);
    }

    float m_left = 1e9f, m_right = -1e9f;
    ID2D1DeviceContext* m_dc;
    D2D1_COLOR_F m_ink;
    winrt::com_ptr<ID2D1Factory> m_factory;
    winrt::com_ptr<ID2D1StrokeStyle> m_round;
};

}  // namespace ydesk
