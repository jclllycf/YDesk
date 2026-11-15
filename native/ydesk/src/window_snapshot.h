// A picture of a window as it is minimized, for the dock's right end (macOS shows minimized windows
// there as themselves; user, 2026-11-06: "dock栏最右侧一栏做成…最小化的位置，就和mac一样"). One Windows
// Graphics Capture frame, taken when Windows starts minimizing it (its content is still on screen
// then), fitted into a square surface. Nothing is stored on disk.
#pragma once

#include "gpu.h"
#include "log.h"

#include <winrt/Windows.Graphics.Capture.h>

#include <algorithm>
#include <functional>
#include <map>
#include <memory>
#include <vector>

namespace ydesk {

class WindowSnapshots {
public:
    explicit WindowSnapshots(Gpu const& gpu) : m_gpu(gpu) {}
    ~WindowSnapshots() {
        for (auto& j : m_jobs) Close(*j);
    }

    // A picture of `hwnd` is ready (on the UI thread).
    std::function<void(HWND)> onPicture;

    // Takes one picture of `hwnd`, `size` px square.
    void Take(HWND hwnd, int size) {
        if (!hwnd || size < 8) return;
        for (auto const& j : m_jobs)
            if (j->hwnd == hwnd) return;
        auto job = std::make_unique<Job>();
        job->hwnd = hwnd;
        job->size = size;
        job->id = ++m_nextId;
        try {
            auto factory = winrt::get_activation_factory<winrt::Windows::Graphics::Capture::GraphicsCaptureItem>();
            winrt::com_ptr<interop::IGraphicsCaptureItemInterop> itemInterop;
            winrt::check_hresult(winrt::get_unknown(factory)->QueryInterface(interop::IID_IGraphicsCaptureItemInterop, itemInterop.put_void()));
            winrt::check_hresult(itemInterop->CreateForWindow(hwnd, winrt::guid_of<winrt::Windows::Graphics::Capture::GraphicsCaptureItem>(),
                                                              winrt::put_abi(job->item)));
            job->pool = winrt::Windows::Graphics::Capture::Direct3D11CaptureFramePool::Create(
                m_gpu.Device(), winrt::Windows::Graphics::DirectX::DirectXPixelFormat::B8G8R8A8UIntNormalized, 1, job->item.Size());
            job->session = job->pool.CreateCaptureSession(job->item);
            try { job->session.IsBorderRequired(false); } catch (...) {}
            try { job->session.IsCursorCaptureEnabled(false); } catch (...) {}
            job->token = job->pool.FrameArrived([this, id = job->id](auto const& pool, auto const&) { OnFrame(id, pool); });
            job->session.StartCapture();
        } catch (winrt::hresult_error const& e) {
            Log(L"dock: no picture of a minimized window (0x%08X); its app's icon instead", static_cast<unsigned>(e.code()));
            Close(*job);
            return;
        }
        m_jobs.push_back(std::move(job));
    }

    wuc::CompositionDrawingSurface Picture(HWND hwnd) const {
        auto it = m_pictures.find(hwnd);
        return it == m_pictures.end() ? nullptr : it->second;
    }
    // Back on screen, or gone: its picture is no longer what it looks like.
    void Forget(HWND hwnd) { m_pictures.erase(hwnd); }
    void Prune() { std::erase_if(m_pictures, [](auto const& p) { return !IsWindow(p.first); }); }

private:
    struct Job {
        HWND hwnd = nullptr;
        uint64_t id = 0;
        int size = 0;
        winrt::Windows::Graphics::Capture::GraphicsCaptureItem item{nullptr};
        winrt::Windows::Graphics::Capture::Direct3D11CaptureFramePool pool{nullptr};
        winrt::Windows::Graphics::Capture::GraphicsCaptureSession session{nullptr};
        winrt::event_token token{};
    };

