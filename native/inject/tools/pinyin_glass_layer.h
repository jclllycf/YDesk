#pragma once

#include <winrt/Windows.UI.Xaml.Hosting.h>

#include "../../ydesk/src/adaptive_material.h"
#include "../../ydesk/src/launchpad_material.h"
#include "pinyin_glass_brushes.h"

namespace ydesk::pinyin {

namespace hosting = xaml::Hosting;

// YDesk's live picture of what is behind the input panels (native/ydesk/src/live_backdrop_feed.h, LiveBackdropFeed::InputPanelSource):
// TextInputHost is a sandbox that cannot capture the screen, so YDesk draws the wallpaper and the windows below the panel into one
// file in this host's own temp folder, mapped here. Layout: BackdropSnapshot::LiveHead (64 bytes), then rows of `stride` bytes (BGRA).
class LiveBackdrop {
public:
    explicit LiveBackdrop(bool hardware = false) : m_hardware(hardware) {}
    ~LiveBackdrop() { if (m_head) UnmapViewOfFile(m_head); }
    struct Head { uint32_t magic; volatile LONG seq; int32_t x, y, w, h; uint32_t tick; uint32_t stride; uint32_t reserved[8]; };

    // Newest whole picture, if it changed since `seen` (the seq of the last one taken): its pixels are copied out.
    bool Take(LONG& seen, std::vector<uint8_t>& pixels, RECT& place, uint32_t& tick) {
        auto const* head = Map();
        if (!head || head->magic != 0x564C4459u) return false;
        LONG seq = head->seq;
        if ((seq & 1) || seq == seen || head->w < 16 || head->h < 16 || head->w > 1920 || head->h > 1080) return false;
        pixels.resize(static_cast<size_t>(head->w) * head->h * 4);
        auto const* rows = reinterpret_cast<uint8_t const*>(head + 1);
        for (int y = 0; y < head->h; ++y)
            memcpy(pixels.data() + static_cast<size_t>(y) * head->w * 4, rows + static_cast<size_t>(y) * head->stride, static_cast<size_t>(head->w) * 4);
        if (head->seq != seq) return false;  // (written over while copied: the next one)
        seen = seq;
        place = {head->x, head->y, head->x + head->w, head->y + head->h};
        tick = head->tick;
        return true;
    }

private:
    Head const* Map() {
        if (m_head || m_failed) return m_head;
        // This host's temp folder, else the same folder spelled from the profile (the sandbox may redirect either).
        wchar_t temp[MAX_PATH]{}, profile[MAX_PATH]{};
        GetTempPathW(MAX_PATH, temp);
        GetEnvironmentVariableW(L"LOCALAPPDATA", profile, MAX_PATH);
        std::wstring paths[2] = {std::wstring(temp) + L"ydesk-input-live.raw",
                                 std::wstring(profile) + L"\\Packages\\MicrosoftWindows.Client.CBS_cw5n1h2txyewy\\AC\\Temp\\ydesk-input-live.raw"};
        if (m_hardware) paths[0] = std::wstring(temp) + L"ydesk-hardware-live.raw";
        HANDLE file = INVALID_HANDLE_VALUE;
        DWORD errors[2]{};
        for (int i = 0; i < (m_hardware ? 1 : 2) && file == INVALID_HANDLE_VALUE; ++i) {
            file = CreateFileW(paths[i].c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr);
            if (file == INVALID_HANDLE_VALUE) errors[i] = GetLastError();
        }
        if (file == INVALID_HANDLE_VALUE) {
            if (GetTickCount64() - m_triedAt > 3000) {
                m_triedAt = GetTickCount64();
                Log(L"Input glass: no live picture file: %ls (%lu), %ls (%lu)", paths[0].c_str(), errors[0], paths[1].c_str(), errors[1]);
            }
            return nullptr;
        }
        HANDLE map = CreateFileMappingW(file, nullptr, PAGE_READONLY, 0, 0, nullptr);
        CloseHandle(file);
        if (!map) { m_failed = true; Log(L"Input glass: cannot map the live picture (%lu)", GetLastError()); return nullptr; }
        m_head = static_cast<Head const*>(MapViewOfFile(map, FILE_MAP_READ, 0, 0, 0));
        CloseHandle(map);  // (the view keeps the mapping alive)
        if (!m_head) m_failed = true;
        else Log(L"Input glass: live picture mapped");
        return m_head;
    }
    Head const* m_head = nullptr;
    bool m_hardware = false;
    bool m_failed = false;
    ULONGLONG m_triedAt = 0;
};

// Where the glass wants its picture: the host's side of the feed. The candidate bar's frame is not in any window enumeration YDesk can make,
// so this process says it: the screen rectangle of the glass and the frame's handle, written (in the host's own temp folder, mapped) every
// time the glass is laid out, and cleared when it goes. YDesk reads it, draws what is under that rectangle into the live picture.
class PictureRequest {
public:
    explicit PictureRequest(bool hardware = false) : m_hardware(hardware) {}
    ~PictureRequest() { if (m_want) UnmapViewOfFile(m_want); }
    struct Want { uint32_t magic; volatile LONG seq; uint32_t tick; int32_t active; int32_t left, top, right, bottom; uint64_t frame; };
    void Ask(RECT screen, HWND frame) {
        if (!Map()) return;
        InterlockedIncrement(&m_want->seq);
        m_want->left = screen.left; m_want->top = screen.top; m_want->right = screen.right; m_want->bottom = screen.bottom;
        m_want->frame = reinterpret_cast<uint64_t>(frame);
        m_want->tick = static_cast<uint32_t>(GetTickCount64());
        m_want->active = 1;
        InterlockedIncrement(&m_want->seq);
    }
    void Withdraw() {
        if (!m_want) return;
        InterlockedIncrement(&m_want->seq);
        m_want->active = 0;
        InterlockedIncrement(&m_want->seq);
    }

private:
    bool Map() {
        if (m_want) return true;
        if (m_failed) return false;
        wchar_t temp[MAX_PATH]{};
        GetTempPathW(MAX_PATH, temp);
        std::wstring path = std::wstring(temp) + (m_hardware ? L"ydesk-hardware-want.raw" : L"ydesk-input-want.raw");
        HANDLE file = CreateFileW(path.c_str(), GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file == INVALID_HANDLE_VALUE) { m_failed = true; Log(L"Input glass: cannot create the picture request file %ls (%lu)", path.c_str(), GetLastError()); return false; }
        HANDLE map = CreateFileMappingW(file, nullptr, PAGE_READWRITE, 0, 4096, nullptr);
        CloseHandle(file);
        if (!map) { m_failed = true; return false; }
        m_want = static_cast<Want*>(MapViewOfFile(map, FILE_MAP_WRITE, 0, 0, 0));
        CloseHandle(map);
        if (!m_want) { m_failed = true; return false; }
        m_want->magic = 0x544E5744u;  // 'DWNT'
        Log(L"Input glass: picture request file %ls", path.c_str());
        return true;
    }
    Want* m_want = nullptr;
    bool m_hardware = false;
    bool m_failed = false;
};

class InHostGlass {
public:
    explicit InHostGlass(bool hardware = false) : m_live(hardware), m_request(hardware), m_hardware(hardware) {}
    ~InHostGlass() { Detach(); Withdraw(); }

