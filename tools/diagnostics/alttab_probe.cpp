// Does Alt+Tab work? Holds Alt, presses Tab, looks for Explorer's task switcher window, then presses
// Esc before releasing Alt (so no window is switched to) — 2026-11-07, "alt键又失效了".
// Also reports which low-level keyboard hooks' processes are suspicious? (not visible from here.)
#include <windows.h>
#include <dwmapi.h>
#include <cstdio>
#include <string>

static void Key(WORD vk, bool up) {
    INPUT in{};
    in.type = INPUT_KEYBOARD;
    in.ki.wVk = vk;
    in.ki.dwFlags = up ? KEYEVENTF_KEYUP : 0;
    SendInput(1, &in, sizeof(in));
}

int wmain() {
    SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    HWND fgBefore = GetForegroundWindow();
    Key(VK_LMENU, false);
    Sleep(60);
    short altSeen = GetAsyncKeyState(VK_MENU);
    Key(VK_TAB, false);
    Key(VK_TAB, true);
    Sleep(700);
    int found = 0;
    EnumWindows(
        [](HWND h, LPARAM p) -> BOOL {
            if (!IsWindowVisible(h)) return TRUE;
            wchar_t cls[64]{}, title[64]{};
            GetClassNameW(h, cls, 64);
            GetWindowTextW(h, title, 64);
            if (!wcscmp(cls, L"XamlExplorerHostIslandWindow") || !wcscmp(cls, L"MultitaskingViewFrame") || wcsstr(title, L"Task Switching") ||
                wcsstr(title, L"任务切换")) {
                RECT r{};
                GetWindowRect(h, &r);
                DWORD cloaked = 0;
                DwmGetWindowAttribute(h, DWMWA_CLOAKED, &cloaked, sizeof(cloaked));
                wprintf(L"switcher candidate: %ls '%ls' [%ld,%ld %ldx%ld] cloaked %lu\n", cls, title, r.left, r.top, r.right - r.left, r.bottom - r.top, cloaked);
                if (!cloaked && r.right - r.left > 100) ++*reinterpret_cast<int*>(p);
            }
            return TRUE;
        },
        reinterpret_cast<LPARAM>(&found));
    Key(VK_ESCAPE, false);
    Key(VK_ESCAPE, true);
    Sleep(80);
    Key(VK_LMENU, true);
    Sleep(150);
    wprintf(L"Alt seen down by Windows: %ls; task switcher shown: %ls; foreground kept: %ls\n", (altSeen & 0x8000) ? L"yes" : L"NO",
            found ? L"yes" : L"NO", GetForegroundWindow() == fgBefore ? L"yes" : L"no");
    return found ? 0 : 1;
}