    static void Close(Job& j) {
        try {
            if (j.pool) {
                j.pool.FrameArrived(j.token);
                if (j.session) j.session.Close();
                j.pool.Close();
            }
        } catch (winrt::hresult_error const&) {
        }
        j.session = nullptr;
        j.pool = nullptr;
        j.item = nullptr;
    }

    void OnFrame(uint64_t id, winrt::Windows::Graphics::Capture::Direct3D11CaptureFramePool const& pool) {
        Busy busy(L"dock: picture of a minimized window");
        auto it = std::find_if(m_jobs.begin(), m_jobs.end(), [&](auto const& j) { return j->id == id; });
        auto frame = pool.TryGetNextFrame();
        if (it == m_jobs.end() || !frame) return;
        Job& job = **it;
        HWND hwnd = job.hwnd;
        try {
            winrt::com_ptr<interop::IDirect3DDxgiInterfaceAccess> access;
            winrt::check_hresult(winrt::get_unknown(frame.Surface())->QueryInterface(interop::IID_IDirect3DDxgiInterfaceAccess, access.put_void()));
            winrt::com_ptr<ID3D11Texture2D> source;
            winrt::check_hresult(access->GetInterface(__uuidof(ID3D11Texture2D), source.put_void()));
            auto content = frame.ContentSize();
            D3D11_TEXTURE2D_DESC sd{};
            source->GetDesc(&sd);
            UINT w = std::min<UINT>(static_cast<UINT>(content.Width), sd.Width), h = std::min<UINT>(static_cast<UINT>(content.Height), sd.Height);
            if (w >= 8 && h >= 8) {
                D3D11_TEXTURE2D_DESC desc{};
                desc.Width = w;
                desc.Height = h;
                desc.MipLevels = desc.ArraySize = 1;
                desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
                desc.SampleDesc.Count = 1;
                desc.Usage = D3D11_USAGE_DEFAULT;
                desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
                winrt::com_ptr<ID3D11Texture2D> copy;
                winrt::check_hresult(m_gpu.D3D()->CreateTexture2D(&desc, nullptr, copy.put()));
                D3D11_BOX box{0, 0, 0, w, h, 1};
                m_gpu.Context()->CopySubresourceRegion(copy.get(), 0, 0, 0, 0, source.get(), 0, &box);
                auto props = D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_NONE, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
                winrt::com_ptr<ID2D1Bitmap1> bitmap;
                winrt::check_hresult(m_gpu.Dc()->CreateBitmapFromDxgiSurface(copy.as<IDXGISurface>().get(), &props, bitmap.put()));
                int size = job.size;
                auto surface = m_gpu.NewSurface(size, size);
                // Fitted into the square, centred, a little inset (as macOS shows them).
                float inset = size * 0.06f, box2 = size - 2 * inset, k = std::min(box2 / w, box2 / h);
                float dw = w * k, dh = h * k, x = (size - dw) / 2, y = (size - dh) / 2;
                m_gpu.Paint(surface, [&](ID2D1DeviceContext* dc) {
                    dc->Clear(D2D1::ColorF(0, 0, 0, 0));
                    dc->DrawBitmap(bitmap.get(), D2D1::RectF(x, y, x + dw, y + dh), 1.0f, D2D1_INTERPOLATION_MODE_HIGH_QUALITY_CUBIC, nullptr);
                });
                m_pictures.insert_or_assign(hwnd, surface);
            }
        } catch (winrt::hresult_error const& e) {
            Log(L"dock: picture of a minimized window failed (0x%08X)", static_cast<unsigned>(e.code()));
        }
        Close(job);
        m_jobs.erase(it);
        if (onPicture) onPicture(hwnd);
    }

    Gpu const& m_gpu;
    std::vector<std::unique_ptr<Job>> m_jobs;
    std::map<HWND, wuc::CompositionDrawingSurface> m_pictures;
    uint64_t m_nextId = 0;
};

}  // namespace ydesk
