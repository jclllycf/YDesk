#include "../src/window_motion_anchor.h"
#include <cassert>
#include <cstdio>

static void Pump() {
    auto until = GetTickCount64() + 100; MSG msg{};
    do {
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) { TranslateMessage(&msg); DispatchMessageW(&msg); }
        Sleep(4);
    } while (GetTickCount64() < until);
}
static RECT Bounds(HWND hwnd) { RECT rect{}; assert(GetWindowRect(hwnd, &rect)); return rect; }
static bool SameRect(RECT a, RECT b) {
    return a.left == b.left && a.top == b.top && a.right == b.right && a.bottom == b.bottom;
}
static WINDOWPLACEMENT Placement(HWND hwnd) {
    WINDOWPLACEMENT wp{sizeof(wp)}; assert(GetWindowPlacement(hwnd, &wp)); return wp;
}
static void CheckHint(HWND hwnd, RECT anchor) {
    auto before = Placement(hwnd); auto bounds = Bounds(hwnd); HWND foreground = GetForegroundWindow();
    bool iconic = IsIconic(hwnd) != FALSE, zoomed = IsZoomed(hwnd) != FALSE;
    bool applied = ydesk::SetDockMinimizeAnchor(hwnd, anchor); Pump();
    auto after = Placement(hwnd);
    MONITORINFO mi{sizeof(mi)}; assert(GetMonitorInfoW(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST), &mi));
    auto expected = ydesk::DockMinimizeWorkspacePoint({anchor.left, anchor.top}, mi.rcMonitor, mi.rcWork,
                                                     (GetWindowLongPtrW(hwnd, GWL_EXSTYLE) & WS_EX_TOOLWINDOW) != 0);
    if (iconic) {
        assert(!applied);
        assert(after.ptMinPosition.x == before.ptMinPosition.x && after.ptMinPosition.y == before.ptMinPosition.y);
    } else {
        assert(applied);
        assert(after.ptMinPosition.x == expected.x && after.ptMinPosition.y == expected.y);
    }
    assert(before.showCmd == after.showCmd && SameRect(before.rcNormalPosition, after.rcNormalPosition));
    assert((before.flags & WPF_RESTORETOMAXIMIZED) == (after.flags & WPF_RESTORETOMAXIMIZED));
    assert((IsIconic(hwnd) != FALSE) == iconic && (IsZoomed(hwnd) != FALSE) == zoomed);
    if (!iconic) assert(SameRect(bounds, Bounds(hwnd)));
    assert(GetForegroundWindow() == foreground);
}
int wmain() {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    auto p = ydesk::DockMinimizeWorkspacePoint({-1800, 960}, {-1920, 0, 0, 1080}, {-1880, 42, 0, 1000}, false);
    assert(p.x == -1840 && p.y == 918);
    p = ydesk::DockMinimizeWorkspacePoint({-1800, 960}, {-1920, 0, 0, 1080}, {-1880, 42, 0, 1000}, true);
    assert(p.x == -1800 && p.y == 960);
    p = ydesk::DockMinimizeWorkspacePoint({300, -180}, {0, -1200, 1920, 0}, {0, -1160, 1920, -80}, false);
    assert(p.x == 300 && p.y == -220);
    puts("PASS workspace conversion: top/left reservations, negative monitor origins and tool-window screen coordinates");

    WNDCLASSW wc{}; wc.lpfnWndProc = DefWindowProcW; wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = L"YDeskWindowMotionAnchorFixture"; assert(RegisterClassW(&wc));
    HWND a = CreateWindowW(wc.lpszClassName, L"YDesk motion-anchor fixture", WS_OVERLAPPEDWINDOW,
                          180, 150, 620, 410, nullptr, nullptr, wc.hInstance, nullptr);
    HWND other = CreateWindowW(wc.lpszClassName, L"YDesk focus fixture", WS_OVERLAPPEDWINDOW,
                              220, 190, 320, 200, nullptr, nullptr, wc.hInstance, nullptr);
    assert(a && other); ShowWindow(a, SW_SHOWNOACTIVATE); ShowWindow(other, SW_SHOWNOACTIVATE); Pump();
    MONITORINFO mi{sizeof(mi)}; assert(GetMonitorInfoW(MonitorFromWindow(a, MONITOR_DEFAULTTONEAREST), &mi));
    RECT anchor{mi.rcWork.left + 200, mi.rcWork.bottom - 28, mi.rcWork.left + 248, mi.rcWork.bottom};
    CheckHint(a, anchor);
    puts("PASS normal window hint readback preserves bounds/show-state/focus");
    ShowWindow(a, SW_SHOWMAXIMIZED); Pump(); SetForegroundWindow(other); Pump();
    CheckHint(a, anchor);
    puts("PASS maximized window hint readback preserves maximized state/bounds/focus");
    ShowWindow(a, SW_MINIMIZE); Pump();
    assert(Placement(a).flags & WPF_RESTORETOMAXIMIZED);
    CheckHint(a, anchor);
    puts("PASS minimized-from-maximized hint safely declines; preserves restore state and does not restore/activate");
    ShowWindow(a, SW_RESTORE); Pump(); assert(IsZoomed(a));
    ShowWindow(a, SW_RESTORE); Pump(); ShowWindow(a, SW_MINIMIZE); Pump();
    CheckHint(a, anchor);
    puts("PASS normal-minimized hint safely declines; preserves restore bounds and state");
    assert(!ydesk::SetDockMinimizeAnchor(nullptr, anchor));
    assert(!ydesk::SetDockMinimizeAnchor(a, {1, 2, 1, 20}));
    HWND fixed = CreateWindowW(wc.lpszClassName, L"YDesk fixed fixture", WS_OVERLAPPED | WS_CAPTION,
                              200, 200, 320, 220, nullptr, nullptr, wc.hInstance, nullptr);
    assert(!ydesk::SetDockMinimizeAnchor(fixed, anchor)); DestroyWindow(fixed);
    HWND child = CreateWindowW(wc.lpszClassName, L"YDesk child fixture", WS_CHILD | WS_CAPTION | WS_THICKFRAME,
                              0, 0, 120, 100, other, nullptr, wc.hInstance, nullptr);
    assert(child && !ydesk::SetDockMinimizeAnchor(child, anchor)); DestroyWindow(child);
    HWND full = CreateWindowW(wc.lpszClassName, L"YDesk fullscreen fixture", WS_OVERLAPPEDWINDOW,
                             mi.rcMonitor.left, mi.rcMonitor.top, mi.rcMonitor.right-mi.rcMonitor.left,
                             mi.rcMonitor.bottom-mi.rcMonitor.top, nullptr, nullptr, wc.hInstance, nullptr);
    assert(full); ShowWindow(full, SW_SHOWNOACTIVATE); Pump();
    assert(!ydesk::SetDockMinimizeAnchor(full, anchor)); DestroyWindow(full);
    HWND tool = CreateWindowExW(WS_EX_TOOLWINDOW, wc.lpszClassName, L"YDesk tool fixture", WS_OVERLAPPEDWINDOW,
                               220, 190, 320, 200, nullptr, nullptr, wc.hInstance, nullptr);
    assert(tool); ShowWindow(tool, SW_SHOWNOACTIVATE); Pump(); CheckHint(tool, anchor); DestroyWindow(tool);
    DestroyWindow(other); DestroyWindow(a);
    puts("PASS invalid, non-resizable, child and fullscreen windows rejected; tool-window screen coordinates retained");
    puts("NOTE placement-hint tests do not verify visual animation trajectory; minimized restore uses Shell fallback");
    return 0;
}
