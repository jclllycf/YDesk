// YDesk material lab (`ydesk.exe --material-lab [--export <folder>]`).
// An isolated comparison of the glass engines, as the research asks
// (2026-11-06 section 9): the same synthetic backgrounds, sizes and places
// for the classic glass, the repaired classic glass and the glass field, in
// a Light and a Dark look, plus the jelly opening and page changes. It starts
// before the product's single-instance mutex, hooks, dock or capture, reads
// and writes only its own folder (its own empty settings file and log), and
// never captures the real screen: every background is drawn here.
//  - with --export: renders everything to PNG/CSV/JSON (and MP4s when an
//    ffmpeg.exe is found) and quits;
//  - without: a normal window. Keys: 1/2/3 engine (classic, repaired, field),
//    L/D light or dark, B next background, V view (glass, transmission,
//    light, lens map), Space page change, O open/close, S slow motion,
//    P pause, Right arrow one step (paused), E export this frame, Esc quit.
#pragma once

#include "adaptive_material.h"
#include "elastic_motion.h"
#include "glass_opening.h"
#include "motion.h"

#include <DispatcherQueue.h>
#include <winrt/Windows.System.h>

#include <d3d11.h>
#include <dwmapi.h>
#include <wincodec.h>

#include <chrono>
#include <cstring>
#include <tuple>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

namespace ydesk::lab {

namespace fs = std::filesystem;

enum Bg { White, LightGrey, MidGrey, NearBlack, Blocks, FineText, Gradient, Wallpaper, Checker, Ramp, kBgCount };
inline char const* BgName(int b) {
    static char const* const names[] = {"white", "light-grey", "mid-grey", "near-black", "colour-blocks", "fine-text", "gradient", "wallpaper", "checker", "ramp"};
    return b >= 0 && b < kBgCount ? names[b] : "?";
}
inline constexpr int kMatrixBgs = 8;  // White .. Wallpaper
inline constexpr GlassEngine kEngines[] = {GlassEngine::Classic, GlassEngine::Repaired, GlassEngine::Field};

struct Pixels {
    int w = 0, h = 0;
    std::vector<uint32_t> px;
    uint32_t At(int x, int y) const { return px[static_cast<size_t>(y) * w + x]; }
};

inline std::string Narrow(std::wstring const& s) {
    if (s.empty()) return {};
    int n = WideCharToMultiByte(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), nullptr, 0, nullptr, nullptr);
    std::string out(n, '\0');
    WideCharToMultiByte(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), out.data(), n, nullptr, nullptr);
    return out;
}

inline D2D1_COLOR_F Hex(unsigned rgb, float a = 1) {
    return D2D1::ColorF(((rgb >> 16) & 0xFF) / 255.0f, ((rgb >> 8) & 0xFF) / 255.0f, (rgb & 0xFF) / 255.0f, a);
}

// A tiny repeatable random sequence (backgrounds are the same every run).
struct Lcg {
    uint32_t s;
    float Next() {
        s = s * 1664525u + 1013904223u;
        return (s >> 8) / 16777216.0f;
    }
};

class Lab {
public:
    static constexpr int kCanvasW = 2000, kCanvasH = 1300;  // the synthetic "screen"

