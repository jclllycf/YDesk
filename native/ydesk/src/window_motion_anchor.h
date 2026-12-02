#pragma once
#include "settings_app.h"

namespace ydesk {

inline bool HasWindowRegion(HWND hwnd) {
    RECT bounds{};
    return GetWindowRgnBox(hwnd, &bounds) != ERROR;
}

inline bool KeepsOwnWindowGeometry(HWND hwnd) {
    return IsSettingsWindow(hwnd) || HasWindowRegion(hwnd);
}

inline bool AllowsDockMinimizeTarget(HWND hwnd) {
    return IsSettingsWindow(hwnd) || !HasWindowRegion(hwnd);
}

// WINDOWPLACEMENT uses workspace coordinates for ordinary top-level windows,
// but screen coordinates for tool windows. Preserve negative monitor origins.
inline POINT DockMinimizeWorkspacePoint(POINT screen, RECT monitor, RECT work, bool toolWindow) {
    if (!toolWindow) {
        screen.x -= work.left - monitor.left;
        screen.y -= work.top - monitor.top;
    }
    return screen;
}

// Supply Windows with the Dock's minimized-position hint. This does not replace
// DWM's transition renderer or promise a particular animation trajectory.
// Keep the current show state, restored bounds and restore-to-maximized flag.
inline bool SetDockMinimizeAnchor(HWND hwnd, RECT screenAnchor) {
    if (!IsWindow(hwnd) || screenAnchor.right <= screenAnchor.left || screenAnchor.bottom <= screenAnchor.top ||
        GetAncestor(hwnd, GA_ROOT) != hwnd || GetWindow(hwnd, GW_OWNER) || KeepsOwnWindowGeometry(hwnd)) return false;
    auto style = GetWindowLongPtrW(hwnd, GWL_STYLE);
    auto ex = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
    if ((style & WS_CHILD) || (style & WS_CAPTION) != WS_CAPTION || !(style & WS_THICKFRAME) ||
        (ex & WS_EX_NOACTIVATE)) return false;

    MONITORINFO mi{sizeof(mi)};
    if (!GetMonitorInfoW(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST), &mi)) return false;
    RECT visible{};
    if (!IsIconic(hwnd) && !IsZoomed(hwnd) && GetWindowRect(hwnd, &visible) &&
        visible.left <= mi.rcMonitor.left && visible.top <= mi.rcMonitor.top &&
        visible.right >= mi.rcMonitor.right && visible.bottom >= mi.rcMonitor.bottom) return false;

    WINDOWPLACEMENT placement{sizeof(placement)};
    if (!GetWindowPlacement(hwnd, &placement)) return false;
    POINT point = DockMinimizeWorkspacePoint({screenAnchor.left, screenAnchor.top}, mi.rcMonitor, mi.rcWork,
                                             (ex & WS_EX_TOOLWINDOW) != 0);
    // Modern Windows normalizes a minimized taskbar window to (-32000, -32000)
    // and ignores new ptMinPosition hints until it is restored. Avoid repeating
    // its show command; callers can retain their Shell GETMINRECT fallback.
    if (IsIconic(hwnd)) return false;
    if (placement.ptMinPosition.x == point.x && placement.ptMinPosition.y == point.y)
        return true;
    placement.ptMinPosition = point;
    placement.flags |= WPF_SETMINPOSITION | WPF_ASYNCWINDOWPLACEMENT;
    return SetWindowPlacement(hwnd, &placement) != FALSE;
}

}  // namespace ydesk
