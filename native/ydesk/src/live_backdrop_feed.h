#pragma once
// The live picture behind Win+N, for the glass inside its panel. Win+N's sandbox may not capture the screen, and a screen copy
// while it is open would have the panel itself in it; so, while Win+N is on screen, YDesk draws what is under the panel the way
// Win+A's glass does in its own host: the live wallpaper, and over it a live capture of each window below the panel (not the
// panel, not Quick Settings). Each new picture goes into the live file the mod has mapped (BackdropSnapshot::LiveHead), at most
// every 33 ms and only when something behind changed. A picture is published only once every window behind has a frame of its
// own (no stand-in panes); until then the mod keeps the still it loaded at the opening.
// Runs on YDesk's UI thread (the shared Gpu's device context and the window captures belong to it).
#include <windows.h>
#include <dwmapi.h>

#include <memory>

#include "backdrop_snapshot.h"
#include "behind_windows.h"
#include "gpu.h"
#include "log.h"
#include "wallpaper_source.h"

namespace ydesk {

class LiveBackdropFeed {
public:
    LiveBackdropFeed(Gpu const& gpu, WallpaperSource& wallpaper, BackdropSnapshot::LiveHead* live) : m_gpu(gpu), m_wallpaper(wallpaper), m_live(live) {
        if (!m_live) return;
        m_behind = std::make_unique<BehindWindows>(gpu, true);
        m_behind->onChange = [this] { m_dirty = true; };
        wallpaper.Listen([this] { m_dirty = true; });
        s_self = this;
        m_timer = SetTimer(nullptr, 0, 33, &LiveBackdropFeed::OnTimer);
    }
    ~LiveBackdropFeed() {
        if (m_timer) KillTimer(nullptr, m_timer);
        if (s_self == this) s_self = nullptr;
    }
    LiveBackdropFeed(LiveBackdropFeed const&) = delete;
    LiveBackdropFeed& operator=(LiveBackdropFeed const&) = delete;

private:
    static bool OnScreen(HWND h) {
        if (!h || !IsWindowVisible(h)) return false;
        DWORD cloaked = 0;
        DwmGetWindowAttribute(h, DWMWA_CLOAKED, &cloaked, sizeof(cloaked));
        return !cloaked;
    }
    // The open panel whose glass the picture is for: Win+N (it refracts the picture), else Quick Settings (Win+A refracts its own live
    // captures, and reads light or dark from this picture, as every YDesk surface reads what is under it).
    static HWND NotificationCenter() {
        HWND h = FindWindowW(L"Windows.UI.Core.CoreWindow", L"Notification Center");
        if (!h) h = FindWindowW(L"Windows.UI.Core.CoreWindow", L"通知中心");
        if (OnScreen(h)) return h;
        h = FindWindowW(L"ControlCenterWindow", nullptr);
        return OnScreen(h) ? h : nullptr;
    }

    static void CALLBACK OnTimer(HWND, UINT, UINT_PTR, DWORD) {
        if (s_self) try { s_self->Tick(); } catch (...) {}
    }

