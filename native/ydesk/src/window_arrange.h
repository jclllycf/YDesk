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
    struct Options { bool snap = true; bool slide = true; int distance = 40; };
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
        m_window = hwnd; m_startRect = r;
        POINT cursor{}; GetCursorPos(&cursor); m_grab = {cursor.x - r.left, cursor.y - r.top}; m_startCursor = cursor;
        m_edges = m_options.snap ? CollectEdges(hwnd) : Edges{};
        m_samples.push_back({GetTickCount64(), r.left, r.top});
        if (!m_locationHook) m_locationHook = SetWinEventHook(EVENT_OBJECT_LOCATIONCHANGE, EVENT_OBJECT_LOCATIONCHANGE, nullptr, &WindowArrangement::OnEvent, 0, 0, WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
    }
    void Track(HWND hwnd) {
        if (m_adjusting) return;  // our own correction raises this event again
        RECT r{}; GetWindowRect(hwnd, &r);
        POINT cursor{}; GetCursorPos(&cursor);
        // Where the system's move loop puts the window: the grab point follows the cursor. The release speed is measured on
        // that raw position, so the magnet below does not distort it.
        RECT raw{cursor.x - m_grab.x, cursor.y - m_grab.y, cursor.x - m_grab.x + (r.right - r.left), cursor.y - m_grab.y + (r.bottom - r.top)};
        m_samples.push_back({GetTickCount64(), raw.left, raw.top});
        if (m_samples.size() > 40) m_samples.erase(m_samples.begin(), m_samples.begin() + 20);
        // Magnet: while a visible edge is within `distance` of a screen/window edge, the window is held exactly on it
        // (until the cursor has pulled it further than `distance` away, so it also peels off cleanly).
        if (!m_options.snap || (GetAsyncKeyState(VK_MENU) & 0x8000) || m_edges.xs.empty()) return;
        if (cursor.x == m_startCursor.x && cursor.y == m_startCursor.y) return;  // a keyboard move: the pointer did not move, so there is nothing to follow
        RECT want = Magnet(hwnd, raw);
        if (want.left != r.left || want.top != r.top) {
            m_adjusting = true;
            SetWindowPos(hwnd, nullptr, want.left, want.top, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOOWNERZORDER);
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
        struct Ctx { HWND self; Edges* e; } ctx{window, &e};
        EnumWindows([](HWND other, LPARAM p) -> BOOL {
            auto* c = reinterpret_cast<Ctx*>(p);
            if (other == c->self || !IsWindowVisible(other) || IsIconic(other)) return TRUE;
            LONG_PTR ex = GetWindowLongPtrW(other, GWL_EXSTYLE);
            if (ex & (WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE)) return TRUE;
            BOOL cloaked = FALSE; DwmGetWindowAttribute(other, DWMWA_CLOAKED, &cloaked, sizeof(cloaked)); if (cloaked) return TRUE;
            wchar_t cls[64]{}; GetClassNameW(other, cls, 64);
            if (!_wcsicmp(cls, L"Progman") || !_wcsicmp(cls, L"WorkerW") || !_wcsicmp(cls, L"Shell_TrayWnd") || !_wcsicmp(cls, L"YDeskDock") || !_wcsicmp(cls, L"YDeskStatusBar")) return TRUE;
            RECT r = Visible(other); if (r.right - r.left < 50 || r.bottom - r.top < 30) return TRUE;
            c->e->xs.push_back(r.left); c->e->xs.push_back(r.right); c->e->ys.push_back(r.top); c->e->ys.push_back(r.bottom);
            return TRUE;
        }, reinterpret_cast<LPARAM>(&ctx));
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
    void RemoveLocationHook() { if (m_locationHook) { UnhookWinEvent(m_locationHook); m_locationHook = nullptr; } }
    void End(HWND hwnd) {
        RemoveLocationHook();
        if (hwnd != m_window) return;
        HWND window = m_window; m_window = nullptr;
        RECT now{}; GetWindowRect(window, &now);
        if (now.right - now.left != m_startRect.right - m_startRect.left || now.bottom - now.top != m_startRect.bottom - m_startRect.top) return;  // a resize, not a move
        if (IsZoomed(window)) return;
        bool noSnap = (GetAsyncKeyState(VK_MENU) & 0x8000) != 0;
        // Release velocity (pixels per second) from the last ~90 ms of the drag.
        double vx = 0, vy = 0; ULONGLONG t1 = GetTickCount64();
        if (m_options.slide && m_samples.size() >= 2) {
            auto last = m_samples.back();
            if (t1 - last.t < 120) {
                for (auto it = m_samples.rbegin(); it != m_samples.rend(); ++it)
                    if (last.t - it->t >= 70 || std::next(it) == m_samples.rend()) {
                        double dt = (last.t - it->t) / 1000.0; if (dt > 0.01) { vx = (last.x - it->x) / dt; vy = (last.y - it->y) / dt; } break;
                    }
            }
        }
        double speed = std::hypot(vx, vy);
        if (speed < 100) vx = vy = 0;
        speed = std::hypot(vx, vy);
        double max = 7000; if (speed > max) { vx *= max / speed; vy *= max / speed; }
        const double travel = 0.55;  // seconds of release speed that the window still travels (the glide)
        POINT glide{static_cast<LONG>(vx * travel), static_cast<LONG>(vy * travel)};
        RECT target = now; OffsetRect(&target, glide.x, glide.y);
        target = Clamp(window, target);
        if (!noSnap && m_options.snap && !m_edges.xs.empty()) target = Magnet(window, target);
        if (target.left == now.left && target.top == now.top) return;
        double distance = std::hypot(static_cast<double>(target.left - now.left), static_cast<double>(target.top - now.top));
        int duration = static_cast<int>(std::clamp(260.0 + distance * 0.7, 260.0, 950.0));
        if (m_anim.joinable()) m_anim.join();
        m_anim = std::thread([this, window, now, target, duration] { Animate(window, now, target, duration); });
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
    HWINEVENTHOOK m_startHook{}, m_locationHook{};
    HWND m_window{}; RECT m_startRect{}; std::vector<Sample> m_samples; POINT m_grab{}, m_startCursor{}; Edges m_edges; bool m_adjusting = false;
    std::atomic<bool> m_cancel{false};
};
}  // namespace ydesk
