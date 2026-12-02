// Brings a hosted PowerToys app's window to the front when YDesk started or signalled it.
// A process that does not own the foreground is refused SetForegroundWindow, and the hosted apps are
// started/signalled from YDesk's background threads, so their windows opened behind the active window.
// This watches (bounded, 15 s) for a NEW visible top-level window of a PowerToys.* process and raises it once.
#pragma once
#include <windows.h>
#include <algorithm>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <thread>

namespace ydesk {
namespace foreground_detail {
// A process's executable name is stable while it is alive. Keep the identity
// for this short-lived watcher; window ownership and eligibility can change on every poll.
class ProcessNames {
    using Handle = std::unique_ptr<void, decltype(&CloseHandle)>;
    struct Entry { Handle process; bool powerToys; };
    std::map<DWORD, Entry> m_names;
public:
    bool PowerToysWindow(HWND hwnd) {
        DWORD pid = 0; GetWindowThreadProcessId(hwnd, &pid);
        if (!pid) return false;
        auto previous = m_names.find(pid);
        if (previous != m_names.end()) {
            if (WaitForSingleObject(previous->second.process.get(), 0) == WAIT_TIMEOUT) return previous->second.powerToys;
            m_names.erase(previous);
        }
        Handle process(OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | SYNCHRONIZE, FALSE, pid), CloseHandle);
        bool canWait = bool(process);
        if (!canWait) process.reset(OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid));
        wchar_t path[MAX_PATH]{};
        DWORD size = MAX_PATH;
        if (!process || !QueryFullProcessImageNameW(process.get(), 0, path, &size)) return false;
        wchar_t const* leaf = wcsrchr(path, L'\\');
        wchar_t const* name = leaf ? leaf + 1 : path;
        bool matches = !_wcsnicmp(name, L"PowerToys.", 10) && _wcsicmp(name, L"PowerToys.AlwaysOnTop.exe") != 0;
        if (canWait) m_names.emplace(pid, Entry{std::move(process), matches});
        return matches;
    }
};
inline bool Candidate(HWND hwnd, ProcessNames& names) {
    if (!IsWindowVisible(hwnd) || GetWindow(hwnd, GW_OWNER)) return false;
    LONG_PTR ex = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
    if (ex & (WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE)) return false;
    RECT r{}; GetWindowRect(hwnd, &r);
    if (r.right - r.left < 60 || r.bottom - r.top < 40) return false;
    return names.PowerToysWindow(hwnd);
}
inline std::set<HWND> Visible(ProcessNames& names) {
    struct Scan { ProcessNames& names; std::set<HWND> windows; } scan{names, {}};
    EnumWindows([](HWND h, LPARAM p) -> BOOL {
        auto& scan = *reinterpret_cast<Scan*>(p);
        if (Candidate(h, scan.names)) scan.windows.insert(h);
        return TRUE;
    }, reinterpret_cast<LPARAM>(&scan));
    return std::move(scan.windows);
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
    foreground_detail::ProcessNames names;
    auto before = foreground_detail::Visible(names);
    std::thread([before = std::move(before), names = std::move(names)]() mutable {
        for (int i = 0; i < 150; ++i) {
            Sleep(100);
            auto now = foreground_detail::Visible(names);
            for (HWND h : now) if (!before.count(h)) { Sleep(150); foreground_detail::Raise(h); return; }
        }
    }).detach();
}
} // namespace ydesk