    void Tick() {
        HWND panel = NotificationCenter();
        ULONGLONG now = GetTickCount64();
        if (!panel) {
            if (m_open) {
                Log(L"live backdrop: panel closed, %u picture(s) in %llu ms (first after %lld ms)", m_published, now - m_openedAt,
                    m_firstAt ? static_cast<long long>(m_firstAt - m_openedAt) : -1LL);
                m_open = false;
            }
            return;
        }
        if (!m_open) {
            m_open = true;
            m_openedAt = now;
            m_firstAt = 0;
            m_published = 0;
            m_lastFind = 0;
            m_dirty = true;
        }
        // The strip the still covers (the right 880 px of the panel's screen), so the mod's picture keeps its place and size.
        MONITORINFO mi{sizeof(mi)};
        if (!GetMonitorInfoW(MonitorFromWindow(panel, MONITOR_DEFAULTTOPRIMARY), &mi)) return;
        RECT strip{std::max(mi.rcMonitor.left, mi.rcMonitor.right - 880), mi.rcMonitor.top, mi.rcMonitor.right, mi.rcMonitor.bottom};
        int w = strip.right - strip.left, h = strip.bottom - strip.top;
        if (w <= 0 || h <= 0 || w > BackdropSnapshot::kLiveMaxW || h > BackdropSnapshot::kLiveMaxH) return;
        if (now - m_lastFind >= 150) {  // (the windows below: found again now and then, captured live in between)
            m_lastFind = now;
            m_behind->Update(panel, strip, 6, true);
        }
        if (!m_dirty || m_behind->Ready() < m_behind->Count()) return;
        if (!Target(w, h)) return;
        auto* dc = m_gpu.Dc();
        // (the shared context keeps whatever scale and offset its last user set: plain screen pixels here, put back after)
        D2D1_MATRIX_3X2_F transform{};
        dc->GetTransform(&transform);
        float dpiX = 96, dpiY = 96;
        dc->GetDpi(&dpiX, &dpiY);
        D2D1_UNIT_MODE unit = dc->GetUnitMode();
        dc->SetTarget(m_target.get());
        dc->SetDpi(96, 96);
        dc->SetUnitMode(D2D1_UNIT_MODE_PIXELS);
        dc->SetTransform(D2D1::Matrix3x2F::Identity());
        dc->BeginDraw();
        dc->Clear(D2D1::ColorF(0, 0, 0, 1));
        if (auto* paper = m_wallpaper.Bitmap()) {
            POINT o = m_wallpaper.Origin();
            auto size = paper->GetPixelSize();
            dc->DrawBitmap(paper, D2D1::RectF(static_cast<float>(o.x - strip.left), static_cast<float>(o.y - strip.top),
                                              static_cast<float>(o.x - strip.left + static_cast<LONG>(size.width)),
                                              static_cast<float>(o.y - strip.top + static_cast<LONG>(size.height))));
        }
        m_behind->Draw(dc, static_cast<float>(strip.left), static_cast<float>(strip.top));
        HRESULT drawn = dc->EndDraw();
        dc->SetTarget(nullptr);
        dc->SetTransform(transform);
        dc->SetDpi(dpiX, dpiY);
        dc->SetUnitMode(unit);
        if (FAILED(drawn)) return;
        m_gpu.Context()->CopyResource(m_staging.get(), m_texture.get());
        D3D11_MAPPED_SUBRESOURCE mapped{};
        if (FAILED(m_gpu.Context()->Map(m_staging.get(), 0, D3D11_MAP_READ, 0, &mapped))) return;
        InterlockedIncrement(&m_live->seq);  // (odd: being written)
        m_live->x = strip.left;
        m_live->y = strip.top;
        m_live->w = w;
        m_live->h = h;
        auto* to = reinterpret_cast<uint8_t*>(m_live + 1);
        for (int y = 0; y < h; ++y)
            memcpy(to + static_cast<size_t>(y) * m_live->stride, static_cast<uint8_t const*>(mapped.pData) + static_cast<size_t>(y) * mapped.RowPitch, static_cast<size_t>(w) * 4);
        m_live->tick = static_cast<uint32_t>(now);
        InterlockedIncrement(&m_live->seq);  // (even: whole)
        if (m_published == 0) {
            auto const* px = to + static_cast<size_t>(h / 2) * m_live->stride + static_cast<size_t>(w - 30) * 4;
            Log(L"live backdrop: picture %u seq %ld, %zu/%zu windows, wallpaper %ls, pixel BGR %u,%u,%u", m_published, m_live->seq, m_behind->Ready(), m_behind->Count(),
                m_wallpaper.Bitmap() ? L"yes" : L"no", px[0], px[1], px[2]);
        }
        m_gpu.Context()->Unmap(m_staging.get(), 0);
        m_dirty = false;
        if (!m_published++) m_firstAt = now;
    }

    bool Target(int w, int h) {
        if (m_target && m_w == w && m_h == h) return true;
        m_target = nullptr;
        m_texture = nullptr;
        m_staging = nullptr;
        D3D11_TEXTURE2D_DESC desc{};
        desc.Width = static_cast<UINT>(w);
        desc.Height = static_cast<UINT>(h);
        desc.MipLevels = desc.ArraySize = 1;
        desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        desc.SampleDesc.Count = 1;
        desc.Usage = D3D11_USAGE_DEFAULT;
        desc.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
        if (FAILED(m_gpu.D3D()->CreateTexture2D(&desc, nullptr, m_texture.put()))) return false;
        desc.Usage = D3D11_USAGE_STAGING;
        desc.BindFlags = 0;
        desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        if (FAILED(m_gpu.D3D()->CreateTexture2D(&desc, nullptr, m_staging.put()))) return false;
        auto props = D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_TARGET | D2D1_BITMAP_OPTIONS_CANNOT_DRAW,
                                             D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_IGNORE));
        if (FAILED(m_gpu.Dc()->CreateBitmapFromDxgiSurface(m_texture.as<IDXGISurface>().get(), &props, m_target.put()))) return false;
        m_w = w;
        m_h = h;
        return true;
    }

    Gpu const& m_gpu;
    WallpaperSource& m_wallpaper;
    BackdropSnapshot::LiveHead* m_live;
    std::unique_ptr<BehindWindows> m_behind;
    UINT_PTR m_timer = 0;
    winrt::com_ptr<ID3D11Texture2D> m_texture, m_staging;
    winrt::com_ptr<ID2D1Bitmap1> m_target;
    int m_w = 0, m_h = 0;
    bool m_open = false, m_dirty = false;
    ULONGLONG m_openedAt = 0, m_firstAt = 0, m_lastFind = 0;
    unsigned m_published = 0;
    static inline LiveBackdropFeed* s_self = nullptr;
};

}  // namespace ydesk