    // The picture request is withdrawn when the glass is done (the panel is gone), not when it moves to new nodes.
    void Withdraw() noexcept { try { m_request.Withdraw(); } catch (...) {} }

    void Detach() noexcept {
        if (auto layer = std::exchange(m_layer, nullptr)) {
            try { hosting::ElementCompositionPreview::SetElementChildVisual(layer, nullptr); } catch (...) {}
            try {
                if (auto panel = m_parent.get()) {
                    uint32_t index = 0;
                    auto children = panel.Children();
                    if (children.IndexOf(layer, index)) children.RemoveAt(index);
                }
            } catch (...) {}
        }
        m_parent = {};
        m_root = nullptr;
        m_glass.reset();
        m_frameAt = 0;
        m_fillAt = 0;
        m_fill = nullptr;
        m_fillShape = nullptr;
        m_havePicture = false;
        m_seen = 0;
        m_radius = 0;
    }

    // The drawing lives as the first child of the background grid. It uses
    // only composition pixels, so its size does not influence XAML layout.
    // Returns true once the glass shows the live picture (the original brushes may go).
    bool Draw(controls::Grid const& parent, RECT outer, RECT inner, float scale, HWND frame, float radiusDips = 12.0f, bool instant = false) {
        m_request.Ask(outer, frame);
        if (!m_layer || m_parent.get() != parent || m_scale != scale) {
            Detach();
            Attach(parent, scale, radiusDips);
            m_attachedAt = static_cast<uint32_t>(GetTickCount64());
        }
        if (std::fabs(radiusDips - m_radius) > 0.5f) Remake(scale, radiusDips);

        // The live picture, when a new one is there: the glass refracts it.
        RECT place{};
        uint32_t tick = 0;
        bool newPicture = false;
        if (m_live.Take(m_seen, m_pixels, place, tick)) {
            // (a picture from before this panel appeared is another place and time: wait for one drawn since)
            if (static_cast<int32_t>(static_cast<uint32_t>(GetTickCount64()) - tick) < 1500 || m_havePicture) {
                winrt::com_ptr<ID2D1Bitmap1> bitmap;
                int w = place.right - place.left, h = place.bottom - place.top;
                auto props = D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_NONE, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_IGNORE));
                if (SUCCEEDED(m_gpu->Dc()->CreateBitmap({static_cast<UINT32>(w), static_cast<UINT32>(h)}, m_pixels.data(), static_cast<UINT32>(w) * 4, &props, bitmap.put()))) {
                    m_wallpaper->UseStill(bitmap, POINT{place.left, place.top});
                    m_place = place;
                    m_havePicture = true;
                    newPicture = true;
                }
            }
        }
        // Covered: the picture lies under the whole panel (a margin of a few pixels for the shadow and the bent edge).
        RECT need = outer;
        InflateRect(&need, 4, 4);
        {  // (what lies off the screen needs no picture: a panel at the screen's edge was never "covered")
            MONITORINFO mi{sizeof(mi)};
            if (GetMonitorInfoW(MonitorFromRect(&outer, MONITOR_DEFAULTTONEAREST), &mi)) IntersectRect(&need, &need, &mi.rcMonitor);
        }
        RECT within{};
        bool covered = m_havePicture && IntersectRect(&within, &need, &m_place) && EqualRect(&within, &need);
        if (m_hardware && !covered) {
            m_root.IsVisible(false);
            return false;
        }

