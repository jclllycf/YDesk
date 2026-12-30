#pragma once

#include <windows.h>
#include <dwmapi.h>

namespace ydesk {

// Track the actual covering window. The foreground may briefly be null, an
// input/volume popup, or a shell island while the game is still on screen.
class FullscreenGuard {
public:
    static bool Covers(RECT r, RECT screen, LONG_PTR style, LONG_PTR ex) {
        if ((style & WS_CAPTION) == WS_CAPTION || (style & WS_CHILD) ||
            (ex & (WS_EX_TRANSPARENT | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW))) return false;
        // A full-screen game can itself be topmost. Ignore layered capture
        // overlays without an app button, not all topmost windows.
        if ((ex & WS_EX_TOPMOST) && (ex & WS_EX_LAYERED) && !(ex & WS_EX_APPWINDOW)) return false;
        constexpr int edge = 2;
        return r.left <= screen.left + edge && r.top <= screen.top + edge &&
               r.right >= screen.right - edge && r.bottom >= screen.bottom - edge;
    }

    bool Hidden(HWND front, HMONITOR monitor, bool shell, bool desktop) {
        DWORD pid = 0;
        DWORD tid = front ? GetWindowThreadProcessId(front, &pid) : 0;
        bool visible = tid && IsWindowVisible(front) && !IsIconic(front);
        bool local = visible && MonitorFromWindow(front, MONITOR_DEFAULTTONULL) == monitor;
        LONG_PTR ex = local ? GetWindowLongPtrW(front, GWL_EXSTYLE) : 0;
        LONG_PTR style = local ? GetWindowLongPtrW(front, GWL_STYLE) : 0;
        bool same = front == m_window && pid == m_pid && tid == m_tid;
        bool full = local && !shell && !desktop && pid != GetCurrentProcessId() && CoversMonitor(front, monitor, style, ex);
        bool overlay = !local || shell || pid == GetCurrentProcessId() ||
            (ex & (WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_TRANSPARENT)) ||
            ((ex & WS_EX_TOPMOST) && (style & WS_CAPTION) != WS_CAPTION) ||
            (m_window && !same && GetAncestor(front, GA_ROOTOWNER) == m_window);
        bool keep = !full && !same && !desktop && overlay && OwnerStillCovers(monitor);
        return Update(front, pid, tid, full, keep, GetTickCount64());
    }

    bool Pending() const { return m_exitDue != 0; }

private:
    friend struct FullscreenGuardTest;
    static bool CoversMonitor(HWND window, HMONITOR monitor, LONG_PTR style, LONG_PTR ex) {
        MONITORINFO info{sizeof(info)};
        RECT r{};
        if (!GetMonitorInfoW(monitor, &info) || !GetWindowRect(window, &r) ||
            !Covers(r, info.rcMonitor, style, ex)) return false;
        DWORD cloaked = 0;
        return FAILED(DwmGetWindowAttribute(window, DWMWA_CLOAKED, &cloaked, sizeof(cloaked))) || !cloaked;
    }

    bool OwnerStillCovers(HMONITOR monitor) const {
        DWORD pid = 0;
        return m_window && GetWindowThreadProcessId(m_window, &pid) == m_tid && pid == m_pid &&
               IsWindowVisible(m_window) && !IsIconic(m_window) &&
               MonitorFromWindow(m_window, MONITOR_DEFAULTTONULL) == monitor &&
               CoversMonitor(m_window, monitor, GetWindowLongPtrW(m_window, GWL_STYLE), GetWindowLongPtrW(m_window, GWL_EXSTYLE));
    }

    bool Update(HWND front, DWORD pid, DWORD tid, bool full, bool keep, ULONGLONG now) {
        if (full) {
            m_window = front;
            m_pid = pid;
            m_tid = tid;
        }
        if (full || keep) {
            m_exitDue = 0;
            return true;
        }
        if (!m_window) return false;
        // A resolution switch, foreground handoff or minimize can deliver
        // several contradictory events. Never extend the deadline on polling.
        if (!m_exitDue) m_exitDue = now + 200;
        if (now < m_exitDue) return true;
        m_window = nullptr;
        m_exitDue = 0;
        return false;
    }

    HWND m_window = nullptr;
    DWORD m_pid = 0, m_tid = 0;
    ULONGLONG m_exitDue = 0;
};

}  // namespace ydesk