    Lab(Gpu const& gpu, WallpaperSource& wallpaper, fs::path out) : m_gpu(gpu), m_wallpaper(wallpaper), m_out(std::move(out)) {
        winrt::check_hresult(gpu.D2DDevice()->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE, m_dc.put()));
        m_dc->SetDpi(96, 96);
        D3D11_QUERY_DESC q{D3D11_QUERY_EVENT, 0};
        gpu.D3D()->CreateQuery(&q, m_done.put());
        SetBackground(Wallpaper);
    }

    fs::path const& Out() const { return m_out; }

    // ---- backgrounds ----------------------------------------------------------------
    void SetBackground(int bg) {
        m_bg = bg;
        auto props = D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_TARGET, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
        winrt::com_ptr<ID2D1Bitmap1> bitmap;
        winrt::check_hresult(m_dc->CreateBitmap({kCanvasW, kCanvasH}, nullptr, 0, &props, bitmap.put()));
        m_dc->SetTarget(bitmap.get());
        m_dc->BeginDraw();
        m_dc->SetTransform(D2D1::Matrix3x2F::Identity());
        PaintBackground(bg);
        m_dc->EndDraw();
        m_dc->SetTarget(nullptr);
        m_background = bitmap;
        m_wallpaper.UseStill(bitmap, {0, 0});
    }
    int BackgroundKind() const { return m_bg; }

    // ---- the static comparison -------------------------------------------------------
    // One cell: a reading panel, a menu and the dock over the same piece of
    // background, for one engine and look, `scale` x 100% DPI.
    static constexpr float kCellW = 600, kCellH = 400;
    winrt::com_ptr<ID2D1Bitmap1> RenderCell(GlassEngine engine, bool dark, float scale, int view = 0) {
        int w = static_cast<int>(kCellW * scale), h = static_cast<int>(kCellH * scale);
        auto target = NewTarget(w, h);
        float bx = 140 * scale, by = 110 * scale;  // where the cell sits on the "screen"
        m_dc->SetTarget(target.get());
        m_dc->BeginDraw();
        m_dc->SetTransform(D2D1::Matrix3x2F::Identity());
        m_dc->DrawBitmap(m_background.get(), D2D1::RectF(-bx, -by, kCanvasW - bx, kCanvasH - by), 1, D2D1_INTERPOLATION_MODE_NEAREST_NEIGHBOR);
        struct Item {
            int kind;  // 0 panel, 1 menu, 2 dock
            float x, y, w, h;
        };
        Item const items[] = {{0, 24, 22, 340, 262}, {1, 388, 22, 190, 262}, {2, 24, 304, 554, 72}};
        for (auto const& it : items) {
            auto& glass = GlassFor(engine, it.kind, scale);
            Look(glass, it.kind, dark);
            glass.SetView(view);
            float x = it.x * scale, y = it.y * scale, gw = it.w * scale, gh = it.h * scale;
            glass.Layout(x, y, gw, gh, {0, 0}, static_cast<float>(w), 1.0f, bx + x, by + y);
            glass.RenderTo(m_dc.get(), 0, 0);
            if (view == 0) Content(it.kind, x, y, gw, gh, scale, dark, 1.0f);
        }
        m_dc->EndDraw();
        m_dc->SetTarget(nullptr);
        return target;
    }

    // A sheet: rows Light / Dark, columns classic / repaired / field.
    winrt::com_ptr<ID2D1Bitmap1> RenderMatrix(float scale) {
        float cw = kCellW * scale, ch = kCellH * scale, head = 34, title = 44;
        int W = static_cast<int>(3 * cw + 4 * 10), H = static_cast<int>(title + 2 * (ch + head) + 10);
        std::vector<winrt::com_ptr<ID2D1Bitmap1>> cells;
        for (int row = 0; row < 2; row++)
            for (GlassEngine e : kEngines) cells.push_back(RenderCell(e, row == 1, scale));
        auto sheet = NewTarget(W, H);
        m_dc->SetTarget(sheet.get());
        m_dc->BeginDraw();
        m_dc->SetTransform(D2D1::Matrix3x2F::Identity());
        m_dc->Clear(Hex(0x1B1B1F));
        wchar_t heading[128];
        swprintf_s(heading, L"Background: %hs   scale %.0f%%   (same place, size and picture in every cell)", BgName(m_bg), scale * 100);
        Caption(heading, 12, 10, 17, Hex(0xFFFFFF));
        for (int row = 0; row < 2; row++) {
            for (int col = 0; col < 3; col++) {
                float x = 10 + col * (cw + 10), y = title + row * (ch + head);
                wchar_t label[96];
                swprintf_s(label, L"%ls  ·  %ls", col == 0 ? L"A  classic (installed baseline)" : col == 1 ? L"B  classic, repaired" : L"C  glass field (new)",
                           row == 0 ? L"Light" : L"Dark");
                Caption(label, x + 2, y + 6, 14, Hex(0xE8E8EE));
                m_dc->DrawBitmap(cells[row * 3 + col].get(), D2D1::RectF(x, y + head - 4, x + cw, y + head - 4 + ch));
            }
        }
        m_dc->EndDraw();
        m_dc->SetTarget(nullptr);
        return sheet;
    }

    // The glass field's layers side by side (glass, transmission, light, lens map).
    winrt::com_ptr<ID2D1Bitmap1> RenderViews(bool dark) {
        int W = static_cast<int>(4 * kCellW + 50), H = static_cast<int>(kCellH + 50);
        std::vector<winrt::com_ptr<ID2D1Bitmap1>> cells;
        for (int v = 0; v < 4; v++) cells.push_back(RenderCell(GlassEngine::Field, dark, 1.0f, v));
        auto sheet = NewTarget(W, H);
        m_dc->SetTarget(sheet.get());
        m_dc->BeginDraw();
        m_dc->SetTransform(D2D1::Matrix3x2F::Identity());
        m_dc->Clear(Hex(0x1B1B1F));
        wchar_t const* names[] = {L"glass", L"transmission only", L"light only (over 50% grey)", L"lens map (R shift, G fringe, B edge scatter)"};
        for (int v = 0; v < 4; v++) {
            float x = 10 + v * (kCellW + 10);
            Caption(names[v], x + 2, 8, 14, Hex(0xE8E8EE));
            m_dc->DrawBitmap(cells[v].get(), D2D1::RectF(x, 40, x + kCellW, 40 + kCellH));
        }
        m_dc->EndDraw();
        m_dc->SetTarget(nullptr);
        return sheet;
    }

    // ---- measurements ------------------------------------------------------------------
    // Registration: the field in identity mode, at sub-pixel places and
    // squashed sizes, must show exactly what is under it.
    std::string MeasureRegistration() {
        std::ostringstream json;
        json << "[";
        struct Case {
            int bg;
            float x, y, w, h;
        };
        Case const cases[] = {{Checker, 120, 80, 420, 380}, {Checker, 123.37f, 77.81f, 401.6f, 397.2f}, {Checker, 140.5f, 61.25f, 437.9f, 352.4f},
                              {Blocks, 96.73f, 104.4f, 388.2f, 341.9f}, {Wallpaper, 210.15f, 133.6f, 300.4f, 288.8f}};
        bool first = true;
        for (auto const& c : cases) {
            SetBackground(c.bg);
            int W = 720, H = 560;
            float bx = 300, by = 200;
            auto target = NewTarget(W, H);
            auto& glass = GlassFor(GlassEngine::Field, 0, 1.0f);
            Look(glass, 0, false);
            glass.SetView(4);
            glass.Layout(c.x, c.y, c.w, c.h, {0, 0}, static_cast<float>(W), 1.0f, bx + c.x, by + c.y);
            m_dc->SetTarget(target.get());
            m_dc->BeginDraw();
            m_dc->SetTransform(D2D1::Matrix3x2F::Identity());
            m_dc->Clear(D2D1::ColorF(1, 0, 1, 1));
            glass.RenderTo(m_dc.get(), 0, 0);
            m_dc->EndDraw();
            auto reference = NewTarget(W, H);
            m_dc->SetTarget(reference.get());
            m_dc->BeginDraw();
            m_dc->SetTransform(D2D1::Matrix3x2F::Identity());
            m_dc->DrawBitmap(m_background.get(), D2D1::RectF(-bx, -by, kCanvasW - bx, kCanvasH - by), 1, D2D1_INTERPOLATION_MODE_NEAREST_NEIGHBOR);
            m_dc->EndDraw();
            m_dc->SetTarget(nullptr);
            glass.SetView(0);
            Pixels a, b;
            if (!Readback(target.get(), a) || !Readback(reference.get(), b)) continue;
            // Inside the shape, 3 px in from its rim (the rim's antialiasing and
            // the shadow are not registration).
            int worst = 0, count = 0;
            double sum = 0;
            float r = std::min(LiquidStyle{}.radius, std::min(c.w, c.h) / 2);
            for (int y = static_cast<int>(c.y) + 4; y < static_cast<int>(c.y + c.h) - 4; y++) {
                for (int x = static_cast<int>(c.x) + 4; x < static_cast<int>(c.x + c.w) - 4; x++) {
                    float lx = x + 0.5f - c.x - c.w / 2, ly = y + 0.5f - c.y - c.h / 2;
                    float qx = std::fabs(lx) - (c.w / 2 - r), qy = std::fabs(ly) - (c.h / 2 - r);
                    float d = std::sqrt(std::max(qx, 0.0f) * std::max(qx, 0.0f) + std::max(qy, 0.0f) * std::max(qy, 0.0f)) + std::min(std::max(qx, qy), 0.0f) - r;
                    if (d > -3) continue;
                    uint32_t p = a.At(x, y), q = b.At(x, y);
                    for (int sh = 0; sh < 24; sh += 8) {
                        int diff = std::abs(static_cast<int>((p >> sh) & 0xFF) - static_cast<int>((q >> sh) & 0xFF));
                        worst = std::max(worst, diff);
                        sum += diff;
                    }
                    count++;
                }
            }
            if (!first) json << ",";
            first = false;
            char line[256];
            sprintf_s(line, "{\"background\":\"%s\",\"x\":%.2f,\"y\":%.2f,\"w\":%.2f,\"h\":%.2f,\"pixels\":%d,\"maxChannelError\":%d,\"meanChannelError\":%.4f}", BgName(c.bg),
                      c.x, c.y, c.w, c.h, count, worst, count ? sum / (3.0 * count) : 0.0);
            json << line;
            if (&c == &cases[1]) SavePng(target.get(), m_out / L"registration-checker-subpixel.png");
        }
        json << "]";
        return json.str();
    }

    // Folding: over a ramp rising to the right, a row crossing the left rim
    // band must never fall (a fall is the lens sampling backwards).
    std::string MeasureFold() {
        SetBackground(Ramp);
        std::ostringstream json;
        json << "[";
        bool first = true;
        for (GlassEngine e : kEngines) {
            for (int kind = 0; kind < 3; kind++) {
                for (int dark = 0; dark < 2; dark++) {
                    int W = 700, H = 420;
                    float bx = kRampX0 - 40, by = 300;  // the glass's left edge lands 40 px into the ramp
                    float gx = 40, gy = 40, gw = kind == 1 ? 190.0f : kind == 2 ? 554.0f : 340.0f, gh = kind == 2 ? 72.0f : 262.0f;
                    auto& glass = GlassFor(e, kind, 1.0f);
                    Look(glass, kind, dark != 0);
                    glass.SetView(5);  // lens only: the rim's light is not a fold
                    glass.Layout(gx, gy, gw, gh, {0, 0}, static_cast<float>(W), 1.0f, bx + gx, by + gy);
                    auto target = NewTarget(W, H);
                    m_dc->SetTarget(target.get());
                    m_dc->BeginDraw();
                    m_dc->SetTransform(D2D1::Matrix3x2F::Identity());
                    m_dc->DrawBitmap(m_background.get(), D2D1::RectF(-bx, -by, kCanvasW - bx, kCanvasH - by), 1, D2D1_INTERPOLATION_MODE_NEAREST_NEIGHBOR);
                    glass.RenderTo(m_dc.get(), 0, 0);
                    m_dc->EndDraw();
                    m_dc->SetTarget(nullptr);
                    Pixels p;
                    glass.SetView(0);
                    if (!Readback(target.get(), p)) continue;
                    int y = static_cast<int>(gy + gh / 2);
                    int falls[3] = {}, biggest[3] = {};
                    for (int x = static_cast<int>(gx) + 2; x < static_cast<int>(gx) + 46; x++) {
                        for (int ch = 0; ch < 3; ch++) {
                            int sh = 16 - 8 * ch;  // R, G, B
                            int a = (p.At(x - 1, y) >> sh) & 0xFF, b = (p.At(x, y) >> sh) & 0xFF;
                            if (b < a - 1) {  // (1 level of rounding is not a fold)
                                falls[ch]++;
                                biggest[ch] = std::max(biggest[ch], a - b);
                            }
                        }
                    }
                    if (!first) json << ",";
                    first = false;
                    char line[256];
                    sprintf_s(line, "{\"engine\":\"%s\",\"surface\":\"%s\",\"look\":\"%s\",\"falls\":[%d,%d,%d],\"largestFall\":[%d,%d,%d]}", Narrow(EngineName(e)).c_str(),
                              kind == 0 ? "panel" : kind == 1 ? "menu" : "dock", dark ? "dark" : "light", falls[0], falls[1], falls[2], biggest[0], biggest[1], biggest[2]);
                    json << line;
                    if (kind == 0 && dark == 0) {
                        std::wstring name = L"fold-" + std::wstring(EngineName(e)) + L".png";
                        SavePng(target.get(), m_out / name);
                    }
                }
            }
        }
        json << "]";
        return json.str();
    }

    // Wall time to draw one Start-size panel (720 x 600 px incl. shadow),
    // waiting for the GPU each time. Not a GPU profiler: CPU + GPU together.
    std::string MeasureTiming() {
        SetBackground(Wallpaper);
        std::ostringstream json;
        json << "[";
        bool first = true;
        for (int resizing = 0; resizing < 2; resizing++)
        for (GlassEngine e : kEngines) {
            auto& glass = GlassFor(e, 0, 1.0f);
            Look(glass, 0, false);
            auto target = NewTarget(760, 700);
            std::vector<double> ms;
            for (int i = 0; i < 70; i++) {
                // Static (a new wallpaper frame), or a new size every frame (an animation; the
                // classic engine then rebuilds its maps on the CPU, which it never does in use).
                float wobble = resizing ? (i % 7) * 1.37f : 0.0f;
                glass.Layout(20, 30, 640 + wobble, 600 - wobble, {0, 0}, 760, 1.0f, 300 + wobble, 200);
                auto t0 = std::chrono::steady_clock::now();
                m_dc->SetTarget(target.get());
                m_dc->BeginDraw();
                m_dc->Clear(D2D1::ColorF(0, 0, 0, 0));
                glass.RenderTo(m_dc.get(), 0, 0);
                m_dc->EndDraw();
                m_dc->SetTarget(nullptr);
                WaitGpu();
                if (i >= 10) ms.push_back(std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count());
            }
            std::sort(ms.begin(), ms.end());
            double mean = 0;
            for (double v : ms) mean += v;
            mean /= std::max<size_t>(1, ms.size());
            if (!first) json << ",";
            first = false;
            char line[200];
            sprintf_s(line, "{\"engine\":\"%s\",\"case\":\"%s\",\"frames\":%zu,\"meanMs\":%.3f,\"p95Ms\":%.3f,\"maxMs\":%.3f}", Narrow(EngineName(e)).c_str(),
                      resizing ? "resizing" : "static", ms.size(), mean, ms[ms.size() * 95 / 100], ms.back());
            json << line;
        }
        json << "]";
        return json.str();
    }

    // ---- motion ---------------------------------------------------------------------------
    // The Start-size panel opening: A as the classic glass is shown now (drawn
    // once, the whole picture scaled 0.94 -> 1 by composition, critically
    // damped), B as the field does it (live geometry: the background stays
    // where it is on screen; squash and stretch).
    struct OpenState {
        ElasticMotion motion{ydesk::StartTuning()};
        Spring classic{0, 0, 0};
        bool opening = true;
    } m_openState;

    static ElasticTuning PageTuning() {
        ElasticTuning t;
        t.openOmega = 15;
        t.openZeta = 0.66f;
        t.squashGain = 0.016f;
        t.squashMax = 0.075f;
        t.squashOmega = 22;
        t.squashZeta = 0.40f;
        return t;
    }

    static constexpr int kOpenW = 1240, kOpenH = 620;
    void OpenReset(bool opening) {
        m_openState.opening = opening;
        m_openState.motion.Reset(opening ? 0.0f : 1.0f);
        m_openState.motion.Aim(opening ? 1.0f : 0.0f);
        m_openState.classic.value = opening ? 0.0f : 1.0f;
        m_openState.classic.velocity = 0;
        m_openState.classic.target = opening ? 1.0f : 0.0f;
    }
    void OpenStep(float dt) {
        m_openState.motion.Step(dt);
        m_openState.classic.Step(dt, m_openState.opening ? 300.0f : 520.0f);
    }
    bool OpenSettled() const { return m_openState.motion.Settled() && m_openState.classic.Settled(); }
    // The geometry the field uses this frame (window px), for the CSV.
    D2D1_RECT_F OpenRect(float originX) const {
        float p = m_openState.motion.Open(), s = 0.9f + 0.1f * p;
        float W = 460 * s * m_openState.motion.StretchX(), H = 420 * s * m_openState.motion.StretchY();
        float cx = originX + 300, bottom = 540;
        return D2D1::RectF(cx - W / 2, bottom - H, cx + W / 2, bottom);
    }
    void PaintOpen(ID2D1DeviceContext* dc) {
        float bx = 280, by = 260;
        dc->DrawBitmap(m_background.get(), D2D1::RectF(-bx, -by, kCanvasW - bx, kCanvasH - by), 1, D2D1_INTERPOLATION_MODE_NEAREST_NEIGHBOR);
        Caption(L"A  now: drawn once, scaled as a picture", 40, 24, 15, Hex(0xFFFFFF), true);
        Caption(L"B  glass field: live shape, jelly", 660, 24, 15, Hex(0xFFFFFF), true);
        // A: the final glass drawn once, the whole layer scaled about its bottom centre.
        {
            float p = std::clamp(m_openState.classic.value, 0.0f, 1.0f), s = 0.94f + 0.06f * p;
            auto& glass = GlassFor(GlassEngine::Classic, 0, 1.0f, 1);
            Look(glass, 0, false);
            float W = 460, H = 420, cx = 300, bottom = 540;
            glass.Layout(cx - W / 2, bottom - H, W, H, {0, 0}, kOpenW, 1.0f, bx + cx - W / 2, by + bottom - H);
            D2D1_MATRIX_3X2_F before{};
            dc->GetTransform(&before);
            dc->SetTransform(D2D1::Matrix3x2F::Scale(s, s, D2D1::Point2F(cx, bottom)) * before);
            dc->PushLayer(D2D1::LayerParameters1(D2D1::InfiniteRect(), nullptr, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE, D2D1::IdentityMatrix(), p), nullptr);
            glass.RenderTo(dc, 0, 0);
            Content(3, cx - W / 2, bottom - H, W, H, 1.0f, false, 1.0f);
            dc->PopLayer();
            dc->SetTransform(before);
        }
        // B: the field, laid out at this frame's shape and place on screen.
        {
            float open = m_openState.motion.OpenClamped();
            auto r = OpenRect(620);
            auto& glass = GlassFor(GlassEngine::Field, 0, 1.0f, 1);
            Look(glass, 0, false);
            glass.Layout(r.left, r.top, r.right - r.left, r.bottom - r.top, {0, 0}, kOpenW, 1.0f, bx + r.left, by + r.top);
            float alpha = std::clamp(open * 1.6f, 0.0f, 1.0f);
            dc->PushLayer(D2D1::LayerParameters1(D2D1::InfiniteRect(), nullptr, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE, D2D1::IdentityMatrix(), alpha), nullptr);
            glass.RenderTo(dc, 0, 0);
            // Content: uniform scale only (words never stretch), following the shape's bottom centre.
            float s = 0.9f + 0.1f * m_openState.motion.Open();
            D2D1_MATRIX_3X2_F before{};
            dc->GetTransform(&before);
            float cx = 920, bottom = 540;
            dc->SetTransform(D2D1::Matrix3x2F::Scale(s, s, D2D1::Point2F(cx, bottom)) * before);
            Content(3, cx - 230, bottom - 420, 460, 420, 1.0f, false, 1.0f);
            dc->SetTransform(before);
            dc->PopLayer();
        }
    }

    // Page changes, after the Control Center's: controls -> media ->
    // connections, each element a piece of glass; the arriving page rises
    // with squash and stretch, the leaving one lifts away and fades.
    static constexpr int kPagesW = 560, kPagesH = 760;
    struct Element {
        D2D1_RECT_F rect;  // at rest, in the page
        float radius;
        int content;  // what is drawn on it
    };
    static std::vector<Element> PageElements(int page) {
        float L = 102, T = 150, S = 170, G = 16;
        if (page == 0) {
            return {{{L, T, L + S, T + S}, 38, 10},
                    {{L + S + G, T, L + 2 * S + G, T + S}, 38, 11},
                    {{L, T + S + G, L + S, T + 2 * S + G}, 38, 12},
                    {{L + S + G, T + S + G, L + 2 * S + G, T + 2 * S + G}, 38, 13},
                    {{L, T + 2 * S + 2 * G, L + 2 * S + G, T + 2 * S + 2 * G + 84}, 32, 14}};
        }
        if (page == 1) return {{{L, T, L + 2 * S + G, T + 2 * S + 2 * G + 84}, 42, 20}};
        std::vector<Element> e;
        float d = 104, g = (2 * S + G - 3 * d) / 2;
        for (int i = 0; i < 6; i++) {
            float x = L + (i % 3) * (d + g), y = T + 30 + (i / 3) * (d + 40);
            e.push_back({{x, y, x + d, y + d}, d / 2, 30 + i});
        }
        e.push_back({{L, T + 330, L + 2 * S + G, T + 330 + 110}, 36, 36});
        return e;
    }
    struct PageState {
        int from = 0, to = 0;
        std::vector<ElasticMotion> in, out;  // one per element (staggered)
        float t = 0;
        bool reverseAt = false;  // reverse once mid-way (the interruption test)
        bool reversed = false;
    } m_pages;

    void PagesGo(int to, bool interrupt = false) {
        m_pages.from = m_pages.to;
        m_pages.to = to;
        m_pages.t = 0;
        m_pages.reverseAt = interrupt;
        m_pages.reversed = false;
        m_pages.in.assign(PageElements(to).size(), ElasticMotion(PageTuning()));
        m_pages.out.assign(PageElements(m_pages.from).size(), ElasticMotion(PageTuning()));
        for (auto& m : m_pages.in) {
            m.Reset(0);
            m.Aim(1);
        }
        for (auto& m : m_pages.out) {
            m.Reset(1);
            m.Aim(0);
        }
    }
    void PagesStep(float dt) {
        m_pages.t += dt;
        if (m_pages.reverseAt && !m_pages.reversed && m_pages.t > 0.16f) {
            // Changed its mind: back to where it came from, from wherever it is now.
            m_pages.reversed = true;
            for (auto& m : m_pages.in) m.Aim(0);
            for (auto& m : m_pages.out) m.Aim(1);
        }
        for (size_t i = 0; i < m_pages.in.size(); i++)
            if (m_pages.t > 0.028f * i) m_pages.in[i].Step(dt);
        for (auto& m : m_pages.out) m.Step(dt);
    }
    bool PagesSettled() const {
        for (auto const& m : m_pages.in)
            if (!m.Settled()) return false;
        for (auto const& m : m_pages.out)
            if (!m.Settled()) return false;
        return true;
    }
    // The arriving page's first element as drawn now (for the CSV).
    D2D1_RECT_F PagesLead() const { return m_pages.in.empty() ? D2D1_RECT_F{} : ElementRect(PageElements(m_pages.to)[0], m_pages.in[0], true); }
    static D2D1_RECT_F ElementRect(Element const& e, ElasticMotion const& m, bool arriving) {
        float p = m.Open();
        float travel = arriving ? 230.0f : -150.0f;
        float dy = (1 - p) * travel;
        float cx = (e.rect.left + e.rect.right) / 2, cy = (e.rect.top + e.rect.bottom) / 2 + dy;
        float s = arriving ? 0.92f + 0.08f * p : 0.96f + 0.04f * p;
        float w = (e.rect.right - e.rect.left) * s * m.StretchX(), h = (e.rect.bottom - e.rect.top) * s * m.StretchY();
        return D2D1::RectF(cx - w / 2, cy - h / 2, cx + w / 2, cy + h / 2);
    }
    void PaintPages(ID2D1DeviceContext* dc) {
        float bx = 700, by = 260;
        dc->DrawBitmap(m_background.get(), D2D1::RectF(-bx, -by, kCanvasW - bx, kCanvasH - by), 1, D2D1_INTERPOLATION_MODE_NEAREST_NEIGHBOR);
        auto paint = [&](int page, std::vector<ElasticMotion> const& motions, bool arriving) {
            auto elements = PageElements(page);
            for (size_t i = 0; i < elements.size() && i < motions.size(); i++) {
                auto const& m = motions[i];
                float alpha = arriving ? std::clamp(m.Open() * 1.7f, 0.0f, 1.0f) : std::clamp(m.Open() * 1.4f - 0.2f, 0.0f, 1.0f);
                if (alpha <= 0.002f) continue;
                auto r = ElementRect(elements[i], m, arriving);
                auto& glass = PageGlass(page, i, elements[i].radius);
                Look(glass, 0, false);
                glass.Layout(r.left, r.top, r.right - r.left, r.bottom - r.top, {0, 0}, kPagesW, 1.0f, bx + r.left, by + r.top);
                dc->PushLayer(D2D1::LayerParameters1(D2D1::InfiniteRect(), nullptr, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE, D2D1::IdentityMatrix(), alpha), nullptr);
                glass.RenderTo(dc, 0, 0);
                // Content keeps its proportions: a uniform scale with the shape's mean size.
                float s = std::sqrt(((r.right - r.left) * (r.bottom - r.top)) / ((elements[i].rect.right - elements[i].rect.left) * (elements[i].rect.bottom - elements[i].rect.top)));
                float cx = (r.left + r.right) / 2, cy = (r.top + r.bottom) / 2;
                float ew = elements[i].rect.right - elements[i].rect.left, eh = elements[i].rect.bottom - elements[i].rect.top;
                D2D1_MATRIX_3X2_F before{};
                dc->GetTransform(&before);
                dc->SetTransform(D2D1::Matrix3x2F::Scale(s, s, D2D1::Point2F(cx, cy)) * before);
                Content(elements[i].content, cx - ew / 2, cy - eh / 2, ew, eh, 1.0f, false, 1.0f);
                dc->SetTransform(before);
                dc->PopLayer();
            }
        };
        bool settledOnTarget = m_pages.out.empty();
        if (!settledOnTarget) paint(m_pages.from, m_pages.out, false);
        paint(m_pages.to, m_pages.in, true);
        static wchar_t const* const names[] = {L"controls", L"media", L"connections"};
        wchar_t caption[96];
        swprintf_s(caption, L"%ls -> %ls%ls", names[m_pages.from], names[m_pages.to], m_pages.reverseAt ? L"  (reversed mid-way)" : L"");
        Caption(caption, 24, 22, 15, Hex(0xFFFFFF), true);
    }

    // ---- export ---------------------------------------------------------------------------
    winrt::com_ptr<ID2D1Bitmap1> NewTarget(int w, int h) {
        auto props = D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_TARGET, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
        winrt::com_ptr<ID2D1Bitmap1> bitmap;
        winrt::check_hresult(m_dc->CreateBitmap({static_cast<UINT32>(w), static_cast<UINT32>(h)}, nullptr, 0, &props, bitmap.put()));
        return bitmap;
    }
    template <typename Paint>
    winrt::com_ptr<ID2D1Bitmap1> Frame(int w, int h, Paint&& paint) {
        auto target = NewTarget(w, h);
        m_dc->SetTarget(target.get());
        m_dc->BeginDraw();
        m_dc->SetTransform(D2D1::Matrix3x2F::Identity());
        m_dc->Clear(Hex(0x101014));
        paint(m_dc.get());
        m_dc->EndDraw();
        m_dc->SetTarget(nullptr);
        return target;
    }

    bool Readback(ID2D1Bitmap1* source, Pixels& out) {
        auto size = source->GetPixelSize();
        auto props = D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_CPU_READ | D2D1_BITMAP_OPTIONS_CANNOT_DRAW,
                                             D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
        winrt::com_ptr<ID2D1Bitmap1> cpu;
        if (FAILED(m_dc->CreateBitmap(size, nullptr, 0, &props, cpu.put()))) return false;
        if (FAILED(cpu->CopyFromBitmap(nullptr, source, nullptr))) return false;
        D2D1_MAPPED_RECT mapped{};
        if (FAILED(cpu->Map(D2D1_MAP_OPTIONS_READ, &mapped))) return false;
        out.w = static_cast<int>(size.width);
        out.h = static_cast<int>(size.height);
        out.px.resize(static_cast<size_t>(out.w) * out.h);
        for (int y = 0; y < out.h; y++) std::memcpy(&out.px[static_cast<size_t>(y) * out.w], mapped.bits + static_cast<size_t>(y) * mapped.pitch, out.w * 4);
        cpu->Unmap();
        return true;
    }

    bool SavePng(ID2D1Bitmap1* bitmap, fs::path const& path) {
        Pixels p;
        if (!Readback(bitmap, p)) return false;
        for (auto& v : p.px) v |= 0xFF000000u;  // opaque frames (premultiplied = straight)
        auto* wic = m_gpu.Wic();
        winrt::com_ptr<IWICStream> stream;
        winrt::com_ptr<IWICBitmapEncoder> encoder;
        winrt::com_ptr<IWICBitmapFrameEncode> frame;
        std::error_code ec;
        fs::create_directories(path.parent_path(), ec);
        if (FAILED(wic->CreateStream(stream.put())) || FAILED(stream->InitializeFromFilename(path.c_str(), GENERIC_WRITE)) ||
            FAILED(wic->CreateEncoder(GUID_ContainerFormatPng, nullptr, encoder.put())) || FAILED(encoder->Initialize(stream.get(), WICBitmapEncoderNoCache)) ||
            FAILED(encoder->CreateNewFrame(frame.put(), nullptr)) || FAILED(frame->Initialize(nullptr)))
            return false;
        frame->SetSize(p.w, p.h);
        WICPixelFormatGUID format = GUID_WICPixelFormat32bppBGRA;
        frame->SetPixelFormat(&format);
        bool ok = SUCCEEDED(frame->WritePixels(p.h, p.w * 4, static_cast<UINT>(p.px.size() * 4), reinterpret_cast<BYTE*>(p.px.data()))) &&
                  SUCCEEDED(frame->Commit()) && SUCCEEDED(encoder->Commit());
        return ok;
    }

    // A strip of frames, side by side (every `every`th).
    void SaveStrip(std::vector<winrt::com_ptr<ID2D1Bitmap1>> const& frames, int every, float scale, fs::path const& path, std::vector<std::wstring> const& labels) {
        if (frames.empty()) return;
        auto size = frames[0]->GetPixelSize();
        int n = static_cast<int>((frames.size() + every - 1) / every);
        float fw = size.width * scale, fh = size.height * scale;
        int W = static_cast<int>(n * (fw + 6) + 6), H = static_cast<int>(fh + 40);
        auto sheet = NewTarget(W, H);
        m_dc->SetTarget(sheet.get());
        m_dc->BeginDraw();
        m_dc->SetTransform(D2D1::Matrix3x2F::Identity());
        m_dc->Clear(Hex(0x1B1B1F));
        for (int i = 0; i < n; i++) {
            size_t k = static_cast<size_t>(i) * every;
            float x = 6 + i * (fw + 6);
            m_dc->DrawBitmap(frames[k].get(), D2D1::RectF(x, 34, x + fw, 34 + fh), 1, D2D1_INTERPOLATION_MODE_LINEAR);
            if (k < labels.size()) Caption(labels[k].c_str(), x + 2, 8, 13, Hex(0xE8E8EE));
        }
        m_dc->EndDraw();
        m_dc->SetTarget(nullptr);
        SavePng(sheet.get(), path);
    }

    // Everything, into the output folder.
    int ExportAll() {
        std::error_code ec;
        fs::create_directories(m_out, ec);
        auto t0 = std::chrono::steady_clock::now();
        std::ostringstream report;
        report << "{\n  \"tool\": \"ydesk --material-lab --export\",\n";
        {
            wchar_t exe[MAX_PATH]{};
            GetModuleFileNameW(nullptr, exe, MAX_PATH);
            report << "  \"exe\": \"" << Escape(Narrow(exe)) << "\",\n";
            OSVERSIONINFOEXW os{sizeof(os)};
            using RtlGetVersion = LONG(WINAPI*)(OSVERSIONINFOEXW*);
            if (auto get = reinterpret_cast<RtlGetVersion>(reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "RtlGetVersion")))) get(&os);
            report << "  \"windowsBuild\": " << os.dwBuildNumber << ",\n";
            report << "  \"shaderBytes\": " << GlassFieldShader().size() << ",\n";
        }
        // 1. The comparison sheets.
        for (int bg = 0; bg < kMatrixBgs; bg++) {
            SetBackground(bg);
            auto sheet = RenderMatrix(1.0f);
            SavePng(sheet.get(), m_out / (L"matrix-" + std::to_wstring(bg) + L"-" + std::wstring(BgName(bg), BgName(bg) + strlen(BgName(bg))) + L".png"));
        }
        SetBackground(Wallpaper);
        SavePng(RenderMatrix(1.5f).get(), m_out / L"matrix-7-wallpaper@150.png");
        SetBackground(Blocks);
        SavePng(RenderViews(false).get(), m_out / L"views-field-light.png");
        SavePng(RenderViews(true).get(), m_out / L"views-field-dark.png");
        // 2. Measurements.
        report << "  \"registration\": " << MeasureRegistration() << ",\n";
        report << "  \"fold\": " << MeasureFold() << ",\n";
        report << "  \"timing\": " << MeasureTiming() << ",\n";
        // 3. Motion: the opening and the page changes, 120 Hz steps, frames at 60 Hz.
        SetBackground(Wallpaper);
        {
            std::ofstream csv(m_out / L"open.csv");
            csv << "t_ms,open,squash,width,height,width_ratio,height_ratio,area_ratio\n";
            std::vector<winrt::com_ptr<ID2D1Bitmap1>> frames;
            std::vector<std::wstring> labels;
            OpenReset(true);
            float t = 0;
            for (int step = 0; step <= 120; step++) {
                if (step % 2 == 0) {
                    frames.push_back(Frame(kOpenW, kOpenH, [&](ID2D1DeviceContext* dc) { PaintOpen(dc); }));
                    wchar_t l[32];
                    swprintf_s(l, L"%.0f ms", t * 1000);
                    labels.push_back(l);
                    SavePng(frames.back().get(), m_out / L"open" / (L"frame-" + Pad3(step / 2) + L".png"));
                }
                auto r = OpenRect(620);
                float w = r.right - r.left, h = r.bottom - r.top;
                char line[200];
                sprintf_s(line, "%.1f,%.4f,%.4f,%.2f,%.2f,%.4f,%.4f,%.4f\n", t * 1000, m_openState.motion.Open(), m_openState.motion.Squash(), w, h, w / 460, h / 420,
                          (w * h) / (460.0f * 420.0f * std::pow(0.9f + 0.1f * m_openState.motion.Open(), 2.0f)));
                csv << line;
                OpenStep(1 / 120.0f);
                t += 1 / 120.0f;
            }
            SaveStrip(frames, 4, 0.42f, m_out / L"open-strip.png", labels);
            Encode(L"open", 60);
        }
        {
            std::ofstream csv(m_out / L"pages.csv");
            csv << "t_ms,segment,lead_open,lead_squash,lead_width,lead_height,lead_width_ratio,lead_height_ratio,lead_area_ratio,lead_center_y,max_step_px\n";
            std::vector<winrt::com_ptr<ID2D1Bitmap1>> frames;
            std::vector<std::wstring> labels;
            int frame = 0;
            float t = 0;
            struct Segment {
                int to;
                bool interrupt;
                float seconds;
            };
            m_pages = {};
            Segment const segments[] = {{1, false, 0.9f}, {2, false, 0.9f}, {0, true, 1.0f}};
            for (int s = 0; s < 3; s++) {
                PagesGo(segments[s].to, segments[s].interrupt);
                auto e = PageElements(segments[s].to)[0];
                float ew = e.rect.right - e.rect.left, eh = e.rect.bottom - e.rect.top;
                D2D1_RECT_F last = PagesLead();
                for (float local = 0; local <= segments[s].seconds; local += 1 / 120.0f) {
                    auto r = PagesLead();
                    float w = r.right - r.left, h = r.bottom - r.top;
                    float jump = std::max({std::fabs(r.left - last.left), std::fabs(r.top - last.top), std::fabs(r.right - last.right), std::fabs(r.bottom - last.bottom)});
                    last = r;
                    char line[256];
                    float sc = 0.92f + 0.08f * m_pages.in[0].Open();
                    sprintf_s(line, "%.1f,%d,%.4f,%.4f,%.2f,%.2f,%.4f,%.4f,%.4f,%.2f,%.2f\n", t * 1000, s, m_pages.in[0].Open(), m_pages.in[0].Squash(), w, h, w / (ew * sc),
                              h / (eh * sc), (w * h) / (ew * eh * sc * sc), (r.top + r.bottom) / 2, jump);
                    csv << line;
                    if (frame % 2 == 0) {
                        auto f = Frame(kPagesW, kPagesH, [&](ID2D1DeviceContext* dc) { PaintPages(dc); });
                        SavePng(f.get(), m_out / L"pages" / (L"frame-" + Pad3(frame / 2) + L".png"));
                        if ((frame / 2) % 3 == 0 && frames.size() < 40) {
                            frames.push_back(f);
                            wchar_t l[32];
                            swprintf_s(l, L"%.0f ms", t * 1000);
                            labels.push_back(l);
                        }
                    }
                    frame++;
                    PagesStep(1 / 120.0f);
                    t += 1 / 120.0f;
                }
            }
            SaveStrip(frames, 1, 0.3f, m_out / L"pages-strip.png", labels);
            Encode(L"pages", 60);
        }
        double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
        report << "  \"exportSeconds\": " << seconds << "\n}\n";
        std::ofstream(m_out / L"report.json") << report.str();
        Log(L"Material lab: export done in %.1f s", seconds);
        return 0;
    }

    // ---- the interactive window -------------------------------------------------------
    int RunWindow(HINSTANCE instance) {
        WNDCLASSEXW wc{sizeof(wc)};
        wc.lpfnWndProc = &Lab::Proc;
        wc.hInstance = instance;
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.lpszClassName = L"YDeskMaterialLab";
        RegisterClassExW(&wc);
        s_lab = this;
        RECT r{0, 0, 1860, 940};
        AdjustWindowRectEx(&r, WS_OVERLAPPEDWINDOW, FALSE, 0);
        m_hwnd = CreateWindowExW(WS_EX_NOREDIRECTIONBITMAP, wc.lpszClassName, L"YDesk material lab", WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT,
                                 r.right - r.left, r.bottom - r.top, nullptr, nullptr, instance, nullptr);
        auto const& c = m_gpu.Compositor();
        winrt::com_ptr<interop::ICompositorDesktopInterop> desktop;
        winrt::check_hresult(winrt::get_unknown(c)->QueryInterface(interop::IID_ICompositorDesktopInterop, desktop.put_void()));
        winrt::check_hresult(desktop->CreateDesktopWindowTarget(m_hwnd, FALSE, winrt::put_abi(m_target)));
        m_sprite = c.CreateSpriteVisual();
        m_target.Root(m_sprite);
        ShowWindow(m_hwnd, SW_SHOW);
        OpenReset(true);
        m_pages = {};
        PagesGo(0);
        m_pages.in.clear();
        m_pages.in.assign(PageElements(0).size(), ElasticMotion(PageTuning()));
        for (auto& m : m_pages.in) m.Reset(1);
        m_pages.out.clear();
        m_dirty = true;
        MSG msg{};
        auto last = std::chrono::steady_clock::now();
        while (true) {
            bool animating = !m_paused && (!OpenSettled() || !PagesSettled());
            if (animating || m_dirty || m_step) {
                while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
                    if (msg.message == WM_QUIT) return 0;
                    TranslateMessage(&msg);
                    DispatchMessageW(&msg);
                }
                auto now = std::chrono::steady_clock::now();
                float dt = std::chrono::duration<float>(now - last).count();
                last = now;
                if (m_step) dt = 1 / 60.0f;
                else if (m_paused) dt = 0;
                dt *= m_slow ? 0.2f : 1.0f;
                OpenStep(dt);
                PagesStep(dt);
                m_step = false;
                Present();
                m_dirty = false;
                DwmFlush();
            } else {
                if (GetMessageW(&msg, nullptr, 0, 0) <= 0) return 0;
                TranslateMessage(&msg);
                DispatchMessageW(&msg);
                last = std::chrono::steady_clock::now();
            }
        }
    }

