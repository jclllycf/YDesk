// ==WindhawkMod==
// @id              y-search-at-start
// @name            Y Search at Start
// @description     Keep native search centered above YDesk instead of jumping to the left taskbar edge
// @version         0.1.0
// @author          Y Windows Desktop Customization
// @include         explorer.exe
// @include         SearchHost.exe
// @architecture    x86-64
// @compilerOptions -luser32 -ladvapi32 -ldwmapi
// ==/WindhawkMod==

// Original implementation. Only public window APIs; no input interception,
// search replacement, private symbols, process restarts or taskbar changes.
#include <dwmapi.h>
#include <algorithm>
#include <atomic>
#include "y-search-placement.h"

namespace {
std::atomic<bool> unloading{false};
decltype(&SetWindowPos) setPosOriginal;
decltype(&DeferWindowPos) deferPosOriginal;
decltype(&DwmSetWindowAttribute) dwmOriginal;
thread_local bool correcting = false;
constexpr wchar_t nativeX[] = L"YDesk.Search.NativeX";
constexpr wchar_t nativeY[] = L"YDesk.Search.NativeY";
constexpr wchar_t appliedX[] = L"YDesk.Search.AppliedX";
constexpr wchar_t appliedY[] = L"YDesk.Search.AppliedY";
constexpr wchar_t hasOriginal[] = L"YDesk.Search.HasOriginal";

void Put(HWND h, const wchar_t* key, int value) {
    SetPropW(h, key, reinterpret_cast<HANDLE>(static_cast<INT_PTR>(value)));
}
int Read(HWND h, const wchar_t* key) {
    return static_cast<int>(reinterpret_cast<INT_PTR>(GetPropW(h, key)));
}
bool IsSearch(HWND h) {
    wchar_t cls[64]{};
    if (!GetClassNameW(h, cls, ARRAYSIZE(cls)) || wcscmp(cls, L"Windows.UI.Core.CoreWindow")) return false;
    DWORD pid = 0;
    GetWindowThreadProcessId(h, &pid);
    HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!process) return false;
    wchar_t path[MAX_PATH]{};
    DWORD length = ARRAYSIZE(path);
    bool found = QueryFullProcessImageNameW(process, 0, path, &length);
    CloseHandle(process);
    const wchar_t* file = wcsrchr(path, L'\\');
    return found && file && _wcsicmp(file + 1, L"SearchHost.exe") == 0;
}
bool Anchor(HWND h, int& x, int& y, int cx, int cy, UINT& flags) {
    if (unloading || correcting || !IsSearch(h) || (flags & SWP_HIDEWINDOW)) return false;
    RECT current{};
    if (!GetWindowRect(h, &current)) return false;
    if (flags & SWP_NOSIZE) { cx = current.right - current.left; cy = current.bottom - current.top; }
    const int originalX = flags & SWP_NOMOVE ? current.left : x;
    const int originalY = flags & SWP_NOMOVE ? current.top : y;
    HWND dock = FindWindowW(L"YDeskDock", L"YDesk Dock");
    if (!dock) return false;
    HANDLE dockTop = GetPropW(dock, MAKEINTATOM(0x5944));
    if (!dockTop) return false;
    // Keep a secondary-monitor search on that monitor. Never steal focus or
    // drag a search window to the primary monitor just because YDesk is there.
    RECT proposed{originalX, originalY, originalX + cx, originalY + cy};
    HMONITOR monitor = MonitorFromRect(&proposed, MONITOR_DEFAULTTONEAREST);
    if (monitor != MonitorFromWindow(dock, MONITOR_DEFAULTTONEAREST)) return false;
    MONITORINFO info{sizeof(info)};
    if (!GetMonitorInfoW(monitor, &info)) return false;
    const int dpi = GetDpiForWindow(h);
    auto target = YSearchPlace(info.rcWork.left, info.rcWork.top, info.rcWork.right,
                              info.rcWork.bottom, Read(dock, MAKEINTATOM(0x5944)), cx, cy, dpi);
    if (!target.valid) return false;
    if (originalX != target.x || originalY != target.y) {
        // Preserve the most recent Windows-requested location, shared between
        // Explorer and SearchHost. A call at our own position isn't a new native request.
        if (!GetPropW(h, hasOriginal) || originalX != Read(h, appliedX) || originalY != Read(h, appliedY)) {
            Put(h, nativeX, originalX); Put(h, nativeY, originalY);
            Put(h, hasOriginal, 1);
        }
    }
    Put(h, appliedX, target.x); Put(h, appliedY, target.y);
    x = target.x; y = target.y;
    flags &= ~SWP_NOMOVE;
    return true;
}
BOOL WINAPI SetPosHook(HWND h, HWND after, int x, int y, int cx, int cy, UINT flags) {
    Anchor(h, x, y, cx, cy, flags);
    return setPosOriginal(h, after, x, y, cx, cy, flags);
}
HDWP WINAPI DeferPosHook(HDWP batch, HWND h, HWND after, int x, int y, int cx, int cy, UINT flags) {
    Anchor(h, x, y, cx, cy, flags);
    return deferPosOriginal(batch, h, after, x, y, cx, cy, flags);
}
void Correct(HWND h) {
    struct DpiScope {
        DPI_AWARENESS_CONTEXT old = SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
        ~DpiScope() { if (old) SetThreadDpiAwarenessContext(old); }
    } dpiScope;
    RECT r{};
    if (!GetWindowRect(h, &r)) return;
    int x = r.left, y = r.top;
    UINT flags = SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOZORDER | SWP_NOOWNERZORDER;
    if (Anchor(h, x, y, 0, 0, flags) && (x != r.left || y != r.top)) {
        correcting = true;
        setPosOriginal(h, nullptr, x, y, 0, 0, flags);
        correcting = false;
    }
}
HRESULT WINAPI DwmHook(HWND h, DWORD attribute, LPCVOID value, DWORD size) {
    // Position BEFORE uncloak, avoiding a left-edge flash during Start -> Search.
    if (attribute == DWMWA_CLOAK && size == sizeof(BOOL) && value && !*static_cast<const BOOL*>(value)) Correct(h);
    return dwmOriginal(h, attribute, value, size);
}
}

