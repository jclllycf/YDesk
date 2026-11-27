// Reserves the status bar's top strip (an app bar) from a small helper process: `ydesk.exe --strip <pid>`.
//
// 2026-11-07: after an Explorer restart maximised windows covered the bar. Windows kept the bar's strip
// registered but never moved the work area when YDesk set its position, not from the UI thread and not
// from a thread of its own, while the same ABM_SETPOS on the same window from another process moved it at
// once. Cause: YDesk's tray bridge (tray_bridge.h) is the first Shell_TrayWnd, so app-bar requests reach
// Explorer through it; those made from inside YDesk's own process are lost on the way (with the bridge
// off, [statusbar] tray=0, the strip took at once). The dock reserves before the bridge exists, so it was
// not hit. The helper holds the strip as its own app bar: Windows' notices go on to the bar's window, it
// follows the bar's window rect, checks every 5 s that the work area starts below it, and quits with
// YDesk (or when the bar's window is gone). Explorer drops its app bar if it is killed.
#pragma once

#include "log.h"

#include <windows.h>
#include <shellapi.h>

#include <atomic>
#include <mutex>
#include <memory>
#include <string>
#include <thread>
#include <utility>

namespace ydesk {

inline constexpr wchar_t kMaximizeCoverProperty[] = L"YDesk.MaximizedCoversBars";
inline constexpr wchar_t kStripOwnerProperty[] = L"YDesk.StripOwner";
inline constexpr UINT kStripRefreshMessage = WM_APP + 4;

inline void RefreshStripReservation() {
    for (HWND strip = FindWindowW(L"YDeskStatusStrip", nullptr); strip;
         strip = FindWindowExW(nullptr, strip, L"YDeskStatusStrip", nullptr)) {
        if (HandleToULong(GetPropW(strip, kStripOwnerProperty)) != GetCurrentProcessId()) continue;
        PostMessageW(strip, kStripRefreshMessage, 0, 0);
        return;
    }
}

class StripReserver {
    friend struct StripReservationTest;
public:
    // Windows' app-bar notices (ABN_*) are posted on to `notify` as `message`.
    StripReserver(HWND notify, UINT message, UINT edge = ABE_TOP, bool ownThread = true) : m_notify(notify), m_message(message), m_edge(edge), m_ownThread(ownThread) {
        if (!ownThread) { Run(nullptr); return; }
        HANDLE ready = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        m_thread = std::thread([this, ready] { Run(ready); });
        WaitForSingleObject(ready, 5000);
        CloseHandle(ready);
    }
    ~StripReserver() {
        if (m_window) {
            if (m_ownThread) PostMessageW(m_window, WM_CLOSE, 0, 0);
            else SendMessageW(m_window, WM_CLOSE, 0, 0);
        }
        if (m_thread.joinable()) m_thread.join();
    }
    StripReserver(StripReserver const&) = delete;
    StripReserver& operator=(StripReserver const&) = delete;

    bool Registered() const { return m_registered; }
    bool Alive() const { return m_window && IsWindow(m_window); }
    HWND Window() const { return m_window; }
    void Notify(HWND to) { m_notify = to; }

    // Called on the helper's message thread. Keep the last requested geometry
    // so it can be reinstated when the selected application leaves the front.
    void Suspend(bool suspended) {
        if (std::exchange(m_suspended, suspended) == suspended) return;
        if (!suspended) { Set(false); return; }
        APPBARDATA abd{sizeof(abd)};
        abd.hWnd = m_window;
        if (m_registered) SHAppBarMessage(ABM_REMOVE, &abd);
        m_registered = false;
        m_set = {};
        m_misses = 0;
    }

    // The strip wanted (screen pixels, along the top edge). Cheap: only a change is passed on to Windows.
    void Reserve(RECT const& want) {
        {
            std::lock_guard lock(m_lock);
            if (EqualRect(&want, &m_want)) return;
            m_want = want;
        }
        if (m_window) PostMessageW(m_window, kSetMessage, 0, 0);
    }

private:
    static constexpr UINT kNoticeMessage = WM_APP + 1, kSetMessage = WM_APP + 2;
    static constexpr UINT_PTR kCheckTimer = 1;

