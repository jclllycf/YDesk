// The icon being dragged, following the pointer (a tray icon pulled from the tray grid to the status
// bar to keep it there, or off the bar to put it back): a small layered window, click-through.
#pragma once

#include <windows.h>

#include <cstdint>

namespace ydesk {

class DragGhost {
public:
    explicit DragGhost(HINSTANCE instance) {
        WNDCLASSEXW wc{sizeof(wc)};
        wc.lpfnWndProc = DefWindowProcW;
        wc.hInstance = instance;
        wc.lpszClassName = L"YDeskDragGhost";
        RegisterClassExW(&wc);
        m_hwnd = CreateWindowExW(WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_NOACTIVATE, wc.lpszClassName, L"",
                                 WS_POPUP, 0, 0, 1, 1, nullptr, nullptr, instance, nullptr);
    }
    ~DragGhost() {
        if (m_hwnd) DestroyWindow(m_hwnd);
    }
    DragGhost(DragGhost const&) = delete;
    DragGhost& operator=(DragGhost const&) = delete;

    // `icon` drawn `px` square, centred on `at` (screen px), a little see-through.
    void Show(HICON icon, int px, POINT at) {
        if (!m_hwnd || !icon || px <= 0) return;
        m_px = px;
        BITMAPINFO bi{};
        bi.bmiHeader = {sizeof(BITMAPINFOHEADER), px, -px, 1, 32, BI_RGB};
        void* bits = nullptr;
        HDC screen = GetDC(nullptr);
        HDC dc = CreateCompatibleDC(screen);
        HBITMAP bitmap = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
        if (!bitmap || !bits) {
            DeleteDC(dc);
            ReleaseDC(nullptr, screen);
            return;
        }
        HGDIOBJ old = SelectObject(dc, bitmap);
        DrawIconEx(dc, 0, 0, icon, px, px, 0, nullptr, DI_NORMAL);
        auto* p = static_cast<uint32_t*>(bits);
        bool alpha = false;
        for (int i = 0; i < px * px && !alpha; i++) alpha = (p[i] >> 24) != 0;
        if (!alpha)
            for (int i = 0; i < px * px; i++)
                if (p[i] & 0xFFFFFF) p[i] |= 0xFF000000;
        POINT from{0, 0}, to{at.x - px / 2, at.y - px / 2};
        SIZE size{px, px};
        BLENDFUNCTION blend{AC_SRC_OVER, 0, 220, AC_SRC_ALPHA};
        UpdateLayeredWindow(m_hwnd, screen, &to, &size, dc, &from, 0, &blend, ULW_ALPHA);
        SelectObject(dc, old);
        DeleteObject(bitmap);
        DeleteDC(dc);
        ReleaseDC(nullptr, screen);
        ShowWindow(m_hwnd, SW_SHOWNOACTIVATE);
        SetWindowPos(m_hwnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    }
    void Move(POINT at) {
        if (m_hwnd && IsWindowVisible(m_hwnd))
            SetWindowPos(m_hwnd, HWND_TOPMOST, at.x - m_px / 2, at.y - m_px / 2, 0, 0, SWP_NOSIZE | SWP_NOACTIVATE);
    }
    void Hide() {
        if (m_hwnd) ShowWindow(m_hwnd, SW_HIDE);
    }

private:
    HWND m_hwnd = nullptr;
    int m_px = 0;
};

}  // namespace ydesk