BOOL Wh_ModInit() {
    wchar_t build[24]{}; DWORD size = sizeof(build), revision = 0, revisionSize = sizeof(revision);
    if (RegGetValueW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion", L"CurrentBuildNumber", RRF_RT_REG_SZ, nullptr, build, &size) != ERROR_SUCCESS || wcscmp(build, L"26200") ||
        RegGetValueW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion", L"UBR", RRF_RT_REG_DWORD, nullptr, &revision, &revisionSize) != ERROR_SUCCESS || revision != 9711) return FALSE;
    return Wh_SetFunctionHook(reinterpret_cast<void*>(SetWindowPos), reinterpret_cast<void*>(SetPosHook), reinterpret_cast<void**>(&setPosOriginal)) &&
        Wh_SetFunctionHook(reinterpret_cast<void*>(DeferWindowPos), reinterpret_cast<void*>(DeferPosHook), reinterpret_cast<void**>(&deferPosOriginal)) &&
        Wh_SetFunctionHook(reinterpret_cast<void*>(DwmSetWindowAttribute), reinterpret_cast<void*>(DwmHook), reinterpret_cast<void**>(&dwmOriginal));
}
void Wh_ModAfterInit() {
    HWND h = nullptr;
    while ((h = FindWindowExW(nullptr, h, L"Windows.UI.Core.CoreWindow", nullptr))) if (IsSearch(h)) Correct(h);
}
void Wh_ModBeforeUninit() {
    unloading = true;
    auto oldDpi = SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    HWND h = nullptr;
    while ((h = FindWindowExW(nullptr, h, L"Windows.UI.Core.CoreWindow", nullptr))) {
        if (!IsSearch(h) || !GetPropW(h, hasOriginal)) continue;
        RECT r{};
        if (GetWindowRect(h, &r) && r.left == Read(h, appliedX) && r.top == Read(h, appliedY)) {
            correcting = true;
            setPosOriginal(h, nullptr, Read(h, nativeX), Read(h, nativeY), 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
            correcting = false;
        }
        for (auto key : {nativeX, nativeY, appliedX, appliedY, hasOriginal}) RemovePropW(h, key);
    }
    if (oldDpi) SetThreadDpiAwarenessContext(oldDpi);
}
void Wh_ModUninit() {}