    void Run(HANDLE ready) {
        SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
        WNDCLASSEXW wc{sizeof(wc)};
        wc.lpfnWndProc = &StripReserver::Proc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.lpszClassName = m_edge == ABE_TOP ? L"YDeskStatusStrip" : L"YDeskDockStrip";
        RegisterClassExW(&wc);
        m_window = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, wc.lpszClassName, L"YDesk status strip", WS_POPUP, 0, 0, 1, 1,
                                   nullptr, nullptr, wc.hInstance, this);
        if (m_window) {
            APPBARDATA abd{sizeof(abd)};
            abd.hWnd = m_window;
            abd.uCallbackMessage = kNoticeMessage;
            m_registered = SHAppBarMessage(ABM_NEW, &abd) != 0;
            SetTimer(m_window, kCheckTimer, 5000, nullptr);
        }
        if (ready) SetEvent(ready);
        if (!m_window || !m_ownThread) return;
        MSG msg;
        while (GetMessageW(&msg, nullptr, 0, 0) > 0) DispatchMessageW(&msg);
    }

    static LRESULT CALLBACK Proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
        if (msg == WM_NCCREATE) SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams));
        auto* self = reinterpret_cast<StripReserver*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        if (!self) return DefWindowProcW(hwnd, msg, wp, lp);
        static UINT const taskbarCreated = RegisterWindowMessageW(L"TaskbarCreated");
        if (msg == taskbarCreated) {
            self->m_registered=false; self->m_set={}; self->m_misses=0;
            PostMessageW(hwnd,kSetMessage,0,0); return 0;
        }
        switch (msg) {
            case kNoticeMessage:
                // (not re-setting here on ABN_POSCHANGED: the bar places itself and calls Reserve, which
                // passes on only a change, so the strip and Windows don't chase each other)
                if (wp == ABN_POSCHANGED) PostMessageW(hwnd, kSetMessage, 0, 0);
                if (HWND to = self->m_notify.load()) PostMessageW(to, self->m_message, wp, lp);
                return 0;
            case WM_DISPLAYCHANGE:
            case WM_SETTINGCHANGE:
                PostMessageW(hwnd, kSetMessage + 1, 0, 0);
                break;
            case kSetMessage + 1:
                self->Check();
                return 0;
            case kSetMessage:
                self->Set(false);
                return 0;
            case WM_TIMER:
                if (wp == kCheckTimer) self->Check();
                return 0;
            case WM_CLOSE: {
                APPBARDATA abd{sizeof(abd)};
                abd.hWnd = hwnd;
                if (self->m_registered) SHAppBarMessage(ABM_REMOVE, &abd);
                self->m_registered = false;
                DestroyWindow(hwnd);
                return 0;
            }
            case WM_DESTROY:
                if (self->m_ownThread) PostQuitMessage(0);
                return 0;
        }
        return DefWindowProcW(hwnd, msg, wp, lp);
    }

    void Set(bool again) {
        if (m_suspended) return;
        RECT want;
        {
            std::lock_guard lock(m_lock);
            want = m_want;
        }
        if (want.bottom <= want.top) return;
        APPBARDATA abd{sizeof(abd)};
        abd.hWnd = m_window;
        if (!m_registered) {
            // TaskbarCreated is also broadcast by our tray bridge to request
            // icons. Explorer may still hold this HWND's registration; NEW
            // then returns zero for the duplicate, so remove our own entry
            // before re-registering. Never remove any other appbar.
            SHAppBarMessage(ABM_REMOVE, &abd);
            abd.uCallbackMessage = kNoticeMessage;
            m_registered = SHAppBarMessage(ABM_NEW, &abd) != 0;
            if (!m_registered) return;
        }
        LONG height = want.bottom - want.top;
        abd.uEdge = m_edge;
        abd.rc = want;
        SHAppBarMessage(ABM_QUERYPOS, &abd);
        if (m_edge == ABE_TOP) abd.rc.bottom = abd.rc.top + height;
        else abd.rc.top = abd.rc.bottom - height;
        if (!again && EqualRect(&abd.rc, &m_set)) return;
        SHAppBarMessage(ABM_SETPOS, &abd);
        SetWindowPos(m_window, nullptr, abd.rc.left, abd.rc.top, abd.rc.right - abd.rc.left, height, SWP_NOACTIVATE | SWP_NOZORDER);
        m_set = abd.rc;
        if (!m_loggedSet) { Log(L"App bar edge %u: initial [%ld,%ld-%ld,%ld]",m_edge,m_set.left,m_set.top,m_set.right,m_set.bottom); m_loggedSet=true; }
        if (m_edge == ABE_BOTTOM) {
            if (HWND target = m_notify.load()) {
                SetPropW(target, L"YDesk.DockReserveBottom", reinterpret_cast<HANDLE>(static_cast<INT_PTR>(m_set.bottom)));
                PostMessageW(target,m_message,ABN_POSCHANGED,0);
            }
        }
        if (again) Log(L"Status bar: strip [%ld,%ld-%ld,%ld] set again", abd.rc.left, abd.rc.top, abd.rc.right, abd.rc.bottom);
    }

    // The work area of the strip's screen should start at or below the strip.
    void Check() {
        if (m_suspended) return;
        if (!m_registered) { Set(true); return; }
        if (m_set.bottom <= m_set.top) { Set(true); return; }
        RECT want;
        { std::lock_guard lock(m_lock); want = m_want; }
        // The initial query may precede native taskbar auto-hide. Query again
        // when our reserved strip is displaced; respect any other real appbar.
        // A simple work.top >= strip.bottom check incorrectly kept that old gap.
        if (m_edge == ABE_TOP ? m_set.top != want.top : m_set.bottom != want.bottom) Set(false);
        MONITORINFO mi{sizeof(mi)};
        POINT p{m_set.left + 1, m_set.top + 1};
        if (!GetMonitorInfoW(MonitorFromPoint(p, MONITOR_DEFAULTTOPRIMARY), &mi)) return;
        if (m_edge == ABE_TOP ? mi.rcWork.top >= m_set.bottom : mi.rcWork.bottom <= m_set.top) {
            m_misses = 0;
            return;
        }
        // Keep recovering after later display/Explorer transitions, with bounded
        // retries when Windows temporarily refuses the reservation.
        if (++m_misses > 6 && m_misses % 12 != 0) return;
        if (m_misses >= 3) {  // set again did not take: register again
            APPBARDATA abd{sizeof(abd)};
            abd.hWnd = m_window;
            SHAppBarMessage(ABM_REMOVE, &abd);
            m_registered = false;
        }
        Log(L"App bar edge %u: work area [%ld,%ld] lost its reservation", m_edge, mi.rcWork.top, mi.rcWork.bottom);
        Set(true);
    }

    std::atomic<HWND> m_notify;
    UINT m_message;
    UINT m_edge;
    bool m_ownThread;
    HWND m_window = nullptr;
    std::thread m_thread;
    std::mutex m_lock;
    RECT m_want{}, m_set{};
    std::atomic<bool> m_registered = false;
    int m_misses = 0;
    bool m_loggedSet = false;
    bool m_suspended = false;
};

