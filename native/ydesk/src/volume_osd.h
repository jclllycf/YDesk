// A small on-screen volume indicator (speaker glyph, bar, percentage) near the bottom centre of the screen the
// pointer is on. Shown for a moment when the wheel over the Dock changes the volume. It never takes focus or mouse.
#pragma once
#include <windows.h>
#include <d2d1.h>
#include <dwrite.h>
#include <dwmapi.h>
#include <algorithm>
#include <string>

namespace ydesk {
class VolumeOsd {
public:
    explicit VolumeOsd(HINSTANCE instance) : m_instance(instance) {}
    ~VolumeOsd() {
        if (m_hwnd) DestroyWindow(m_hwnd);
        for (IUnknown* r : {static_cast<IUnknown*>(m_icon), static_cast<IUnknown*>(m_text), static_cast<IUnknown*>(m_rt), static_cast<IUnknown*>(m_dw), static_cast<IUnknown*>(m_d2d)}) if (r) r->Release();
    }

    // percent: 0..100, or -1 when unknown.
    void Show(int percent, bool muted) {
        if (percent < 0) return;
        m_percent = std::clamp(percent, 0, 100); m_muted = muted;
        if (!Ensure()) return;
        POINT cursor{}; GetCursorPos(&cursor);
        MONITORINFO mi{sizeof(mi)}; GetMonitorInfoW(MonitorFromPoint(cursor, MONITOR_DEFAULTTOPRIMARY), &mi);
        UINT dpi = GetDpiForSystem(); float k = dpi / 96.0f;
        int w = static_cast<int>(240 * k), h = static_cast<int>(56 * k);
        int x = (mi.rcWork.left + mi.rcWork.right - w) / 2, y = mi.rcWork.bottom - h - static_cast<int>(120 * k);
        SetWindowPos(m_hwnd, HWND_TOPMOST, x, y, w, h, SWP_NOACTIVATE | SWP_SHOWWINDOW);
        if (m_rt) m_rt->Resize(D2D1::SizeU(w, h));
        Draw();
        SetTimer(m_hwnd, 1, 1300, nullptr);
    }

private:
    bool Ensure() {
        if (m_hwnd) return true;
        WNDCLASSW wc{}; wc.lpfnWndProc = &VolumeOsd::Proc; wc.hInstance = m_instance; wc.lpszClassName = L"YDeskVolumeOsd";
        RegisterClassW(&wc);
        m_hwnd = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_TRANSPARENT, L"YDeskVolumeOsd", L"", WS_POPUP, 0, 0, 10, 10, nullptr, nullptr, m_instance, nullptr);
        if (!m_hwnd) return false;
        SetWindowLongPtrW(m_hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));
        int corner = 2; DwmSetWindowAttribute(m_hwnd, 33, &corner, sizeof(corner));
        COLORREF border = RGB(70, 74, 84); DwmSetWindowAttribute(m_hwnd, 34, &border, sizeof(border));
        D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, &m_d2d);
        DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory), reinterpret_cast<IUnknown**>(&m_dw));
        if (!m_d2d || !m_dw) return false;
        auto format = [&](wchar_t const* family, float size, DWRITE_TEXT_ALIGNMENT align) {
            IDWriteTextFormat* f = nullptr; m_dw->CreateTextFormat(family, nullptr, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, size, L"en-us", &f);
            if (f) { f->SetTextAlignment(align); f->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER); f->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP); }
            return f; };
        m_icon = format(L"Segoe Fluent Icons", 20, DWRITE_TEXT_ALIGNMENT_CENTER);
        m_text = format(L"Segoe UI Variable Text", 14, DWRITE_TEXT_ALIGNMENT_TRAILING);
        return true;
    }
    void Draw() {
        RECT rc{}; GetClientRect(m_hwnd, &rc);
        if (!m_rt) {
            D2D1_RENDER_TARGET_PROPERTIES props = D2D1::RenderTargetProperties();
            props.dpiX = props.dpiY = 96;  // work in pixels
            m_d2d->CreateHwndRenderTarget(props, D2D1::HwndRenderTargetProperties(m_hwnd, D2D1::SizeU(rc.right, rc.bottom)), &m_rt);
        }
        if (!m_rt) return;
        float k = GetDpiForSystem() / 96.0f, w = static_cast<float>(rc.right), h = static_cast<float>(rc.bottom);
        ID2D1SolidColorBrush* brush = nullptr; m_rt->CreateSolidColorBrush(D2D1::ColorF(1, 1, 1), &brush); if (!brush) return;
        m_rt->BeginDraw();
        m_rt->Clear(D2D1::ColorF(0x1E2024));
        // glyph
        brush->SetColor(D2D1::ColorF(0xFFFFFF));
        wchar_t const* glyph = m_muted || m_percent == 0 ? L"\xE74F" : (m_percent < 34 ? L"\xE993" : (m_percent < 67 ? L"\xE994" : L"\xE995"));
        m_rt->DrawText(glyph, 1, m_icon, D2D1::RectF(10 * k, 0, 46 * k, h), brush);
        // bar
        float left = 54 * k, right = w - 62 * k, mid = h / 2, thick = 5 * k;
        brush->SetColor(D2D1::ColorF(0xFFFFFF, 0.22f));
        m_rt->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(left, mid - thick / 2, right, mid + thick / 2), thick / 2, thick / 2), brush);
        float fill = (right - left) * (m_muted ? 0 : m_percent / 100.0f);
        if (fill > 0) { brush->SetColor(D2D1::ColorF(0x60CDFF)); m_rt->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(left, mid - thick / 2, left + std::max(fill, thick), mid + thick / 2), thick / 2, thick / 2), brush); }
        // number
        brush->SetColor(D2D1::ColorF(0xFFFFFF));
        std::wstring pct = std::to_wstring(m_percent);
        m_rt->DrawText(pct.c_str(), static_cast<UINT32>(pct.size()), m_text, D2D1::RectF(w - 58 * k, 0, w - 14 * k, h), brush);
        m_rt->EndDraw();
        brush->Release();
    }
    static LRESULT CALLBACK Proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
        auto* self = reinterpret_cast<VolumeOsd*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        if (self && msg == WM_TIMER) { KillTimer(hwnd, 1); ShowWindow(hwnd, SW_HIDE); return 0; }
        if (self && msg == WM_PAINT) { ValidateRect(hwnd, nullptr); self->Draw(); return 0; }
        if (msg == WM_MOUSEACTIVATE) return MA_NOACTIVATE;
        return DefWindowProcW(hwnd, msg, wp, lp);
    }

    HINSTANCE m_instance; HWND m_hwnd = nullptr;
    ID2D1Factory* m_d2d = nullptr; IDWriteFactory* m_dw = nullptr; ID2D1HwndRenderTarget* m_rt = nullptr;
    IDWriteTextFormat* m_icon = nullptr; IDWriteTextFormat* m_text = nullptr;
    int m_percent = 0; bool m_muted = false;
};
}  // namespace ydesk
