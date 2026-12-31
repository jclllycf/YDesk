// Live wallpaper source for the glass: Windows Graphics Capture of the
// desktop's Progman window (which hosts Wallpaper Engine's surface on
// Windows 11 24H2+), copied on the GPU into one composition surface that
// every glass panel samples. Our own windows are never in it, so the glass
// cannot blur itself, and nothing is read back to the CPU or stored.
#pragma once

#include "gpu.h"
#include "log.h"
#include "capture_retirement.h"

#include <dwmapi.h>
#include <dxgi1_3.h>
#include <winrt/Windows.Graphics.Capture.h>

#include <functional>
#include <vector>

namespace ydesk {

class WallpaperSource {
public:
    explicit WallpaperSource(Gpu const& gpu, bool useCompositionSurface = true)
        : m_gpu(gpu), m_useCompositionSurface(useCompositionSurface) {}
    ~WallpaperSource() { Stop(); }

    // The surface all glass brushes sample; covers the captured window 1:1.
    wuc::CompositionDrawingSurface Surface() const { return m_surface; }
    // The same picture as a Direct2D bitmap (null until capture starts).
    ID2D1Bitmap1* Bitmap() const { return m_bitmap.get(); }
    winrt::com_ptr<ID2D1Bitmap1> const& BitmapPtr() const { return m_bitmap; }
    // Screen position of the surface's top-left pixel.
    POINT Origin() const { return m_origin; }
    UINT64 Frames() const { return m_frames; }
    // Called on the UI thread after each new frame.
    void Listen(std::function<void()> listener) { m_listeners.push_back(std::move(listener)); }
    // The composition surface is kept up to date only while something shows
    // it (the Apps backdrop, the rounded corners); the dock reads the bitmap.
    void NeedSurface(void const* who, bool need) const {
        auto it = std::find(m_surfaceUsers.begin(), m_surfaceUsers.end(), who);
        if (need && it == m_surfaceUsers.end()) m_surfaceUsers.push_back(who);
        if (!need && it != m_surfaceUsers.end()) m_surfaceUsers.erase(it);
    }

    // Only the main desktop source is tied to Dock visibility. Settings,
    // previews and fixed pictures have their own lifetime.
    void SetCovered(bool covered) {
        if (m_covered == covered) return;
        m_covered = covered;
        m_lastUse = GetTickCount64();
        if (!covered) m_nextCaptureCheck = 0;
    }

    // External panel hosts have no window on this UI thread. Only a valid
    // live feed request counts as demand. Reading cached pixels in a hidden
    // Dock layout must never restart desktop capture.
    void RequestLive() {
        if (m_covered) m_lastUse = GetTickCount64();
    }

    // Called by the existing Dock timer and on the first refresh after a
    // switch. A panel drawing over a game can still request the live picture.
    void MaintainCapture() {
        if (m_captureSuspended || m_maintaining || (!m_covered && !m_parked)) return;
        m_maintaining = true;
        struct Guard { bool& flag; ~Guard() { flag = false; } } guard{m_maintaining};
        if (Idle(GetTickCount64()) && !HasVisiblePopup()) {
            if (!m_session) return;
            m_parked = true;
            RetireCapture(m_session, m_pool, m_frameToken, false);
            ResetCapture();
            // Drop unused driver and drawing caches once per transition.
            // All brushes and the last complete image remain valid.
            m_gpu.D2DDevice()->ClearResources(0);
            winrt::com_ptr<IDXGIDevice3> device;
            if (SUCCEEDED(m_gpu.D3D()->QueryInterface(IID_PPV_ARGS(device.put())))) device->Trim();
            Log(L"Wallpaper: parked hidden desktop capture after %llu frames", m_frames);
        } else if (m_parked) {
            RefreshCapture();
            if (m_session) {
                m_parked = false;
                Log(L"Wallpaper: resumed desktop capture");
            }
        }
    }

    // Starts capturing the desktop wallpaper window. Returns false if Windows
    // refuses (no capture support), leaving the glass on its tint alone.
    bool Start() {
        HWND desktop = FindWindowW(L"Progman", nullptr);
        DWORD pid = 0;
        if (!desktop || !GetWindowThreadProcessId(desktop, &pid)) return false;
        if (m_session && desktop == m_captureWindow && pid == m_capturePid) return true;
        return StartCapture(desktop, pid, false);
    }

    // Settings survives an Explorer restart. Keep the current picture while
    // the shell is down and bind to its replacement once it is available.
    void SetCaptureSuspended(bool suspended) {
        m_captureSuspended = suspended;
        if (!suspended) m_nextCaptureCheck = 0;
    }

    void RefreshCapture() {
        ULONGLONG now = GetTickCount64();
        if (m_captureSuspended || now < m_nextCaptureCheck) return;
        m_nextCaptureCheck = now + 500;
        HWND desktop = FindWindowW(L"Progman", nullptr);
        DWORD pid = 0;
        if (!desktop || !GetWindowThreadProcessId(desktop, &pid)) return;
        if (m_session && desktop == m_captureWindow && pid == m_capturePid) return;
        StartCapture(desktop, pid, true);
    }

