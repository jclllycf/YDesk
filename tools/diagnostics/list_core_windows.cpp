// Lists every top-level window of the shell hosts (class, title, rect, visible, cloaked, process), so
// panels can be placed without opening them (2026-11-07: Win+N's window, for moving it to the top).
#include <windows.h>
#include <dwmapi.h>
#include <psapi.h>
#include <cstdio>
#include <string>

int wmain() {
    SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    EnumWindows(
        [](HWND h, LPARAM) -> BOOL {
            DWORD pid = 0;
            GetWindowThreadProcessId(h, &pid);
            HANDLE p = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
            wchar_t path[MAX_PATH]{};
            DWORD n = MAX_PATH;
            if (p) {
                QueryFullProcessImageNameW(p, 0, path, &n);
                CloseHandle(p);
            }
            std::wstring exe = path;
            exe = exe.substr(exe.find_last_of(L'\\') + 1);
            if (exe != L"ShellExperienceHost.exe" && exe != L"ShellHost.exe" && exe != L"SearchHost.exe") return TRUE;
            wchar_t cls[96]{}, title[128]{};
            GetClassNameW(h, cls, 96);
            GetWindowTextW(h, title, 128);
            RECT r{};
            GetWindowRect(h, &r);
            DWORD cloaked = 0;
            DwmGetWindowAttribute(h, DWMWA_CLOAKED, &cloaked, sizeof(cloaked));
            wprintf(L"%ls  %ls '%ls'  [%ld,%ld %ldx%ld] visible %d cloaked %lu\n", exe.c_str(), cls, title, r.left, r.top, r.right - r.left,
                    r.bottom - r.top, IsWindowVisible(h), cloaked);
            return TRUE;
        },
        0);
    MONITORINFO mi{sizeof(mi)};
    GetMonitorInfoW(MonitorFromPoint({0, 0}, MONITOR_DEFAULTTOPRIMARY), &mi);
    wprintf(L"primary monitor [%ld,%ld %ldx%ld], work area [%ld,%ld %ldx%ld]\n", mi.rcMonitor.left, mi.rcMonitor.top, mi.rcMonitor.right - mi.rcMonitor.left,
            mi.rcMonitor.bottom - mi.rcMonitor.top, mi.rcWork.left, mi.rcWork.top, mi.rcWork.right - mi.rcWork.left, mi.rcWork.bottom - mi.rcWork.top);
    return 0;
}
