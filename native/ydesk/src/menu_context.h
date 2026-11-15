#pragma once
#include <windows.h>
#include <cwchar>

namespace ydesk {
// A parent tray grid remains open while one of its own/context-provider menus
// takes focus. Only an actual click outside that menu family dismisses it.
inline bool MenuContextContains(HWND grid, HWND child, DWORD provider, POINT at) {
    auto inside = [&](HWND hwnd) { RECT r{}; return hwnd && IsWindowVisible(hwnd) && GetWindowRect(hwnd, &r) && PtInRect(&r, at); };
    if (inside(grid) || inside(child)) return true;
    HWND window = WindowFromPoint(at);
    if (!window || !provider) return false;
    window = GetAncestor(window, GA_ROOT);
    DWORD pid = 0; GetWindowThreadProcessId(window, &pid);
    if (pid != provider) return false;
    wchar_t type[64]{}; GetClassNameW(window, type, 64);
    if (wcscmp(type, L"#32768") == 0) return true;
    // Electron/Qt/custom popup windows need to retain their original command
    // handling. Exempt popup surfaces, not the app's ordinary captioned window.
    auto style = GetWindowLongPtrW(window, GWL_STYLE);
    return (style & WS_POPUP) && !(style & WS_CAPTION);
}
} // namespace ydesk