    // The material lab: a fixed picture instead of the captured desktop
    // (nothing is captured), its top-left at `origin` in "screen" pixels.
    void UseStill(winrt::com_ptr<ID2D1Bitmap1> const& bitmap, POINT origin) {
        Stop();
        m_bitmap = bitmap;
        m_origin = origin;
        m_frames++;
        for (auto const& listener : m_listeners) listener();
    }

    void Stop() {
        m_parked = false;
        CloseCapture();
    }

private:
    friend struct WallpaperLifetimeTest;

    static bool HasVisiblePopup() {
        // Only check windows on our own UI thread during sustained fullscreen.
        bool visible = false;
        EnumThreadWindows(GetCurrentThreadId(), [](HWND h, LPARAM data) -> BOOL {
            if (!IsWindowVisible(h) || IsIconic(h)) return TRUE;
            RECT r{};
            if (!GetWindowRect(h, &r) || r.right - r.left < 2 || r.bottom - r.top < 2) return TRUE;
            DWORD cloak = 0;
            if (SUCCEEDED(DwmGetWindowAttribute(h, DWMWA_CLOAKED, &cloak, sizeof(cloak))) && cloak) return TRUE;
            *reinterpret_cast<bool*>(data) = true;
            return FALSE;
        }, reinterpret_cast<LPARAM>(&visible));
        return visible;
    }
    bool Idle(ULONGLONG now) const {
        return m_covered && m_surfaceUsers.empty() && now >= m_lastUse && now - m_lastUse >= 3000;
    }

    void CloseCapture() {
        try { if (m_pool) m_pool.FrameArrived(m_frameToken); } catch (...) {}
        try { if (m_session) m_session.Close(); } catch (...) {}
        try { if (m_pool) m_pool.Close(); } catch (...) {}
        m_session = nullptr;
        m_pool = nullptr;
        ResetCapture();
    }

    void ResetCapture() {
        m_item = nullptr;
        m_texture = nullptr;
        m_pendingBitmap = nullptr;
        m_frameToken = {};
        m_captureWindow = nullptr;
        m_capturePid = 0;
    }

