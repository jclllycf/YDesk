// Brings a hosted PowerToys app's window to the front when YDesk started or signalled it.
// A process that does not own the foreground is refused SetForegroundWindow, and the hosted apps are
// started/signalled from YDesk's background threads, so their windows opened behind the active window.
// This watches (bounded, 15 s) for a NEW visible top-level window of a PowerToys.* process and raises it once.
#pragma once
#include <windows.h>
#include <algorithm>
#include <set>
#include <thread>

namespace ydesk {
namespace foreground_detail {
inline bool IsPowerToysWindow(HWND hwnd) {
    DWORD pid = 0; GetWindowThreadProcessId(hwnd, &pid);
    if (!pid) return false;
    HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!process) return false;
    wchar_t path[MAX_PATH]{}; DWORD size = MAX_PATH;
    bool ok = QueryFullProcessImageNameW(process, 0, path, &size) != 0;
    CloseHandle(process);
    if (!ok) return false;
    std::wstring name = path; name = name.substr(name.find_last_of(L'\\') + 1);
    std::transform(name.begin(), name.end(), name.begin(), [](wchar_t c) { return static_cast<wchar_t>(towlower(c)); });
    return name.rfind(L"powertoys.", 0) == 0 && name != L"powertoys.alwaysontop.exe";
}
inline bool Candidate(HWND hwnd) {
    if (!IsWindowVisible(hwnd) || GetWindow(hwnd, GW_OWNER)) return false;
    LONG_PTR ex = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
    if (ex & (WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE)) return false;
    RECT r{}; GetWindowRect(hwnd, &r);
    if (r.right - r.left < 60 || r.bottom - r.top < 40) return false;
    return IsPowerToysWindow(hwnd);
}
inline std::set<HWND> Visible() {
    std::set<HWND> out;
    EnumWindows([](HWND h, LPARAM p) -> BOOL { if (Candidate(h)) reinterpret_cast<std::set<HWND>*>(p)->insert(h); return TRUE; }, reinterpret_cast<LPARAM>(&out));
    return out;
}
inline void Raise(HWND hwnd) {
    if (IsIconic(hwnd)) ShowWindow(hwnd, SW_RESTORE);
    HWND front = GetForegroundWindow();
    DWORD me = GetCurrentThreadId(), other = front ? GetWindowThreadProcessId(front, nullptr) : 0;
    bool attached = other && other != me && AttachThreadInput(me, other, TRUE);
    SetWindowPos(hwnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW);
    SetWindowPos(hwnd, HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW);
    BringWindowToTop(hwnd);
    SetForegroundWindow(hwnd);
    if (attached) AttachThreadInput(me, other, FALSE);
}
} // namespace foreground_detail

// Call right BEFORE starting/signalling the app. Returns at once; the watcher ends after the first raise or 15 s.
inline void RaiseNewPowerToysWindow() {
    auto before = foreground_detail::Visible();
    std::thread([before = std::move(before)] {
        for (int i = 0; i < 150; ++i) {
            Sleep(100);
            auto now = foreground_detail::Visible();
            for (HWND h : now) if (!before.count(h)) { Sleep(150); foreground_detail::Raise(h); return; }
        }
    }).detach();
}
} // namespace ydesk