        auto now = GetTickCount64();
        bool geometry = !EqualRect(&m_outer, &outer) || !EqualRect(&m_inner, &inner);
        if (geometry || !m_frameAt) {
            float width = static_cast<float>(outer.right - outer.left), height = static_cast<float>(outer.bottom - outer.top);
            m_root.Offset({(outer.left - inner.left) / scale, (outer.top - inner.top) / scale, 0.0f});
            m_root.Size({width, height});
            m_fill.Size({width, height});
            m_fillShape.Size({width, height});
            m_fillShape.CornerRadius({m_radius * scale, m_radius * scale});
            m_glass->Layout(0, 0, width, height, {outer.left, outer.top}, width, 1.0f,
                            static_cast<float>(outer.left), static_cast<float>(outer.top));
            m_outer = outer;
            m_inner = inner;
            newPicture = true;
        }
        {
            static ULONGLONG lastReport = 0;
            if (now - lastReport > 700) {
                lastReport = now;
                Log(L"Input glass: state picture=%d covered=%d seen=%ld place=[%ld,%ld %ldx%ld] outer=[%ld,%ld %ldx%ld] frame=%d", m_havePicture, covered, m_seen, m_place.left, m_place.top,
                    m_place.right - m_place.left, m_place.bottom - m_place.top, outer.left, outer.top, outer.right - outer.left, outer.bottom - outer.top, m_frameAt != 0);
            }
        }
        // Until the live picture has arrived (the first moments of every appearance of the bar) a plain dark rounded panel stands in for the
        // jelly, so the native light bar never shows and the glass comes in over it; it goes once the glass has drawn.
        bool glassReady = false;
        if (m_havePicture && (covered || m_frameAt)) {
            if (newPicture) {
                Look(outer);
                m_glass->Redraw();
            }
            glassReady = m_glass->HasDrawnFrame() && m_glass->Engine() == GlassEngine::Field;
        }
        m_root.IsVisible(true);
        if (m_hardware && !glassReady) {
            m_root.IsVisible(false);
            return false;
        }
        // (the plain panel also stands in under any part of the glass the picture does not reach yet)
        if (glassReady && !covered) { m_fill.IsVisible(true); }
        if (!glassReady) {
            m_fill.IsVisible(true);
            m_glass->Visual().IsVisible(false);
            if (!m_fillAt) m_fillAt = now;
            m_frameAt = 0;
            return instant || now - m_fillAt >= 25;
        }
        m_glass->Visual().IsVisible(true);
        if (covered) m_fill.IsVisible(false);
        if (!m_frameAt) {
            m_frameAt = now;
            Log(L"Input glass: drew the jelly body from the live picture (dimmed %.2f)", m_depth);
        }
        // Leave the original brushes in place through the first presentation.
        return instant || now - m_frameAt >= 25;
    }

    bool Attached() const { return m_layer != nullptr; }
    float Depth() const { return m_depth; }
    // The text on the panel is dark (Windows' light theme): the glass is a light jelly, not the dimmed one that white text needs.
    void SetTextDark(bool dark) {
        if (dark == m_textDark) return;
        m_textDark = dark;
        m_outer = {};  // (drawn again with the new tone)
    }