    bool StartCapture(HWND desktop, DWORD pid, bool keepFrame) {
        CloseCapture();
        RECT rect{};
        if (!GetWindowRect(desktop, &rect)) return false;
        m_captureOrigin = {rect.left, rect.top};
        try {
            auto factory = winrt::get_activation_factory<winrt::Windows::Graphics::Capture::GraphicsCaptureItem>();
            winrt::com_ptr<interop::IGraphicsCaptureItemInterop> itemInterop;
            winrt::check_hresult(winrt::get_unknown(factory)->QueryInterface(interop::IID_IGraphicsCaptureItemInterop, itemInterop.put_void()));
            winrt::check_hresult(itemInterop->CreateForWindow(
                desktop, winrt::guid_of<winrt::Windows::Graphics::Capture::GraphicsCaptureItem>(), winrt::put_abi(m_item)));
            auto size = m_item.Size();
            if (m_useCompositionSurface && !m_surface) {
                m_surface = m_gpu.NewSurface(size.Width, size.Height);
                m_surfaceSize = size;
            }
            D3D11_TEXTURE2D_DESC desc{};
            desc.Width = static_cast<UINT>(size.Width);
            desc.Height = static_cast<UINT>(size.Height);
            desc.MipLevels = desc.ArraySize = 1;
            desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
            desc.SampleDesc.Count = 1;
            desc.Usage = D3D11_USAGE_DEFAULT;
            desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
            winrt::com_ptr<ID2D1Bitmap1> bitmap;
            if (SUCCEEDED(m_gpu.D3D()->CreateTexture2D(&desc, nullptr, m_texture.put()))) {
                auto props = D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_NONE,
                                                     D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_IGNORE));
                if (FAILED(m_gpu.Dc()->CreateBitmapFromDxgiSurface(m_texture.as<IDXGISurface>().get(), &props, bitmap.put()))) bitmap = nullptr;
            }
            if (keepFrame) {
                if (!bitmap) { CloseCapture(); return false; }
                m_pendingBitmap = std::move(bitmap);
            } else {
                m_bitmap = std::move(bitmap);
                m_origin = m_captureOrigin;
            }
            m_pool = winrt::Windows::Graphics::Capture::Direct3D11CaptureFramePool::Create(
                m_gpu.Device(), winrt::Windows::Graphics::DirectX::DirectXPixelFormat::B8G8R8A8UIntNormalized, 2, size);
            m_session = m_pool.CreateCaptureSession(m_item);
            try { m_session.IsBorderRequired(false); } catch (...) {}
            try { m_session.IsCursorCaptureEnabled(false); } catch (...) {}
            // Clear glass shows the wallpaper as it is, so it follows an animated
            // (Wallpaper Engine) scene smoothly; a still wallpaper sends no frames.
            // (Windows moving behind the dock are followed at display rate.)
            try { m_session.MinUpdateInterval(std::chrono::milliseconds(33)); } catch (...) {}
            m_captureWindow = desktop;
            m_capturePid = pid;
            m_captureSize = size;
            m_frameToken = m_pool.FrameArrived({this, &WallpaperSource::OnFrame});
            m_session.StartCapture();
            return true;
        } catch (winrt::hresult_error const&) {
            CloseCapture();
            if (m_useCompositionSurface && !m_surface) m_surface = m_gpu.NewSurface(1, 1);
            return false;
        }
    }

    void OnFrame(winrt::Windows::Graphics::Capture::Direct3D11CaptureFramePool const& pool,
                 winrt::Windows::Foundation::IInspectable const&) {
        if (pool != m_pool) return;
        Busy busy(L"wallpaper: copying a frame");
        PerfScope perf(L"wallpaper frame (+listeners)");
        auto frame = pool.TryGetNextFrame();
        if (!frame || m_captureSuspended) return;
        winrt::com_ptr<interop::IDirect3DDxgiInterfaceAccess> access;
        if (FAILED(winrt::get_unknown(frame.Surface())->QueryInterface(interop::IID_IDirect3DDxgiInterfaceAccess, access.put_void()))) return;
        winrt::com_ptr<ID3D11Texture2D> source;
        if (FAILED(access->GetInterface(__uuidof(ID3D11Texture2D), source.put_void()))) return;

        auto size = frame.ContentSize();
        if (size.Width <= 0 || size.Height <= 0 || size.Width > m_captureSize.Width || size.Height > m_captureSize.Height) return;
        D3D11_BOX box{0, 0, 0, static_cast<UINT>(size.Width), static_cast<UINT>(size.Height), 1};
        if (m_surface && (!m_surfaceUsers.empty() || m_frames == 0 || m_pendingBitmap)) {
            winrt::com_ptr<interop::ICompositionDrawingSurfaceInterop> surface;
            winrt::check_hresult(winrt::get_unknown(m_surface)->QueryInterface(interop::IID_ICompositionDrawingSurfaceInterop, surface.put_void()));
            // Existing corner brushes point at this exact surface. Resize it
            // in place if the monitor changed while the game was in front.
            if (m_surfaceSize.Width != m_captureSize.Width || m_surfaceSize.Height != m_captureSize.Height) {
                if (FAILED(surface->Resize({m_captureSize.Width, m_captureSize.Height}))) return;
                m_surfaceSize = m_captureSize;
            }
            winrt::com_ptr<IDXGISurface> target;
            POINT offset{};
            if (FAILED(surface->BeginDraw(nullptr, __uuidof(IDXGISurface), target.put_void(), &offset))) return;
            auto texture = target.as<ID3D11Texture2D>();
            m_gpu.Context()->CopySubresourceRegion(texture.get(), 0, offset.x, offset.y, 0, source.get(), 0, &box);
            surface->EndDraw();
        }
        if (m_texture) m_gpu.Context()->CopySubresourceRegion(m_texture.get(), 0, 0, 0, 0, source.get(), 0, &box);
        // Listeners only use our own copy. Do not hold a pool buffer through
        // their drawing work or through a reentrant stop of this session.
        source = nullptr;
        access = nullptr;
        frame.Close();
        if (m_pendingBitmap) {
            m_bitmap = std::move(m_pendingBitmap);
            m_origin = m_captureOrigin;
        }
        m_frames++;
        for (auto const& listener : m_listeners) listener();
    }

    Gpu const& m_gpu;
    bool const m_useCompositionSurface;
    winrt::Windows::Graphics::Capture::GraphicsCaptureItem m_item{nullptr};
    winrt::Windows::Graphics::Capture::Direct3D11CaptureFramePool m_pool{nullptr};
    winrt::Windows::Graphics::Capture::GraphicsCaptureSession m_session{nullptr};
    wuc::CompositionDrawingSurface m_surface{nullptr};
    winrt::com_ptr<ID3D11Texture2D> m_texture;
    winrt::com_ptr<ID2D1Bitmap1> m_bitmap;
    winrt::com_ptr<ID2D1Bitmap1> m_pendingBitmap;
    std::vector<std::function<void()>> m_listeners;
    mutable std::vector<void const*> m_surfaceUsers;  // a usage hint, so const callers may set it
    winrt::event_token m_frameToken{};
    HWND m_captureWindow = nullptr;
    DWORD m_capturePid = 0;
    POINT m_origin{}, m_captureOrigin{};
    winrt::Windows::Graphics::SizeInt32 m_captureSize{};
    winrt::Windows::Graphics::SizeInt32 m_surfaceSize{};
    ULONGLONG m_nextCaptureCheck = 0;
    ULONGLONG m_lastUse = 0;
    bool m_covered = false, m_parked = false, m_maintaining = false;
    bool m_captureSuspended = false;
    UINT64 m_frames = 0;
};

}  // namespace ydesk