private:
    static constexpr float kRampX0 = 600;

    static std::string Escape(std::string s) {
        std::string out;
        for (char ch : s) {
            if (ch == '\\' || ch == '"') out += '\\';
            out += ch;
        }
        return out;
    }
    static std::wstring Pad3(int n) {
        wchar_t b[8];
        swprintf_s(b, L"%03d", n);
        return b;
    }

    // An MP4 of a frame folder, if an ffmpeg.exe is around (PATH or the
    // project's known install); otherwise the PNG frames stay as they are.
    void Encode(std::wstring const& folder, int fps) {
        std::vector<std::wstring> candidates{L"ffmpeg.exe"};
        WIN32_FIND_DATAW found{};
        HANDLE h = FindFirstFileW(L"D:\\Program Files\\ffmpeg*", &found);
        if (h != INVALID_HANDLE_VALUE) {
            candidates.insert(candidates.begin(), std::wstring(L"D:\\Program Files\\") + found.cFileName + L"\\bin\\ffmpeg.exe");
            FindClose(h);
        }
        for (auto const& exe : candidates) {
            std::wstring command = L"\"" + exe + L"\" -y -loglevel error -framerate " + std::to_wstring(fps) + L" -i \"" + (m_out / folder / L"frame-%03d.png").wstring() +
                                   L"\" -c:v libx264 -pix_fmt yuv420p -crf 16 \"" + (m_out / (folder + L".mp4")).wstring() + L"\"";
            STARTUPINFOW si{sizeof(si)};
            si.dwFlags = STARTF_USESHOWWINDOW;
            si.wShowWindow = SW_HIDE;
            PROCESS_INFORMATION pi{};
            if (!CreateProcessW(nullptr, command.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) continue;
            WaitForSingleObject(pi.hProcess, 120000);
            DWORD code = 1;
            GetExitCodeProcess(pi.hProcess, &code);
            CloseHandle(pi.hThread);
            CloseHandle(pi.hProcess);
            if (code == 0) return;
        }
        Log(L"Material lab: no ffmpeg, %ls stays as PNG frames", folder.c_str());
    }

    void WaitGpu() {
        if (!m_done) return;
        auto* ctx = m_gpu.Context();
        ctx->End(m_done.get());
        BOOL done = FALSE;
        while (ctx->GetData(m_done.get(), &done, sizeof(done), 0) == S_FALSE) YieldProcessor();
    }

public:
    // ---- one shot over a picture (the Studio comparison) -----------------------------------
    // `picture` is the "screen"; the glass sits at x, y, w, h with corner
    // radius `radius` (all px) at `scale` px per dip, drawn by the Studio
    // engine and by the glass field: <out>\studio.png, <out>\field.png.
    bool GlassShot(fs::path const& picture, float x, float y, float w, float h, float radius, float scale) {
        auto bitmap = LoadPicture(picture);
        if (!bitmap) {
            Log(L"Glass shot: cannot read %ls", picture.c_str());
            return false;
        }
        m_background = bitmap;
        m_wallpaper.UseStill(bitmap, {0, 0});
        auto size = bitmap->GetPixelSize();
        bool ok = true;
        for (GlassEngine e : {GlassEngine::Studio, GlassEngine::Field}) {
            LiquidStyle style{};
            style.radius = radius / scale;
            style.lens = 1.4f;  // (the Dock's)
            LiquidGlass glass(m_gpu, m_wallpaper, nullptr, style, scale, e);
            glass.SetOffscreen(true);
            wchar_t tone[64]{};  // YDESK_SHOT_TONE=lo,hi,depth: the tone a surface would ask for
            float lo = 0, hi = 0, depth = 0;
            if (GetEnvironmentVariableW(L"YDESK_SHOT_TONE", tone, 64) && swscanf_s(tone, L"%f,%f,%f", &lo, &hi, &depth) == 3) {
                glass.SetAdaptive(lo, hi, 1);
                glass.SetDepth(depth);
            }
            auto target = NewTarget(static_cast<int>(size.width), static_cast<int>(size.height));
            m_dc->SetTarget(target.get());
            m_dc->BeginDraw();
            m_dc->SetTransform(D2D1::Matrix3x2F::Identity());
            m_dc->DrawBitmap(bitmap.get(), D2D1::RectF(0, 0, static_cast<float>(size.width), static_cast<float>(size.height)), 1,
                             D2D1_INTERPOLATION_MODE_NEAREST_NEIGHBOR);
            glass.Layout(x, y, w, h, {0, 0}, static_cast<float>(size.width), 1.0f, x, y);
            glass.RenderTo(m_dc.get(), 0, 0);
            HRESULT hr = m_dc->EndDraw();
            m_dc->SetTarget(nullptr);
            std::wstring name = std::wstring(EngineName(glass.Engine())) + L".png";
            bool saved = SUCCEEDED(hr) && SavePng(target.get(), m_out / name);
            // The glass alone, redrawn 60 times (after 10 warm-up), waiting for the GPU each
            // time: CPU + GPU per redraw, as the Dock pays it for each new frame behind it.
            std::vector<double> ms;
            for (int i = 0; i < 70; i++) {
                auto t0 = std::chrono::steady_clock::now();
                m_dc->SetTarget(target.get());
                m_dc->BeginDraw();
                m_dc->Clear(D2D1::ColorF(0, 0, 0, 0));
                glass.RenderTo(m_dc.get(), 0, 0);
                m_dc->EndDraw();
                m_dc->SetTarget(nullptr);
                WaitGpu();
                if (i >= 10) ms.push_back(std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count());
            }
            std::sort(ms.begin(), ms.end());
            double mean = 0;
            for (double v : ms) mean += v;
            mean /= static_cast<double>(ms.size());
            Log(L"Glass shot: %ls asked, %ls drawn, %ls %ls; redraw mean %.3f ms, p95 %.3f ms", EngineName(e), EngineName(glass.Engine()), name.c_str(),
                saved ? L"written" : L"FAILED", mean, ms[ms.size() * 95 / 100]);
            ok &= saved;
        }
        return ok;
    }

    winrt::com_ptr<ID2D1Bitmap1> LoadPicture(fs::path const& path) {
        auto* wic = m_gpu.Wic();
        winrt::com_ptr<IWICBitmapDecoder> decoder;
        winrt::com_ptr<IWICBitmapFrameDecode> frame;
        winrt::com_ptr<IWICFormatConverter> converter;
        if (FAILED(wic->CreateDecoderFromFilename(path.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnLoad, decoder.put())) ||
            FAILED(decoder->GetFrame(0, frame.put())) || FAILED(wic->CreateFormatConverter(converter.put())) ||
            FAILED(converter->Initialize(frame.get(), GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeMedianCut)))
            return nullptr;
        auto props = D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_NONE, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 96, 96);
        winrt::com_ptr<ID2D1Bitmap1> bitmap;
        if (FAILED(m_dc->CreateBitmapFromWicBitmap(converter.get(), &props, bitmap.put()))) return nullptr;
        return bitmap;
    }

