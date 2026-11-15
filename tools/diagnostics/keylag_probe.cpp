// Key-to-WM_CHAR latency probe: a foreground window with an edit box, a key injected with
// SendInput, and the time until the character arrives in the edit control's message loop
// (QueryPerformanceCounter). Includes every low-level hook in the path. Prints percentiles.
//   keylag_probe.exe [samples] [spacing_ms]
#include <windows.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <vector>

static LARGE_INTEGER g_freq, g_sent;
static std::vector<double> g_ms;
static bool g_waiting = false;
static HWND g_edit;
static WNDPROC g_editProc;

static LRESULT CALLBACK EditProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_CHAR && g_waiting) {
        LARGE_INTEGER now;
        QueryPerformanceCounter(&now);
        g_ms.push_back((now.QuadPart - g_sent.QuadPart) * 1000.0 / g_freq.QuadPart);
        g_waiting = false;
    }
    return CallWindowProcW(g_editProc, h, m, w, l);
}

static LRESULT CALLBACK WinProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_CHAR && g_waiting) {  // (focus may sit on the window itself rather than the edit)
        LARGE_INTEGER now;
        QueryPerformanceCounter(&now);
        g_ms.push_back((now.QuadPart - g_sent.QuadPart) * 1000.0 / g_freq.QuadPart);
        g_waiting = false;
    }
    return DefWindowProcW(h, m, w, l);
}

static void Tap(WORD vk) {
    INPUT in[2]{};
    in[0].type = in[1].type = INPUT_KEYBOARD;
    in[0].ki.wVk = in[1].ki.wVk = vk;
    in[1].ki.dwFlags = KEYEVENTF_KEYUP;
    QueryPerformanceCounter(&g_sent);
    g_waiting = true;
    SendInput(2, in, sizeof(INPUT));
}

// Foreground rules: attach to the current foreground thread's input for the call.
static void TakeForeground(HWND win, HWND edit) {
    HWND fg = GetForegroundWindow();
    DWORD fgThread = fg ? GetWindowThreadProcessId(fg, nullptr) : 0, me = GetCurrentThreadId();
    if (fgThread && fgThread != me) AttachThreadInput(me, fgThread, TRUE);
    keybd_event(VK_MENU, 0, 0, 0);
    keybd_event(VK_MENU, 0, KEYEVENTF_KEYUP, 0);
    SetForegroundWindow(win);
    BringWindowToTop(win);
    SetFocus(edit);
    if (fgThread && fgThread != me) AttachThreadInput(me, fgThread, FALSE);
}

int wmain(int argc, wchar_t** argv) {
    int samples = argc > 1 ? _wtoi(argv[1]) : 200, spacing = argc > 2 ? _wtoi(argv[2]) : 20;
    QueryPerformanceFrequency(&g_freq);
    WNDCLASSW wc{};
    wc.lpfnWndProc = WinProc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = L"KeyLagProbe";
    RegisterClassW(&wc);
    HWND win = CreateWindowExW(WS_EX_TOPMOST, wc.lpszClassName, L"keylag probe", WS_POPUP | WS_VISIBLE | WS_BORDER, 500, 400, 500, 80, nullptr, nullptr, wc.hInstance, nullptr);
    g_edit = CreateWindowExW(0, L"EDIT", L"", WS_CHILD | WS_VISIBLE, 4, 4, 480, 60, win, nullptr, wc.hInstance, nullptr);
    g_editProc = reinterpret_cast<WNDPROC>(SetWindowLongPtrW(g_edit, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(EditProc)));
    TakeForeground(win, g_edit);
    MSG msg;
    auto pump = [&](int ms) {
        ULONGLONG end = GetTickCount64() + ms;
        while (GetTickCount64() < end) {
            while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) { TranslateMessage(&msg); DispatchMessageW(&msg); }
            MsgWaitForMultipleObjects(0, nullptr, FALSE, 1, QS_ALLINPUT);
        }
    };
    pump(500);
    for (int i = 0; i < samples; i++) {
        if (GetForegroundWindow() != win) { TakeForeground(win, g_edit); pump(50); }
        if (i % 20 == 19) SetWindowTextW(g_edit, L"");
        Tap(VK_SPACE);  // (a letter would be eaten by an active IME: no WM_CHAR until the composition is committed)
        ULONGLONG until = GetTickCount64() + 300;
        while (g_waiting && GetTickCount64() < until) pump(1);
        if (g_waiting) { g_ms.push_back(300); g_waiting = false; }
        pump(spacing);
    }
    std::vector<double> v = g_ms;
    std::sort(v.begin(), v.end());
    auto p = [&](double q) { return v.empty() ? 0.0 : v[std::min<size_t>(v.size() - 1, static_cast<size_t>(q * v.size()))]; };
    int over = static_cast<int>(std::count_if(v.begin(), v.end(), [](double x) { return x > 16.7; }));
    wchar_t cls[64]{};
    GetClassNameW(GetForegroundWindow(), cls, 64);
    wchar_t text[32]{};
    GetWindowTextW(g_edit, text, 32);
    wprintf(L"(foreground at end: %ls, probe is foreground: %d, edit text length: %zu)\n", cls, GetForegroundWindow() == win, wcslen(text));
    printf("n=%zu  p50=%.2f ms  p95=%.2f ms  p99=%.2f ms  max=%.2f ms  over16.7ms=%d  lost=%d\n", v.size(), p(0.5), p(0.95), p(0.99), v.empty() ? 0.0 : v.back(), over,
           static_cast<int>(std::count(v.begin(), v.end(), 300.0)));
    return 0;
}
