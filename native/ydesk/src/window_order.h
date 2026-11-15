// Questions about the other windows on the desktop, answered from a snapshot
// (EnumWindows): walking the z-order live with GetWindow can go round forever
// while windows reorder.
#pragma once

#include <windows.h>
#include <dwmapi.h>

namespace ydesk {

// Whether `other` is above `window` in z-order.
inline bool IsAbove(HWND other, HWND window) {
    if (!other || !window) return false;
    struct Search { HWND other, window; bool above, done; } search{other, window, false, false};
    EnumWindows([](HWND h, LPARAM param) -> BOOL {
        auto& s = *reinterpret_cast<Search*>(param);
        if (h == s.other) s.above = true;
        if (h == s.window) s.done = true;
        return !s.done;
    }, reinterpret_cast<LPARAM>(&search));
    return search.above && search.done;
}

// An ordinary app window covering the whole of `monitor` (a full-screen game
// or video, or a presentation), in front or behind others; nullptr if none.
// With `aboveOnly`, only those above `aboveOnly` in z-order that keep
// themselves on top (always-on-top), which would cover it.
inline HWND FullscreenWindow(HMONITOR monitor, HWND aboveOnly = nullptr) {
    struct Search { HMONITOR monitor; HWND stopAt; RECT screen; DWORD self; HWND found; } search{monitor, aboveOnly, {}, GetCurrentProcessId(), nullptr};
    MONITORINFO mi{sizeof(mi)};
    if (!GetMonitorInfoW(monitor, &mi)) return nullptr;
    search.screen = mi.rcMonitor;
    EnumWindows([](HWND h, LPARAM param) -> BOOL {
        auto& s = *reinterpret_cast<Search*>(param);
        if (h == s.stopAt) return FALSE;
        if (!IsWindowVisible(h) || IsIconic(h)) return TRUE;
        LONG_PTR ex = GetWindowLongPtrW(h, GWL_EXSTYLE);
        if (ex & (WS_EX_TOOLWINDOW | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE)) return TRUE;
        if (s.stopAt && !(ex & WS_EX_TOPMOST)) return TRUE;
        DWORD cloaked = 0;
        if (SUCCEEDED(DwmGetWindowAttribute(h, DWMWA_CLOAKED, &cloaked, sizeof(cloaked))) && cloaked) return TRUE;
        DWORD pid = 0;
        GetWindowThreadProcessId(h, &pid);
        if (pid == s.self) return TRUE;
        wchar_t cls[64]{};
        GetClassNameW(h, cls, 64);
        if (!wcscmp(cls, L"Progman") || !wcscmp(cls, L"WorkerW") || !wcscmp(cls, L"Windows.UI.Core.CoreWindow") || !wcscmp(cls, L"Shell_TrayWnd"))
            return TRUE;
        RECT r{};
        if (!GetWindowRect(h, &r)) return TRUE;
        if (r.left <= s.screen.left && r.top <= s.screen.top && r.right >= s.screen.right && r.bottom >= s.screen.bottom) {
            s.found = h;
            return FALSE;
        }
        return TRUE;
    }, reinterpret_cast<LPARAM>(&search));
    return search.found;
}

// Whether an app window on `monitor` is maximized, in front or behind others
// (not minimized, not on another virtual desktop, not YDesk's own). With
// `dock` (screen px), a resizable window reaching down to it counts too, as
// a window snapped to a side does.
inline bool AnyMaximized(HMONITOR monitor, RECT const* dock = nullptr) {
    struct Search { HMONITOR monitor; RECT const* dock; RECT work; DWORD self; bool found; } search{monitor, dock, {}, GetCurrentProcessId(), false};
    MONITORINFO mi{sizeof(mi)};
    if (GetMonitorInfoW(monitor, &mi)) search.work = mi.rcWork;
    EnumWindows([](HWND h, LPARAM param) -> BOOL {
        auto& s = *reinterpret_cast<Search*>(param);
        if (!IsWindowVisible(h) || IsIconic(h)) return TRUE;
        LONG_PTR style = GetWindowLongPtrW(h, GWL_STYLE), ex = GetWindowLongPtrW(h, GWL_EXSTYLE);
        if (ex & (WS_EX_TOOLWINDOW | WS_EX_TRANSPARENT)) return TRUE;
        bool maximized = IsZoomed(h) != FALSE;
        if (!maximized && (!s.dock || !(style & WS_THICKFRAME))) return TRUE;
        if (!maximized) {
            RECT r{};
            if (FAILED(DwmGetWindowAttribute(h, DWMWA_EXTENDED_FRAME_BOUNDS, &r, sizeof(r))) && !GetWindowRect(h, &r)) return TRUE;
            bool reaches = r.bottom >= s.work.bottom - 2 && r.top < s.work.bottom && r.right > s.dock->left && r.left < s.dock->right;
            if (!reaches) return TRUE;
        }
        DWORD cloaked = 0;
        if (SUCCEEDED(DwmGetWindowAttribute(h, DWMWA_CLOAKED, &cloaked, sizeof(cloaked))) && cloaked) return TRUE;
        if (MonitorFromWindow(h, MONITOR_DEFAULTTONEAREST) != s.monitor) return TRUE;
        DWORD pid = 0;
        GetWindowThreadProcessId(h, &pid);
        if (pid == s.self) return TRUE;
        s.found = true;
        return FALSE;
    }, reinterpret_cast<LPARAM>(&search));
    return search.found;
}

}  // namespace ydesk