private:
    // ---- glass instances ---------------------------------------------------------------
    // kind: 0 panel (Start-like), 1 menu (Win+X-like), 2 dock; slot separates
    // instances that are drawn in one frame at different places.
    LiquidGlass& GlassFor(GlassEngine engine, int kind, float scale, int slot = 0) {
        auto key = std::make_tuple(static_cast<int>(engine), kind, static_cast<int>(scale * 100), slot);
        auto it = m_glass.find(key);
        if (it != m_glass.end()) return *it->second;
        LiquidStyle style = kind == 2 ? LiquidStyle{} : PanelStyle(30);
        auto glass = std::make_unique<LiquidGlass>(m_gpu, m_wallpaper, nullptr, style, scale, engine);
        glass->SetOffscreen(true);
        auto& ref = *glass;
        m_glass.emplace(key, std::move(glass));
        return ref;
    }
    LiquidGlass& PageGlass(int page, size_t index, float radius) {
        auto key = std::make_tuple(100 + page, static_cast<int>(index), static_cast<int>(radius), 0);
        auto it = m_glass.find(key);
        if (it != m_glass.end()) return *it->second;
        LiquidStyle style = PanelStyle(radius);
        style.shadowBlur = 14;
        style.shadowOffset = 6;
        style.shadowOpacity = 0.16f;
        auto glass = std::make_unique<LiquidGlass>(m_gpu, m_wallpaper, nullptr, style, 1.0f, GlassEngine::Field);
        glass->SetOffscreen(true);
        auto& ref = *glass;
        m_glass.emplace(key, std::move(glass));
        return ref;
    }
    // The glass button's forced looks, as SolveGlass gives them (Light: what
    // is behind at full range; Dark: whites to the profile's grey, dimmed).
    void Look(LiquidGlass& glass, int kind, bool dark) {
        GlassProfile p = ProfileFor(kind == 2 ? ydesk::Glass::Compact : ydesk::Glass::Regular);
        float mean = BackgroundMean();
        float lo = 0.02f + (p.lift - 0.02f) * (1 - Smooth(0.06f, 0.28f, mean));
        float hi = dark ? p.hiMin : 1.0f;
        if (kind == 2) {  // the dock has no adaptive range of its own
            lo = LiquidStyle{}.lift;
            hi = 1;
        }
        glass.SetAdaptive(lo, hi, 1.0f);
        glass.SetDepth(dark ? 1.0f : 0.0f);
    }
    float BackgroundMean() {
        if (m_meanFor == m_bg) return m_mean;
        Pixels p;
        m_mean = 0.5f;
        if (Readback(m_background.get(), p)) {
            double sum = 0;
            for (size_t i = 0; i < p.px.size(); i += 97) sum += LinearToSrgb(RelativeLuminance(p.px[i]));
            m_mean = static_cast<float>(sum / (p.px.size() / 97.0));
        }
        m_meanFor = m_bg;
        return m_mean;
    }

    // ---- drawing helpers ------------------------------------------------------------------
    winrt::com_ptr<IDWriteTextLayout> TextLayout(std::wstring const& text, float size, DWRITE_FONT_WEIGHT weight = DWRITE_FONT_WEIGHT_NORMAL, float width = 4000) {
        winrt::com_ptr<IDWriteTextFormat> format;
        m_gpu.DWrite()->CreateTextFormat(L"Segoe UI Variable Text", nullptr, weight, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, size, L"", format.put());
        if (!format) return nullptr;
        format->SetWordWrapping(width < 3999 ? DWRITE_WORD_WRAPPING_WRAP : DWRITE_WORD_WRAPPING_NO_WRAP);
        winrt::com_ptr<IDWriteTextLayout> layout;
        m_gpu.DWrite()->CreateTextLayout(text.c_str(), static_cast<UINT32>(text.size()), format.get(), width, 2000, layout.put());
        return layout;
    }
    // White words with the soft dark halo YDesk gives them (`halo` its opacity).
    void Words(std::wstring const& text, float x, float y, float size, float alpha, float halo, DWRITE_FONT_WEIGHT weight = DWRITE_FONT_WEIGHT_NORMAL) {
        auto layout = TextLayout(text, size, weight);
        if (!layout) return;
        if (halo > 0) {
            winrt::com_ptr<ID2D1CommandList> list;
            m_dc->CreateCommandList(list.put());
            winrt::com_ptr<ID2D1Image> target;
            m_dc->GetTarget(target.put());
            D2D1_MATRIX_3X2_F before{};
            m_dc->GetTransform(&before);
            m_dc->SetTarget(list.get());
            m_dc->SetTransform(D2D1::Matrix3x2F::Identity());
            winrt::com_ptr<ID2D1SolidColorBrush> ink;
            m_dc->CreateSolidColorBrush(D2D1::ColorF(1, 1, 1, 1), ink.put());
            m_dc->DrawTextLayout({0, 0}, layout.get(), ink.get());
            m_dc->SetTarget(target.get());
            m_dc->SetTransform(before);
            list->Close();
            winrt::com_ptr<ID2D1Effect> shadow;
            m_dc->CreateEffect(interop::CLSID_Shadow, shadow.put());
            shadow->SetInput(0, list.get());
            shadow->SetValue(D2D1_SHADOW_PROP_BLUR_STANDARD_DEVIATION, 2.5f);
            shadow->SetValue(D2D1_SHADOW_PROP_COLOR, D2D1_VECTOR_4F{0, 0, 0, halo});
            m_dc->DrawImage(shadow.get(), D2D1::Point2F(x, y + 1));
        }
        winrt::com_ptr<ID2D1SolidColorBrush> brush;
        m_dc->CreateSolidColorBrush(D2D1::ColorF(1, 1, 1, alpha), brush.put());
        m_dc->DrawTextLayout({x, y}, layout.get(), brush.get());
    }
    void Caption(wchar_t const* text, float x, float y, float size, D2D1_COLOR_F color, bool shadow = false) {
        auto layout = TextLayout(text, size, DWRITE_FONT_WEIGHT_SEMI_BOLD);
        if (!layout) return;
        winrt::com_ptr<ID2D1SolidColorBrush> brush;
        if (shadow) {
            m_dc->CreateSolidColorBrush(D2D1::ColorF(0, 0, 0, 0.55f), brush.put());
            m_dc->DrawTextLayout({x + 1, y + 1}, layout.get(), brush.get());
            brush = nullptr;
        }
        m_dc->CreateSolidColorBrush(color, brush.put());
        m_dc->DrawTextLayout({x, y}, layout.get(), brush.get());
    }
    void Fill(D2D1_RECT_F r, float radius, D2D1_COLOR_F color) {
        winrt::com_ptr<ID2D1SolidColorBrush> brush;
        m_dc->CreateSolidColorBrush(color, brush.put());
        m_dc->FillRoundedRectangle(D2D1::RoundedRect(r, radius, radius), brush.get());
    }
    void Tile(float x, float y, float s, unsigned top, unsigned bottom) {  // an app-icon-like square (original, plain)
        D2D1_GRADIENT_STOP stops[] = {{0, Hex(top)}, {1, Hex(bottom)}};
        winrt::com_ptr<ID2D1GradientStopCollection> collection;
        m_dc->CreateGradientStopCollection(stops, 2, collection.put());
        winrt::com_ptr<ID2D1LinearGradientBrush> brush;
        m_dc->CreateLinearGradientBrush({{x, y}, {x, y + s}}, collection.get(), brush.put());
        m_dc->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(x, y, x + s, y + s), s * 0.235f, s * 0.235f), brush.get());
    }

    // What sits on each piece of glass (original placeholder content).
    void Content(int kind, float x, float y, float w, float h, float scale, bool dark, float alpha) {
        float halo = dark ? 0.70f : 0.20f;
        auto S = [&](float v) { return v * scale; };
        static unsigned const colours[][2] = {{0x5AC8FA, 0x147EFB}, {0xFFD54F, 0xF57C00}, {0x81C784, 0x2E7D32}, {0xF48FB1, 0xC2185B},
                                              {0xB39DDB, 0x5E35B1}, {0x80DEEA, 0x00838F}, {0xFFAB91, 0xD84315}, {0xE0E0E0, 0x757575}};
        if (kind == 0 || kind == 3) {  // a Start-like panel
            float pw = kind == 3 ? w : w;
            Fill(D2D1::RectF(x + S(16), y + S(14), x + pw - S(16), y + S(14) + S(34)), S(17), D2D1::ColorF(1, 1, 1, 0.14f * alpha));
            Words(L"Type to search", x + S(46), y + S(20), S(13), 0.62f * alpha, halo);
            Words(L"Pinned", x + S(26), y + S(62), S(13), 0.95f * alpha, halo, DWRITE_FONT_WEIGHT_SEMI_BOLD);
            static wchar_t const* const names[] = {L"Mail", L"Photos", L"Music", L"Files", L"Notes", L"Maps", L"Clock", L"设置"};
            int cols = kind == 3 ? 4 : 4;
            float cell = (pw - S(32)) / cols;
            for (int i = 0; i < 8; i++) {
                float cx = x + S(16) + (i % cols) * cell + cell / 2, cy = y + S(92) + (i / cols) * S(80);
                Tile(cx - S(20), cy, S(40), colours[i][0], colours[i][1]);
                auto layout = TextLayout(names[i], S(11.5f));
                DWRITE_TEXT_METRICS m{};
                if (layout) layout->GetMetrics(&m);
                Words(names[i], cx - m.width / 2, cy + S(44), S(11.5f), 0.92f * alpha, halo);
            }
            if (kind == 3) Words(L"All apps   ·   液态玻璃 示例", x + S(26), y + h - S(48), S(13), 0.9f * alpha, halo);
        } else if (kind == 1) {  // a Win+X-like menu
            static wchar_t const* const rows[] = {L"Installed apps", L"Power Options", L"Event Viewer", L"System", L"Device Manager", L"Terminal", L"Task Manager", L"设置"};
            for (int i = 0; i < 8; i++) {
                float ry = y + S(10) + i * S(30);
                if (i == 2) Fill(D2D1::RectF(x + S(8), ry + S(1), x + w - S(8), ry + S(29)), S(14), D2D1::ColorF(1, 1, 1, 0.15f * alpha));
                Words(rows[i], x + S(26), ry + S(6), S(13.5f), 0.94f * alpha, halo);
            }
        } else if (kind == 2) {  // the dock
            int n = 9;
            float icon = S(48), gap = (w - n * icon) / (n + 1);
            for (int i = 0; i < n; i++) Tile(x + gap + i * (icon + gap), y + (h - icon) / 2, icon, colours[i % 8][0], colours[i % 8][1]);
        } else if (kind >= 10 && kind <= 13) {  // control tiles
            static wchar_t const* const labels[] = {L"Wi-Fi", L"Bluetooth", L"Focus", L"Mirror"};
            float r = std::min(w, h);
            Fill(D2D1::RectF(x + r * 0.16f, y + r * 0.16f, x + r * 0.16f + r * 0.30f, y + r * 0.16f + r * 0.30f), r * 0.15f,
                 kind == 10 || kind == 11 ? Hex(0x2F8CFF, 0.95f) : D2D1::ColorF(1, 1, 1, 0.22f));
            Words(labels[kind - 10], x + r * 0.16f, y + r * 0.62f, 15, 0.95f, 0.25f, DWRITE_FONT_WEIGHT_SEMI_BOLD);
        } else if (kind == 14) {  // a wide slider
            Fill(D2D1::RectF(x + 24, y + h / 2 - 7, x + w - 24, y + h / 2 + 7), 7, D2D1::ColorF(1, 1, 1, 0.22f));
            Fill(D2D1::RectF(x + 24, y + h / 2 - 7, x + 24 + (w - 48) * 0.62f, y + h / 2 + 7), 7, D2D1::ColorF(1, 1, 1, 0.92f));
        } else if (kind == 20) {  // media
            Tile(x + 28, y + 28, 120, 0xFF8A65, 0x8E24AA);
            Words(L"Glass Garden", x + 164, y + 46, 19, 0.96f, 0.25f, DWRITE_FONT_WEIGHT_SEMI_BOLD);
            Words(L"Y Studio · 晨光", x + 164, y + 76, 14, 0.7f, 0.25f);
            Fill(D2D1::RectF(x + 28, y + 190, x + w - 28, y + 196), 3, D2D1::ColorF(1, 1, 1, 0.25f));
            Fill(D2D1::RectF(x + 28, y + 190, x + 28 + (w - 56) * 0.38f, y + 196), 3, D2D1::ColorF(1, 1, 1, 0.9f));
            winrt::com_ptr<ID2D1SolidColorBrush> ink;
            m_dc->CreateSolidColorBrush(D2D1::ColorF(1, 1, 1, 0.95f), ink.put());
            float cy = y + 270, cx = x + w / 2;
            winrt::com_ptr<ID2D1PathGeometry> play;
            m_gpu.D2DFactory()->CreatePathGeometry(play.put());
            winrt::com_ptr<ID2D1GeometrySink> sink;
            play->Open(sink.put());
            sink->BeginFigure({cx - 14, cy - 20}, D2D1_FIGURE_BEGIN_FILLED);
            sink->AddLine({cx + 22, cy});
            sink->AddLine({cx - 14, cy + 20});
            sink->EndFigure(D2D1_FIGURE_END_CLOSED);
            sink->Close();
            m_dc->FillGeometry(play.get(), ink.get());
            for (int side = -1; side <= 1; side += 2) {
                float sx = cx + side * 96;
                m_dc->FillRectangle(D2D1::RectF(sx - 14, cy - 14, sx - 9, cy + 14), ink.get());
                m_dc->FillRectangle(D2D1::RectF(sx - 4, cy - 14, sx + 1, cy + 14), ink.get());
                m_dc->FillRectangle(D2D1::RectF(sx + 6, cy - 14, sx + 11, cy + 14), ink.get());
            }
            Words(L"Next: Morning Light · YDesk demo", x + 28, y + h - 52, 13, 0.6f, 0.25f);
        } else if (kind >= 30 && kind <= 35) {  // connection toggles
            bool on = kind == 30 || kind == 31 || kind == 33;
            float r = std::min(w, h) / 2;
            Fill(D2D1::RectF(x + w / 2 - r * 0.42f, y + h / 2 - r * 0.42f, x + w / 2 + r * 0.42f, y + h / 2 + r * 0.42f), r * 0.42f,
                 on ? Hex(kind == 31 ? 0x34C759 : 0x2F8CFF, 0.95f) : D2D1::ColorF(1, 1, 1, 0.2f));
        } else if (kind == 36) {
            Words(L"Network · 已连接", x + 26, y + 26, 16, 0.95f, 0.25f, DWRITE_FONT_WEIGHT_SEMI_BOLD);
            Words(L"YDesk-Lab-5G", x + 26, y + 56, 13, 0.7f, 0.25f);
        }
    }

    void PaintBackground(int bg) {
        auto* dc = m_dc.get();
        float W = kCanvasW, H = kCanvasH;
        auto brush = [&](D2D1_COLOR_F c) {
            winrt::com_ptr<ID2D1SolidColorBrush> b;
            dc->CreateSolidColorBrush(c, b.put());
            return b;
        };
        switch (bg) {
            case White: dc->Clear(Hex(0xFFFFFF)); break;
            case LightGrey: dc->Clear(Hex(0xD8D8DD)); break;
            case MidGrey: dc->Clear(Hex(0x7E7E84)); break;
            case NearBlack: dc->Clear(Hex(0x0E0E12)); break;
            case Blocks: {
                dc->Clear(Hex(0x3A3F4B));
                static unsigned const c[] = {0xE94B3C, 0xF5A623, 0xF8E71C, 0x7ED321, 0x4A90E2, 0x9013FE, 0xFF6FB5, 0x50E3C2, 0xFFFFFF, 0x1F2A44, 0x00B8D4, 0xC0CA33};
                int i = 0;
                for (float y = 20; y < H; y += 150)
                    for (float x = 20; x < W; x += 150) Fill(D2D1::RectF(x, y, x + 120, y + 120), 26, Hex(c[(i++ * 7) % 12]));
                break;
            }
            case FineText: {
                dc->Clear(Hex(0xFFFFFF));
                std::wstring para =
                    L"The quick brown fox jumps over the lazy dog. 液态玻璃应当让文字清晰，同时保留背后内容的层次。 Settings, Terminal, Device Manager 1234567890 "
                    L"设备管理器 任务管理器 文件资源管理器 Lorem ipsum dolor sit amet, consectetur adipiscing elit. ";
                std::wstring text;
                for (int i = 0; i < 60; i++) text += para;
                auto layout = TextLayout(text, 13, DWRITE_FONT_WEIGHT_NORMAL, W - 40);
                if (layout) dc->DrawTextLayout({20, 16}, layout.get(), brush(Hex(0x1A1A1A)).get());
                dc->FillRectangle(D2D1::RectF(0, 600, W, 640), brush(Hex(0x1F6FEB)).get());
                break;
            }
            case Gradient: {
                D2D1_GRADIENT_STOP stops[] = {{0, Hex(0x1D3B8B)}, {0.55f, Hex(0xC94F7C)}, {1, Hex(0xF59E5B)}};
                winrt::com_ptr<ID2D1GradientStopCollection> collection;
                dc->CreateGradientStopCollection(stops, 3, collection.put());
                winrt::com_ptr<ID2D1LinearGradientBrush> g;
                dc->CreateLinearGradientBrush({{0, 0}, {W, H}}, collection.get(), g.put());
                dc->FillRectangle(D2D1::RectF(0, 0, W, H), g.get());
                break;
            }
            case Wallpaper: {
                D2D1_GRADIENT_STOP stops[] = {{0, Hex(0x0F4C5C)}, {0.5f, Hex(0x2C7A6B)}, {1, Hex(0x153B2E)}};
                winrt::com_ptr<ID2D1GradientStopCollection> collection;
                dc->CreateGradientStopCollection(stops, 3, collection.put());
                winrt::com_ptr<ID2D1LinearGradientBrush> g;
                dc->CreateLinearGradientBrush({{0, 0}, {W * 0.3f, H}}, collection.get(), g.put());
                dc->FillRectangle(D2D1::RectF(0, 0, W, H), g.get());
                Lcg rng{7};
                static unsigned const petals[] = {0xFF8FB1, 0xFFD1DC, 0xFFFFFF, 0xFFE066, 0xF06292, 0xBA68C8, 0xFFB74D, 0x9CCC65};
                for (int i = 0; i < 90; i++) {
                    float cx = rng.Next() * W, cy = rng.Next() * H, r = 30 + rng.Next() * 120;
                    unsigned col = petals[static_cast<int>(rng.Next() * 8) % 8];
                    D2D1_GRADIENT_STOP s[] = {{0, Hex(col, 0.95f)}, {0.55f, Hex(col, 0.75f)}, {1, Hex(col, 0)}};
                    winrt::com_ptr<ID2D1GradientStopCollection> sc;
                    dc->CreateGradientStopCollection(s, 3, sc.put());
                    winrt::com_ptr<ID2D1RadialGradientBrush> rb;
                    dc->CreateRadialGradientBrush(D2D1::RadialGradientBrushProperties({cx, cy}, {0, 0}, r, r * (0.6f + 0.4f * rng.Next())), sc.get(), rb.put());
                    dc->FillEllipse(D2D1::Ellipse({cx, cy}, r, r), rb.get());
                    if (i % 3 == 0) dc->FillEllipse(D2D1::Ellipse({cx, cy}, r * 0.16f, r * 0.16f), brush(Hex(0xFFE082, 0.9f)).get());
                }
                // A few hard edges (leaves, a window frame) for the lens to bend.
                for (int i = 0; i < 14; i++) {
                    float x = rng.Next() * W, y = rng.Next() * H;
                    dc->FillRectangle(D2D1::RectF(x, y, x + 6 + rng.Next() * 10, y + 160 + rng.Next() * 300), brush(Hex(0x1B5E20, 0.85f)).get());
                }
                break;
            }
            case Checker: {
                dc->Clear(Hex(0xE6E6E6));
                auto dark = brush(Hex(0x262626));
                for (int y = 0; y < H; y += 16)
                    for (int x = (y / 16) % 2 * 16; x < W; x += 32) dc->FillRectangle(D2D1::RectF(static_cast<float>(x), static_cast<float>(y), x + 16.0f, y + 16.0f), dark.get());
                auto red = brush(Hex(0xFF2D2D)), blue = brush(Hex(0x2D6BFF));
                for (int x = 0; x < W; x += 64) dc->FillRectangle(D2D1::RectF(x + 0.0f, 0, x + 2.0f, H), red.get());
                for (int y = 0; y < H; y += 64) dc->FillRectangle(D2D1::RectF(0, y + 0.0f, W, y + 2.0f), blue.get());
                break;
            }
            case Ramp: {
                dc->Clear(Hex(0x000000));
                for (int x = 0; x < 256; x++) {
                    float v = x / 255.0f;
                    dc->FillRectangle(D2D1::RectF(kRampX0 + x, 0, kRampX0 + x + 1, H), brush(D2D1::ColorF(v, v, v, 1)).get());
                }
                dc->FillRectangle(D2D1::RectF(kRampX0 + 256, 0, W, H), brush(Hex(0xFFFFFF)).get());
                break;
            }
        }
    }

    // ---- window ---------------------------------------------------------------------------
    void Present() {
        RECT rc{};
        GetClientRect(m_hwnd, &rc);
        int W = std::max(1L, rc.right), H = std::max(1L, rc.bottom);
        if (!m_surface || W != m_surfaceW || H != m_surfaceH) {
            m_surface = m_gpu.NewSurface(W, H);
            m_sprite.Brush(m_gpu.Compositor().CreateSurfaceBrush(m_surface));
            m_sprite.Size({static_cast<float>(W), static_cast<float>(H)});
            m_surfaceW = W;
            m_surfaceH = H;
        }
        // The comparison cells are made on our own context first (they use it).
        std::vector<winrt::com_ptr<ID2D1Bitmap1>> cells;
        if (m_scene == 0) {
            for (GlassEngine e : kEngines) cells.push_back(RenderCell(e, m_dark, 1.0f, m_view));
        }
        winrt::com_ptr<ID2D1Bitmap1> motion;
        if (m_scene == 1) motion = Frame(kOpenW, kOpenH, [&](ID2D1DeviceContext* dc) { PaintOpen(dc); });
        if (m_scene == 2) motion = Frame(kPagesW, kPagesH, [&](ID2D1DeviceContext* dc) { PaintPages(dc); });
        winrt::com_ptr<interop::ICompositionDrawingSurfaceInterop> drawing;
        if (FAILED(winrt::get_unknown(m_surface)->QueryInterface(interop::IID_ICompositionDrawingSurfaceInterop, drawing.put_void()))) return;
        winrt::com_ptr<ID2D1DeviceContext> dc;
        POINT offset{};
        if (FAILED(drawing->BeginDraw(nullptr, __uuidof(ID2D1DeviceContext), dc.put_void(), &offset))) return;
        dc->SetDpi(96, 96);
        dc->SetTransform(D2D1::Matrix3x2F::Translation(static_cast<float>(offset.x), static_cast<float>(offset.y)));
        dc->Clear(Hex(0x1B1B1F));
        if (m_scene == 0) {
            for (int i = 0; i < 3; i++) dc->DrawBitmap(cells[i].get(), D2D1::RectF(10 + i * (kCellW + 10), 60, 10 + i * (kCellW + 10) + kCellW, 60 + kCellH));
        } else if (motion) {
            auto sz = motion->GetPixelSize();
            dc->DrawBitmap(motion.get(), D2D1::RectF(10, 60, 10 + static_cast<float>(sz.width), 60 + static_cast<float>(sz.height)));
        }
        drawing->EndDraw();
        wchar_t title[256];
        static wchar_t const* const views[] = {L"glass", L"transmission", L"light", L"lens map"};
        static wchar_t const* const scenes[] = {L"compare", L"open", L"pages"};
        swprintf_s(title, L"YDesk material lab — %ls · %hs · %ls · %ls%ls%ls  (Tab scene, 1-3/L/D/B/V, Space pages, O open, S slow, P pause, E export)",
                   scenes[m_scene], BgName(m_bg), m_dark ? L"Dark" : L"Light", views[m_view], m_slow ? L" · slow" : L"", m_paused ? L" · paused" : L"");
        SetWindowTextW(m_hwnd, title);
    }

    static LRESULT CALLBACK Proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
        Lab* lab = s_lab;
        if (msg == WM_DESTROY) {
            PostQuitMessage(0);
            return 0;
        }
        if (msg == WM_SIZE && lab) lab->m_dirty = true;
        if (msg == WM_KEYDOWN && lab) {
            lab->m_dirty = true;
            switch (wp) {
                case VK_ESCAPE: DestroyWindow(hwnd); break;
                case VK_TAB: lab->m_scene = (lab->m_scene + 1) % 3; break;
                case 'L': lab->m_dark = false; break;
                case 'D': lab->m_dark = true; break;
                case 'B': lab->SetBackground((lab->m_bg + 1) % kMatrixBgs); break;
                case 'V': lab->m_view = (lab->m_view + 1) % 4; break;
                case 'S': lab->m_slow = !lab->m_slow; break;
                case 'P': lab->m_paused = !lab->m_paused; break;
                case VK_RIGHT: lab->m_step = true; break;
                case 'O':
                    lab->m_scene = 1;
                    lab->OpenReset(!lab->m_openState.opening || lab->m_openState.motion.Target() < 0.5f);
                    break;
                case VK_SPACE:
                    lab->m_scene = 2;
                    lab->PagesGo((lab->m_pages.to + 1) % 3);
                    break;
                case 'E': {
                    auto frame = lab->m_scene == 0 ? lab->RenderMatrix(1.0f)
                                 : lab->m_scene == 1 ? lab->Frame(kOpenW, kOpenH, [&](ID2D1DeviceContext* dc) { lab->PaintOpen(dc); })
                                                     : lab->Frame(kPagesW, kPagesH, [&](ID2D1DeviceContext* dc) { lab->PaintPages(dc); });
                    lab->SavePng(frame.get(), lab->m_out / (L"snapshot-" + std::to_wstring(GetTickCount64()) + L".png"));
                    break;
                }
            }
            return 0;
        }
        return DefWindowProcW(hwnd, msg, wp, lp);
    }

    Gpu const& m_gpu;
    WallpaperSource& m_wallpaper;
    fs::path m_out;
    winrt::com_ptr<ID2D1DeviceContext> m_dc;
    winrt::com_ptr<ID3D11Query> m_done;
    winrt::com_ptr<ID2D1Bitmap1> m_background;
    int m_bg = Wallpaper, m_meanFor = -1;
    float m_mean = 0.5f;
    std::map<std::tuple<int, int, int, int>, std::unique_ptr<LiquidGlass>> m_glass;
    // window
    HWND m_hwnd = nullptr;
    wuc::Desktop::DesktopWindowTarget m_target{nullptr};
    wuc::SpriteVisual m_sprite{nullptr};
    wuc::CompositionDrawingSurface m_surface{nullptr};
    int m_surfaceW = 0, m_surfaceH = 0;
    int m_scene = 0, m_view = 0;
    bool m_dark = false, m_slow = false, m_paused = false, m_step = false, m_dirty = true;
    static inline Lab* s_lab = nullptr;
};

