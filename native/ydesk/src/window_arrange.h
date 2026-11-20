// Window arrangement, out of process (YDesk's own behaviour, written from the described behaviour of
// "Slick Window Arrangement": windows that are dragged keep gliding a little after release and settle snapped to
// the edges of the screen's work area and of other windows). A WinEvent hook sees every move/size loop, so no
// code runs inside other programs:
//  - while a window is being dragged its position is sampled (the location hook is only installed for the duration
//    of a drag);
//  - on release, if the size did not change (a move, not a resize) and the window is a normal restored window,
//    the resting place is computed (a short glide from the release speed, then snapped when within `distance`
//    pixels of an edge) and the window is moved there with an eased animation, one step per compositor frame;
//  - holding Alt at release turns snapping off for that drag; any other move of the window (the user grabbing it
//    again, the app moving itself) stops the animation at once.
// While dragging, a visible edge within `distance` of a screen/window edge is held on it (a magnet), set from outside
// right after each move step; the in-process version of this lives in the shell adapter (native/inject).
// Elevated windows cannot be moved by YDesk and are left alone.
#pragma once
#include <windows.h>
#include <dwmapi.h>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <functional>
#include <thread>
#include <vector>

namespace ydesk {
class WindowArrangement {
public:
    struct Options { bool snap = true; bool slide = true; int distance = 25; int slowdown = 20; int resist = 0; };
    static WindowArrangement& Instance() { static WindowArrangement w; return w; }
    void Start(std::function<Options()> read) {
        m_read = std::move(read);
        if (m_thread.joinable()) return;
        m_thread = std::thread([this] {
            m_tid = GetCurrentThreadId();
            MSG msg; PeekMessageW(&msg, nullptr, WM_USER, WM_USER, PM_NOREMOVE);
            m_startHook = SetWinEventHook(EVENT_SYSTEM_MOVESIZESTART, EVENT_SYSTEM_MOVESIZEEND, nullptr, &WindowArrangement::OnEvent, 0, 0, WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
            while (GetMessageW(&msg, nullptr, 0, 0) > 0) { TranslateMessage(&msg); DispatchMessageW(&msg); }
            RemoveLocationHook();
            if (m_startHook) UnhookWinEvent(m_startHook);
            m_startHook = nullptr;
        });
    }
    void Stop() {
        m_cancel = true;
        if (m_thread.joinable()) { PostThreadMessageW(m_tid, WM_QUIT, 0, 0); m_thread.join(); }
        if (m_anim.joinable()) m_anim.join();
        m_cancel = false;
    }

private:
    struct Sample { ULONGLONG t; int x, y; };
    static void CALLBACK OnEvent(HWINEVENTHOOK, DWORD event, HWND hwnd, LONG idObject, LONG, DWORD, DWORD) {
        auto& self = Instance();
        if (idObject != OBJID_WINDOW || !hwnd) return;
        if (event == EVENT_SYSTEM_MOVESIZESTART) self.Begin(hwnd);
        else if (event == EVENT_SYSTEM_MOVESIZEEND) self.End(hwnd);
        else if (event == EVENT_OBJECT_LOCATIONCHANGE && hwnd == self.m_window) self.Track(hwnd);
    }
    static bool Eligible(HWND hwnd) {
        if (!IsWindow(hwnd) || !IsWindowVisible(hwnd) || IsIconic(hwnd) || IsZoomed(hwnd)) return false;
        LONG_PTR ex = GetWindowLongPtrW(hwnd, GWL_EXSTYLE), style = GetWindowLongPtrW(hwnd, GWL_STYLE);
        if ((ex & (WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE)) || !(style & WS_CAPTION)) return false;
        wchar_t cls[64]{}; GetClassNameW(hwnd, cls, 64);
        if (!_wcsicmp(cls, L"Progman") || !_wcsicmp(cls, L"WorkerW") || !_wcsicmp(cls, L"Shell_TrayWnd") || !_wcsicmp(cls, L"YDeskDock")) return false;
        return true;
    }
    static RECT Visible(HWND hwnd) {  // without the invisible resize borders
        RECT r{};
        if (FAILED(DwmGetWindowAttribute(hwnd, DWMWA_EXTENDED_FRAME_BOUNDS, &r, sizeof(r)))) GetWindowRect(hwnd, &r);
        return r;
    }
    void Begin(HWND hwnd) {
        m_cancel = true; if (m_anim.joinable()) m_anim.join(); m_cancel = false;  // grabbing a gliding window stops it
        m_window = nullptr; m_samples.clear();
        if (!Eligible(hwnd)) return;
        m_options = m_read ? m_read() : Options{};
        if (!m_options.snap && !m_options.slide) return;
        RECT r{}; GetWindowRect(hwnd, &r);
        m_window = hwnd; m_startRect = r; m_startVisible = Visible(hwnd);
        {  // (read once: during the drag nothing is asked of DWM or the monitors, so each event costs almost nothing)
            RECT win{}; GetWindowRect(hwnd, &win);
            m_offL = m_startVisible.left - win.left; m_offT = m_startVisible.top - win.top;
            m_vw = m_startVisible.right - m_startVisible.left; m_vh = m_startVisible.bottom - m_startVisible.top;
            m_dpi = GetDpiForWindow(hwnd) / 96.0;
            m_screens.clear();
            EnumDisplayMonitors(nullptr, nullptr, [](HMONITOR m, HDC, LPRECT, LPARAM p) -> BOOL {
                MONITORINFO mi{sizeof(mi)}; if (GetMonitorInfoW(m, &mi)) reinterpret_cast<std::vector<MONITORINFO>*>(p)->push_back(mi); return TRUE; }, reinterpret_cast<LPARAM>(&m_screens));
        }
        POINT cursor{}; GetCursorPos(&cursor); m_grab = {cursor.x - r.left, cursor.y - r.top}; m_startCursor = cursor;
        m_edges = m_options.snap ? CollectEdges(hwnd) : Edges{};
        m_samples.push_back({GetTickCount64(), r.left, r.top});
        // The drag is only watched (the position is noted a few times a second); the window is never corrected
        // during it, so the system moves it smoothly. The release does the rest (glide, edge catch).
        // No hook on the window at all (an event per move step costs the dragged program time): the pointer is read on a
        // 16 ms timer of this thread, which is all the release speed needs.
        if (!m_timer) m_timer = SetTimer(nullptr, 0, 16, &WindowArrangement::OnTimer);
    }
    // While dragging: note the position (for the release speed) and, at the outer edges of the screen, a resistance: the
    // window is held on the edge of the work area (the bottom of the status bar is the top edge) until the pointer has pulled
    // it `resist` pixels past it, and only then comes away to the outside. Away from the edges nothing is touched.
    void Track(HWND hwnd) {
        if (m_adjusting) return;
        RECT r{}; GetWindowRect(hwnd, &r);
        POINT cursor{}; GetCursorPos(&cursor);
        RECT raw{cursor.x - m_grab.x, cursor.y - m_grab.y, cursor.x - m_grab.x + (r.right - r.left), cursor.y - m_grab.y + (r.bottom - r.top)};
        m_samples.push_back({GetTickCount64(), raw.left, raw.top});  // (the raw position: where the pointer takes it, not where we hold it)
        if (m_samples.size() > 12) m_samples.erase(m_samples.begin(), m_samples.begin() + 6);
        if (!m_options.snap || m_options.resist <= 0 || (GetAsyncKeyState(VK_MENU) & 0x8000)) return;
        if (cursor.x == m_startCursor.x && cursor.y == m_startCursor.y) return;  // a keyboard move
        int offL = m_offL, offT = m_offT, vw = m_vw, vh = m_vh;
        int vl = raw.left + offL, vt = raw.top + offT;
        int limit = static_cast<int>(m_options.resist * m_dpi);
        // The screen the pointer is on (from the list read at the start) and whether another screen lies beyond an edge.
        MONITORINFO const* mi = nullptr;
        for (auto const& m : m_screens) if (cursor.x >= m.rcMonitor.left && cursor.x < m.rcMonitor.right && cursor.y >= m.rcMonitor.top && cursor.y < m.rcMonitor.bottom) mi = &m;
        if (!mi) return;
        auto outer = [&](int x, int y) { for (auto const& m : m_screens) if (x >= m.rcMonitor.left && x < m.rcMonitor.right && y >= m.rcMonitor.top && y < m.rcMonitor.bottom) return false; return true; };
        RECT work = mi->rcWork; int midY = cursor.y, midX = cursor.x;
        if (vl > work.left + limit && vl + vw < work.right - limit && vt > work.top + limit && vt + vh < work.bottom - limit) return;  // far from every edge: nothing to do
        RECT startVis = m_startVisible;
        if (vl < work.left && work.left - vl <= limit && startVis.left >= work.left && outer(mi->rcMonitor.left - 4, midY)) vl = work.left;
        else if (vl + vw > work.right && vl + vw - work.right <= limit && startVis.right <= work.right && outer(mi->rcMonitor.right + 4, midY)) vl = work.right - vw;
        if (vt < work.top && work.top - vt <= limit && startVis.top >= work.top) vt = work.top;
        else if (vt + vh > work.bottom && vt + vh - work.bottom <= limit && startVis.bottom <= work.bottom && outer(midX, mi->rcMonitor.bottom + 4)) vt = work.bottom - vh;
        int wantL = vl - offL, wantT = vt - offT;
        if (wantL != r.left || wantT != r.top) {
            m_adjusting = true;
            SetWindowPos(hwnd, nullptr, wantL, wantT, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOOWNERZORDER);
            m_adjusting = false;
        }
    }
    struct Edges { std::vector<int> xs, ys; };
    // Edges a dragged window can stick to: every monitor's work area and the visible edges of the other windows.
    static Edges CollectEdges(HWND window) {
        Edges e;
        EnumDisplayMonitors(nullptr, nullptr, [](HMONITOR m, HDC, LPRECT, LPARAM p) -> BOOL {
            auto* e = reinterpret_cast<Edges*>(p); MONITORINFO mi{sizeof(mi)};
            if (GetMonitorInfoW(m, &mi)) { e->xs.push_back(mi.rcWork.left); e->xs.push_back(mi.rcWork.right); e->ys.push_back(mi.rcWork.top); e->ys.push_back(mi.rcWork.bottom); }
            return TRUE;
        }, reinterpret_cast<LPARAM>(&e));
        (void)window;  // only the edges of the screen's work area; other windows are not snapped to
        return e;
    }
    // `want` (a window rectangle) moved so that its visible edges sit on the nearest cached edges within `distance`.
    RECT Magnet(HWND window, RECT want) const {
        RECT vis = Visible(window), win{}; GetWindowRect(window, &win);
        int offL = vis.left - win.left, offT = vis.top - win.top, vw = vis.right - vis.left, vh = vis.bottom - vis.top;
        int vl = want.left + offL, vt = want.top + offT;
        auto best = [&](int low, int size, std::vector<int> const& edges) {
            int bestShift = 0, bestAbs = m_options.distance + 1;
            for (int edge : edges) for (int d : {edge - low, edge - (low + size)}) if (std::abs(d) <= m_options.distance && std::abs(d) < bestAbs) { bestShift = d; bestAbs = std::abs(d); }
            return bestShift;
        };
        vl += best(vl, vw, m_edges.xs); vt += best(vt, vh, m_edges.ys);
        return RECT{vl - offL, vt - offT, vl - offL + (win.right - win.left), vt - offT + (win.bottom - win.top)};
    }
    static void CALLBACK OnTimer(HWND, UINT, UINT_PTR, DWORD) { auto& self = Instance(); if (self.m_window) self.Track(self.m_window); }
    void RemoveLocationHook() { if (m_timer) { KillTimer(nullptr, m_timer); m_timer = 0; } }
    // Released: a short throw, as the Windhawk mod "Slick Window Arrangement" does it (reference: its settings and
    // physics, written here from that description): the release velocity is read from the last samples, the window
    // keeps moving with that velocity, losing `slowdown` % of it every 15.6 ms (so it stops after about 0.1 s of
    // travel), and an edge of the work area within `distance` catches it: it is held on the edge and stops on that axis.
    void End(HWND hwnd) {
        RemoveLocationHook();
        if (hwnd != m_window) return;
        HWND window = m_window; m_window = nullptr;
        RECT now{}; GetWindowRect(window, &now);
        if (now.right - now.left != m_startRect.right - m_startRect.left || now.bottom - now.top != m_startRect.bottom - m_startRect.top) return;  // a resize, not a move
        if (IsZoomed(window)) return;
        bool noSnap = (GetAsyncKeyState(VK_MENU) & 0x8000) != 0;
        double vx = 0, vy = 0;
        ULONGLONG t1 = GetTickCount64();
        if (m_options.slide && m_samples.size() >= 2 && t1 - m_samples.back().t < 100) {
            auto const& last = m_samples.back();
            auto const& prev = m_samples.size() >= 3 ? m_samples[m_samples.size() - 3] : m_samples[m_samples.size() - 2];
            double dt = static_cast<double>(last.t - prev.t);
            if (dt >= 1) { vx = 1000.0 * (last.x - prev.x) / dt; vy = 1000.0 * (last.y - prev.y) / dt; }
        }
        bool snap = !noSnap && m_options.snap && !m_edges.xs.empty();
        if (m_anim.joinable()) m_anim.join();
        double slowdown = std::clamp(m_options.slowdown, 1, 99);
        m_anim = std::thread([this, window, now, vx, vy, snap, slowdown] { Glide(window, now, vx, vy, snap, slowdown); });
    }
    void Glide(HWND window, RECT from, double vx, double vy, bool snap, double slowdown) {
        timeBeginPeriod(1);
        double x = from.left, y = from.top, friction = (100.0 - slowdown) / 100.0;
        int width = from.right - from.left;
        (void)width;
        ULONGLONG last = GetTickCount64(), began = last;
        RECT placed = from;
        bool settleOnly = std::hypot(vx, vy) < 60;  // no throw: only a short settle onto a near edge
        for (int frame = 0; frame < 60; ++frame) {
            if (m_cancel || !IsWindow(window)) break;
            ULONGLONG nowTick = GetTickCount64();
            double dt = std::clamp((nowTick - last) / 1000.0, 0.004, 0.05); last = nowTick;
            if (!settleOnly) {
                x += vx * dt; y += vy * dt;
                double decay = std::pow(friction, dt / 0.0156);  // per 15.6 ms frame, whatever the real frame time
                vx *= decay; vy *= decay;
            }
            RECT want{static_cast<LONG>(std::lround(x)), static_cast<LONG>(std::lround(y)), 0, 0};
            want.right = want.left + (from.right - from.left); want.bottom = want.top + (from.bottom - from.top);
            want = Clamp(window, want);
            if (snap) {
                RECT caught = Magnet(window, want);
                if (caught.left != want.left) { want.left = caught.left; want.right = caught.right; x = caught.left; vx = 0; }
                if (caught.top != want.top) { want.top = caught.top; want.bottom = caught.bottom; y = caught.top; vy = 0; }
            }
            RECT cur{}; GetWindowRect(window, &cur);
            if (cur.left != placed.left || cur.top != placed.top) { if (frame > 0) break; }  // something else moved it
            if (want.left != cur.left || want.top != cur.top) {
                if (!SetWindowPos(window, nullptr, want.left, want.top, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOOWNERZORDER)) break;  // elevated or gone
                placed = want;
            } else placed = cur;
            if (settleOnly ? (placed.left == want.left && placed.top == want.top) : (std::hypot(vx, vy) < 25)) break;
            if (nowTick - began > 900) break;
            DwmFlush();
        }
        timeEndPeriod(1);
    }
    // The title bar must stay reachable: keep the window inside its monitor's work area (at least a strip of it).
    static RECT Clamp(HWND window, RECT want) {
        HMONITOR monitor = MonitorFromRect(&want, MONITOR_DEFAULTTONEAREST);
        MONITORINFO mi{sizeof(mi)}; GetMonitorInfoW(monitor, &mi);
        RECT work = mi.rcWork, vis = Visible(window), win{}; GetWindowRect(window, &win);
        int offL = vis.left - win.left, offT = vis.top - win.top, vw = vis.right - vis.left;
        int vl = want.left + offL, vt = want.top + offT;
        vt = std::clamp<int>(vt, work.top, std::max<int>(work.top, work.bottom - 40));
        vl = std::clamp<int>(vl, work.left - vw + 120, work.right - 120);
        return RECT{vl - offL, vt - offT, vl - offL + (win.right - win.left), vt - offT + (win.bottom - win.top)};
    }
    void Animate(HWND window, RECT from, RECT to, int durationMs) {
        timeBeginPeriod(1);
        ULONGLONG start = GetTickCount64(); RECT last = from;
        for (;;) {
            if (m_cancel || !IsWindow(window)) break;
            double t = std::min(1.0, (GetTickCount64() - start) / static_cast<double>(durationMs));
            double e = 1.0 - std::pow(1.0 - t, 3.0);  // ease out
            int x = from.left + static_cast<int>(std::lround((to.left - from.left) * e)), y = from.top + static_cast<int>(std::lround((to.top - from.top) * e));
            RECT cur{}; GetWindowRect(window, &cur);
            if (cur.left != last.left || cur.top != last.top) break;  // something else moved it: stop
            if (!SetWindowPos(window, nullptr, x, y, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOOWNERZORDER)) break;  // elevated or gone
            last = {x, y, x + (cur.right - cur.left), y + (cur.bottom - cur.top)};
            if (t >= 1.0) break;
            DwmFlush();
        }
        timeEndPeriod(1);
    }
    std::function<Options()> m_read; Options m_options;
    std::thread m_thread, m_anim; DWORD m_tid{};
    HWINEVENTHOOK m_startHook{}; UINT_PTR m_timer{};
    HWND m_window{}; RECT m_startRect{}, m_startVisible{}; int m_offL = 0, m_offT = 0, m_vw = 0, m_vh = 0; double m_dpi = 1; std::vector<MONITORINFO> m_screens; std::vector<Sample> m_samples; POINT m_grab{}, m_startCursor{}; Edges m_edges; bool m_adjusting = false;
    std::atomic<bool> m_cancel{false};
};
}  // namespace ydesk
