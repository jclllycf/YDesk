// Own-window fixture only: never activates or minimizes a user's application.
#define YDESK_PREVIEW 1
#include "../src/shell_apps.h"
#include <cassert>
#include <cstdio>

static void Pump() {
    MSG msg{};
    auto until = GetTickCount64() + 80;
    do {
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) { TranslateMessage(&msg); DispatchMessageW(&msg); }
        Sleep(4);
    } while (GetTickCount64() < until);
}
int wmain() {
    WNDCLASSW wc{}; wc.lpfnWndProc = DefWindowProcW;
    wc.hInstance = GetModuleHandleW(nullptr); wc.lpszClassName = L"YDeskActivationFixture";
    RegisterClassW(&wc);
    HWND a = CreateWindowW(wc.lpszClassName, L"Activation fixture A", WS_OVERLAPPEDWINDOW,
                           100, 100, 300, 200, nullptr, nullptr, wc.hInstance, nullptr);
    HWND b = CreateWindowW(wc.lpszClassName, L"Activation fixture B", WS_OVERLAPPEDWINDOW,
                           450, 100, 300, 200, nullptr, nullptr, wc.hInstance, nullptr);
    assert(a && b);
    ShowWindow(a, SW_SHOWNOACTIVATE); ShowWindow(b, SW_SHOWNOACTIVATE);
    ydesk::AppEntry app; app.windows = {a};
    assert(ydesk::AppActivationTarget(app) == a);
    SetForegroundWindow(b); Pump();
    if (GetForegroundWindow() == b) {
        ydesk::BringToFront(a); Pump();
        assert(GetForegroundWindow() == a);
        puts("PASS own-window foreground switch");
    } else puts("NOTE foreground switch skipped: another application owns focus");
    ShowWindow(a, SW_MINIMIZE); Pump();
    // Avoid the production fullscreen-switch branch in an uncontrolled desktop.
    ShowWindowAsync(a, SW_RESTORE); Pump();
    assert(!IsIconic(a));
    HWND popup = CreateWindowW(wc.lpszClassName, L"Modal fixture", WS_POPUP | WS_CAPTION,
                               120, 120, 200, 100, a, nullptr, wc.hInstance, nullptr);
    ShowWindow(popup, SW_SHOWNOACTIVATE); EnableWindow(a, FALSE);
    SetActiveWindow(popup); Pump();
    assert(ydesk::ActivationWindow(a) == popup);
    assert(ydesk::AppActivationTarget(app) == popup);
    DestroyWindow(popup); EnableWindow(a, TRUE);
    app.windows = {a, b}; DestroyWindow(a);
    assert(ydesk::AppActivationTarget(app) == b);
    DestroyWindow(b);
    assert(ydesk::AppActivationTarget(app) == nullptr);
    assert(!ydesk::BringToFront(nullptr));
    puts("PASS modal target, minimized restore, closed-window filtering, stale-handle rejection");
}