// `--glass-shot <picture> --rect x,y,w,h,radius [--scale s] [--preset <json>]`
// (with --export <folder>): one picture, the Studio engine and the field.
struct GlassShotRequest {
    std::wstring picture, rect, scale, preset;
};

// The lab's entry: output folder from --export <folder>, else
// %LOCALAPPDATA%\YDesk\material-lab (its own settings and log there).
inline int RunMaterialLab(HINSTANCE instance, std::wstring const& exportTo, GlassShotRequest const* shot = nullptr) {
    fs::path out;
    if (!exportTo.empty()) {
        out = exportTo;
    } else {
        wchar_t* base = nullptr;
        if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &base))) out = fs::path(base) / L"YDesk" / L"material-lab";
        CoTaskMemFree(base);
    }
    std::error_code ec;
    fs::create_directories(out, ec);
    LabSettingsPath() = (out / L"lab-settings.ini").wstring();  // empty: every default
    LabLogPath() = (out / L"lab.log").wstring();
    winrt::init_apartment(winrt::apartment_type::single_threaded);
    DispatcherQueueOptions options{sizeof(options), DQTYPE_THREAD_CURRENT, DQTAT_COM_STA};
    winrt::Windows::System::DispatcherQueueController queue{nullptr};
    winrt::check_hresult(CreateDispatcherQueueController(options, reinterpret_cast<PDISPATCHERQUEUECONTROLLER*>(winrt::put_abi(queue))));
    wuc::Compositor compositor;
    Gpu gpu(compositor);
    WallpaperSource wallpaper(gpu);  // never started: the lab gives it still pictures
    Log(L"Material lab: output %ls, glass field shader %zu bytes", out.c_str(), GlassFieldShader().size());
    Lab lab(gpu, wallpaper, out);
    if (shot) {
        if (!shot->preset.empty()) StudioPresetOverride() = shot->preset;
        float r[5]{};
        if (swscanf_s(shot->rect.c_str(), L"%f,%f,%f,%f,%f", &r[0], &r[1], &r[2], &r[3], &r[4]) != 5) {
            Log(L"Glass shot: --rect x,y,w,h,radius (px) needed");
            return 2;
        }
        float scale = shot->scale.empty() ? 1.0f : std::clamp(static_cast<float>(_wtof(shot->scale.c_str())), 0.5f, 4.0f);
        return lab.GlassShot(shot->picture, r[0], r[1], r[2], r[3], r[4], scale) ? 0 : 1;
    }
    return exportTo.empty() ? lab.RunWindow(instance) : lab.ExportAll();
}

}  // namespace ydesk::lab
