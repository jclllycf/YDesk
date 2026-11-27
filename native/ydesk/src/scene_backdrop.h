#pragma once

#include "adaptive_material.h"
#include "behind_windows.h"

namespace ydesk {

// A small luminance sample of the same wallpaper and captured windows the lens
// draws. The surface itself never enters the sample.
class SceneBackdrop {
public:
    Backdrop Read(Gpu const& gpu, WallpaperSource const& wallpaper, BehindWindows const* behind, RECT band) {
        constexpr int edge = 32;
        auto wall = wallpaper.Bitmap();
        if (!wall || IsRectEmpty(&band)) return {};
        if (!m_dc && FAILED(gpu.D2DDevice()->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE, m_dc.put()))) return {};
        auto format = D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED);
        if (!m_target) {
            auto props = D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_TARGET, format, 96, 96);
            if (FAILED(m_dc->CreateBitmap({edge, edge}, nullptr, 0, &props, m_target.put()))) return {};
        }
        if (!m_cpu) {
            auto props = D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_CPU_READ | D2D1_BITMAP_OPTIONS_CANNOT_DRAW, format, 96, 96);
            if (FAILED(m_dc->CreateBitmap({edge, edge}, nullptr, 0, &props, m_cpu.put()))) return {};
        }
        m_dc->SetTarget(m_target.get());
        m_dc->SetDpi(96, 96);
        m_dc->BeginDraw();
        m_dc->Clear(D2D1::ColorF(0.10f, 0.10f, 0.11f));
        m_dc->SetTransform(D2D1::Matrix3x2F::Translation(-static_cast<float>(band.left), -static_cast<float>(band.top)) *
            D2D1::Matrix3x2F::Scale(static_cast<float>(edge) / (band.right - band.left), static_cast<float>(edge) / (band.bottom - band.top)));
        auto origin = wallpaper.Origin();
        auto size = wall->GetPixelSize();
        m_dc->DrawBitmap(wall, D2D1::RectF(static_cast<float>(origin.x), static_cast<float>(origin.y),
            static_cast<float>(origin.x) + size.width, static_cast<float>(origin.y) + size.height), 1, D2D1_INTERPOLATION_MODE_LINEAR, nullptr);
        if (behind) behind->Draw(m_dc.get(), 0, 0);
        auto end = m_dc->EndDraw();
        m_dc->SetTarget(nullptr);
        if (FAILED(end) || FAILED(m_cpu->CopyFromBitmap(nullptr, m_target.get(), nullptr))) return {};
        D2D1_MAPPED_RECT mapped{};
        if (FAILED(m_cpu->Map(D2D1_MAP_OPTIONS_READ, &mapped))) return {};
        struct Unmap { ID2D1Bitmap1* bitmap; ~Unmap() { bitmap->Unmap(); } } unmap{m_cpu.get()};
        return AnalyzeBackdrop(mapped.bits, mapped.pitch, edge);
    }

private:
    winrt::com_ptr<ID2D1DeviceContext> m_dc;
    winrt::com_ptr<ID2D1Bitmap1> m_target, m_cpu;
};

}  // namespace ydesk