private:
    // Light or dark, as every YDesk surface: from what is under the panel in the live picture.
    void Look(RECT outer) {
        constexpr int n = 64;
        if (m_pixels.empty() || !m_havePicture) return;
        int pw = m_place.right - m_place.left, ph = m_place.bottom - m_place.top;
        uint32_t grid[n * n];
        for (int j = 0; j < n; ++j)
            for (int i = 0; i < n; ++i) {
                long x = std::clamp<long>(outer.left + (outer.right - outer.left) * (2 * i + 1) / (2 * n), m_place.left, m_place.right - 1) - m_place.left;
                long y = std::clamp<long>(outer.top + (outer.bottom - outer.top) * (2 * j + 1) / (2 * n), m_place.top, m_place.bottom - 1) - m_place.top;
                grid[j * n + i] = *reinterpret_cast<uint32_t const*>(m_pixels.data() + (static_cast<size_t>(y) * pw + x) * 4);
            }
        (void)ph;
        auto look = SolveGlass(Glass::Tinted, AnalyzeBackdrop(grid, n * sizeof(uint32_t), n));
        { static float lastLogged = -1; if (std::fabs(look.depth - lastLogged) > 0.12f) { Log(L"Input glass: dimming %.2f -> %.2f", lastLogged, look.depth); lastLogged = look.depth; } }
        if (m_textDark) {
            // Dark words: whatever is behind comes through light (a dark wallpaper too), the body clear: the light jelly. The backdrop's
            // range is lifted into the bright end so dark text keeps its contrast, and the bent edge still shows what lies behind.
            m_glass->SetAdaptive(0.62f, 0.985f, look.shadow);
            m_glass->SetDepth(0.0f);
            m_depth = 0.0f;
        } else {
            m_glass->SetAdaptive(look.lo, look.hi, look.shadow);
            m_glass->SetDepth(look.depth);
            m_depth = look.depth;
        }
    }

    LiquidStyle Style(float radiusDips) {
        // The panel jelly of the other YDesk surfaces (Quick Settings, Win+N): clear and refracting, the lens bent at the rim, a
        // little colour pulled through; dimmed over a bright backdrop by Look. Not the rim-only "transparent body" of the first
        // version, which showed the page behind it exactly as it was, text on text.
        LiquidStyle style = PanelStyle(radiusDips);
        style.blur = 0.6f;  // (the jelly of Win+N and Win+A: modules/control-center/standalone/materials.inc.cpp)
        style.shadowOpacity = 0.0f;  // (the panel's own window bounds clip a shadow)
        return style;
    }

    void Remake(float scale, float radiusDips) {
        if (!m_gpu || !m_root) return;
        if (m_glass) m_root.Children().Remove(m_glass->Visual());
        m_glass = std::make_unique<LiquidGlass>(*m_gpu, *m_wallpaper, nullptr, Style(radiusDips), scale, GlassEngine::Field);
        m_glass->SetAdaptive(0.02f, 1.0f, 1.0f);
        m_glass->SetDepth(m_depth);
        m_root.Children().InsertAtTop(m_glass->Visual());
        m_radius = radiusDips;
        m_outer = {};
        m_inner = {};
        m_frameAt = 0;
    }

    void Attach(controls::Grid const& parent, float scale, float radiusDips) {
        m_layer = controls::Grid();
        m_layer.IsHitTestVisible(false);
        controls::Canvas::SetZIndex(m_layer, -1);
        auto rows = parent.RowDefinitions().Size();
        auto columns = parent.ColumnDefinitions().Size();
        if (rows > 1) controls::Grid::SetRowSpan(m_layer, static_cast<int>(rows));
        if (columns > 1) controls::Grid::SetColumnSpan(m_layer, static_cast<int>(columns));
        m_parent = winrt::make_weak(parent);
        parent.Children().InsertAt(0, m_layer);

        auto compositor = hosting::ElementCompositionPreview::GetElementVisual(m_layer).Compositor();
        if (m_gpu && m_gpu->Compositor() != compositor) {
            m_wallpaper.reset();
            m_gpu.reset();
        }
        if (!m_gpu) {
            ULONGLONG began = GetTickCount64();
            m_gpu = std::make_unique<Gpu>(compositor);
            m_wallpaper = std::make_unique<WallpaperSource>(*m_gpu);
            Log(L"Input glass: graphics device made in %llu ms", GetTickCount64() - began);
        }
        m_scale = scale;
        m_root = compositor.CreateContainerVisual();
        m_root.Scale({1 / scale, 1 / scale, 1.0f});
        m_root.IsVisible(false);
        hosting::ElementCompositionPreview::SetElementChildVisual(m_layer, m_root);
        m_fill = compositor.CreateSpriteVisual();
        m_fill.Brush(compositor.CreateColorBrush(winrt::Windows::UI::Color{0xC0, 0x70, 0x70, 0x70}));
        m_fillShape = compositor.CreateRoundedRectangleGeometry();
        m_fill.Clip(compositor.CreateGeometricClip(m_fillShape));
        m_root.Children().InsertAtBottom(m_fill);
        m_fillAt = 0;
        m_glass.reset();
        ULONGLONG madeAt = GetTickCount64();
        Remake(scale, radiusDips);
        Log(L"Pinyin host: attached native background layer (glass made in %llu ms)", GetTickCount64() - madeAt);
    }

    controls::Grid m_layer{nullptr};
    winrt::weak_ref<controls::Grid> m_parent;
    wuc::ContainerVisual m_root{nullptr};
    wuc::SpriteVisual m_fill{nullptr};
    wuc::CompositionRoundedRectangleGeometry m_fillShape{nullptr};
    ULONGLONG m_fillAt = 0;
    std::unique_ptr<Gpu> m_gpu;
    std::unique_ptr<WallpaperSource> m_wallpaper;
    std::unique_ptr<LiquidGlass> m_glass;
    LiveBackdrop m_live;
    PictureRequest m_request;
    std::vector<uint8_t> m_pixels;
    LONG m_seen = 0;
    RECT m_outer{}, m_inner{}, m_place{};
    float m_scale = 0, m_radius = 0, m_depth = 0;
    bool m_havePicture = false;
    bool m_hardware = false;
    bool m_textDark = false;  // (the YDesk look: dimmed jelly, white words; set only if the words could not be made white)
    uint32_t m_attachedAt = 0;
    ULONGLONG m_frameAt = 0;
};

}  // namespace ydesk::pinyin