// `ydesk.exe --strip <pid>`: holds the strip under the bar window of class `barClass` in process `pid`.
inline int RunStripHelper(DWORD parent, wchar_t const* barClass, UINT message) {
    HANDLE owner = OpenProcess(SYNCHRONIZE, FALSE, parent);
    if (!owner) return 1;
    // One message thread owns both appbars. Never hold a cross-thread mutex
    // while calling Explorer: synchronous shell broadcasts need that thread
    // to continue dispatching messages during appbar negotiation.
    StripReserver strip(nullptr, message, ABE_TOP, false);
    if (strip.Alive()) SetPropW(strip.Window(), kStripOwnerProperty, ULongToHandle(parent));
    std::unique_ptr<StripReserver> dockStrip;
    bool loggedTop = false;
    Log(L"Status bar: strip helper started (%ls)", strip.Registered() ? L"registered" : L"refused");
    int missing = 0;
    auto nextSample = GetTickCount64();
    while (WaitForSingleObject(owner, 0) == WAIT_TIMEOUT && strip.Alive()) {
        MsgWaitForMultipleObjectsEx(1, &owner, 500, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
        MSG pending{};
        while (PeekMessageW(&pending, nullptr, 0, 0, PM_REMOVE)) {
            if (pending.hwnd == strip.Window() && pending.message == kStripRefreshMessage) nextSample = 0;
            else DispatchMessageW(&pending);
        }
        if (GetTickCount64() < nextSample) continue;
        nextSample = GetTickCount64() + 500;
        HWND bar = nullptr;
        for (HWND h = FindWindowExW(nullptr, nullptr, barClass, nullptr); h; h = FindWindowExW(nullptr, h, barClass, nullptr)) {
            DWORD pid = 0;
            GetWindowThreadProcessId(h, &pid);
            if (pid == parent) bar = h;
        }
        if (!bar) {
            if (++missing > 10) break;  // (the bar was closed: 5 s)
            continue;
        }
        missing = 0;
        strip.Notify(bar);
        HWND dock = FindWindowW(L"YDeskDock", nullptr);
        DWORD dockPid = 0;
        if (dock) GetWindowThreadProcessId(dock, &dockPid);
        bool suspended = dockPid == parent && GetPropW(dock, kMaximizeCoverProperty);
        strip.Suspend(suspended);
        RECT r{};
        if (GetWindowRect(bar, &r) && r.bottom > r.top) {
            if (!loggedTop) { Log(L"Top strip request [%ld,%ld-%ld,%ld], target %p",r.left,r.top,r.right,r.bottom,bar); loggedTop=true; }
            strip.Reserve(r);
        }
        LONG height = dockPid == parent ? static_cast<LONG>(reinterpret_cast<INT_PTR>(GetPropW(dock, L"YDesk.DockReserveHeight"))) : 0;
        if (height > 0) {
            if (!dockStrip) dockStrip = std::make_unique<StripReserver>(dock, RegisterWindowMessageW(L"YDeskAppBar"), ABE_BOTTOM, false);
            dockStrip->Suspend(suspended);
            MONITORINFO mi{sizeof(mi)};
            if (GetMonitorInfoW(MonitorFromWindow(dock, MONITOR_DEFAULTTOPRIMARY), &mi)) {
                RECT bottom{mi.rcMonitor.left, mi.rcMonitor.bottom - height, mi.rcMonitor.right, mi.rcMonitor.bottom};
                dockStrip->Reserve(bottom);
            }
        } else dockStrip.reset();
    }
    CloseHandle(owner);
    return 0;  // (~StripReserver gives the strip back)
}

// The bar's side: starts the helper, and ends it with the bar.
class StripHelper {
public:
    StripHelper() {
        wchar_t exe[MAX_PATH]{};
        GetModuleFileNameW(nullptr, exe, MAX_PATH);
        std::wstring command = L"\"" + std::wstring(exe) + L"\" --strip " + std::to_wstring(GetCurrentProcessId());
        STARTUPINFOW si{sizeof(si)};
        if (CreateProcessW(exe, command.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &m_process)) {
            CloseHandle(m_process.hThread);
        } else {
            m_process = {};
            Log(L"Status bar: strip helper not started (%lu)", GetLastError());
        }
    }
    ~StripHelper() {
        if (!m_process.hProcess) return;
        // Its window closes on WM_CLOSE (giving the strip back); then it sees no bar and quits.
        for (HWND h = FindWindowExW(nullptr, nullptr, L"YDeskStatusStrip", nullptr); h; h = FindWindowExW(nullptr, h, L"YDeskStatusStrip", nullptr)) {
            DWORD pid = 0;
            GetWindowThreadProcessId(h, &pid);
            if (pid == m_process.dwProcessId) PostMessageW(h, WM_CLOSE, 0, 0);
        }
        if (WaitForSingleObject(m_process.hProcess, 1500) == WAIT_TIMEOUT) TerminateProcess(m_process.hProcess, 0);
        CloseHandle(m_process.hProcess);
    }
    StripHelper(StripHelper const&) = delete;
    StripHelper& operator=(StripHelper const&) = delete;
    bool Started() const { return m_process.hProcess != nullptr; }

private:
    PROCESS_INFORMATION m_process{};
};

}  // namespace ydesk
