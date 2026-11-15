// Does Explorer honour app-bar reservations right now? Registers a 30 px strip at the top of the
// primary monitor, reads the work area, removes the strip and reads it again (2026-11-07: after an
// Explorer restart YDesk's bar and dock reserved but the work area stayed the whole screen).
#include <windows.h>
#include <shellapi.h>
#include <cstdio>

static RECT Work() {
    RECT r{};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &r, 0);
    return r;
}

int wmain() {
    SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    HWND h = CreateWindowExW(WS_EX_TOOLWINDOW, L"STATIC", L"appbar probe", WS_POPUP, 0, 0, 10, 30, nullptr, nullptr, nullptr, nullptr);
    RECT w0 = Work();
    APPBARDATA abd{sizeof(abd)};
    abd.hWnd = h;
    abd.uCallbackMessage = WM_APP + 1;
    BOOL added = static_cast<BOOL>(SHAppBarMessage(ABM_NEW, &abd));
    abd.uEdge = ABE_TOP;
    abd.rc = {0, 0, GetSystemMetrics(SM_CXSCREEN), 30};
    SHAppBarMessage(ABM_QUERYPOS, &abd);
    RECT queried = abd.rc;
    abd.rc.bottom = abd.rc.top + 30;
    SHAppBarMessage(ABM_SETPOS, &abd);
    Sleep(600);
    RECT w1 = Work();
    SHAppBarMessage(ABM_REMOVE, &abd);
    Sleep(400);
    RECT w2 = Work();
    APPBARDATA tb{sizeof(tb)};
    UINT_PTR state = SHAppBarMessage(ABM_GETSTATE, &tb);
    wprintf(L"ABM_NEW %d; query gave [%ld,%ld-%ld,%ld]\nwork before [%ld,%ld-%ld,%ld], with strip [%ld,%ld-%ld,%ld], after removal [%ld,%ld-%ld,%ld]\ntaskbar state %llu\n",
            added, queried.left, queried.top, queried.right, queried.bottom, w0.left, w0.top, w0.right, w0.bottom, w1.left, w1.top, w1.right, w1.bottom,
            w2.left, w2.top, w2.right, w2.bottom, static_cast<unsigned long long>(state));
    DestroyWindow(h);
    return 0;
}
