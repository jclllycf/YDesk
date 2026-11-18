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
// Not reproduced: snapping live while the drag is still going on (that needs code inside the dragged program).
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
    struct Options { bool snap = true; bool slide = true; int distance = 25; };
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
        m_samples.push_back({GetTickCount64(), r.left, r.top});
        if (!m_locationHook) m_locationHook = SetWinEventHook(EVENT_OBJECT_LOCATIONCHANGE, EVENT_OBJECT_LOCATIONCHANGE, nullptr, &WindowArrangement::OnEvent, 0, 0, WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
    }
    void Track(HWND hwnd) {
        RECT r{}; GetWindowRect(hwnd, &r);
        m_samples.push_back({GetTickCount64(), r.left, r.top});
        if (m_samples.size() > 40) m_samples.erase(m_samples.begin(), m_samples.begin() + 20);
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
            if (t1 - last.t < 80) {
                for (auto it = m_samples.rbegin(); it != m_samples.rend(); ++it)
                    if (last.t - it->t >= 60 || std::next(it) == m_samples.rend()) {
                        double dt = (last.t - it->t) / 1000.0; if (dt > 0.01) { vx = (last.x - it->x) / dt; vy = (last.y - it->y) / dt; } break;
                    }
            }
        }
        double speed = std::hypot(vx, vy);
        if (speed < 150) vx = vy = 0;
        speed = std::hypot(vx, vy);
        double max = 4500; if (speed > max) { vx *= max / speed; vy *= max / speed; }
        POINT glide{static_cast<LONG>(vx * 0.18), static_cast<LONG>(vy * 0.18)};  // travel of a short glide
        RECT target = now; OffsetRect(&target, glide.x, glide.y);
        target = Settle(window, target, !noSnap && m_options.snap, m_options.distance);
        if (target.left == now.left && target.top == now.top) return;
        double distance = std::hypot(static_cast<double>(target.left - now.left), static_cast<double>(target.top - now.top));
        int duration = static_cast<int>(std::clamp(180.0 + distance * 0.35, 180.0, 520.0));
        if (m_anim.joinable()) m_anim.join();
        m_anim = std::thread([this, window, now, target, duration] { Animate(window, now, target, duration); });
    }
    // Where the window rests: kept inside the work area (title bar reachable), then snapped to edges within `distance`.
    static RECT Settle(HWND window, RECT want, bool snap, int distance) {
        HMONITOR monitor = MonitorFromRect(&want, MONITOR_DEFAULTTONEAREST);
        MONITORINFO mi{sizeof(mi)}; GetMonitorInfoW(monitor, &mi);
        RECT work = mi.rcWork;
        RECT vis = Visible(window), win{}; GetWindowRect(window, &win);
        int offL = vis.left - win.left, offT = vis.top - win.top, offR = win.right - vis.right, offB = win.bottom - vis.bottom;
        int w = win.right - win.left, h = win.bottom - win.top;
        // Visible rectangle at the wanted place.
        int vl = want.left + offL, vt = want.top + offT, vw = vis.right - vis.left, vh = vis.bottom - vis.top;
        // Keep the title bar inside the work area.
        vt = std::clamp<int>(vt, work.top, std::max<int>(work.top, work.bottom - 40));
        vl = std::clamp<int>(vl, work.left - vw + 120, work.right - 120);
        if (snap) {
            std::vector<int> xs, ys;  // candidate edge positions for the left/top (and right/bottom) of the visible rect
            auto addX = [&](int edge) { xs.push_back(edge); };
            addX(work.left); addX(work.right);
            addY(ys, work.top); addY(ys, work.bottom);
            struct Ctx { HWND self; std::vector<RECT> rects; } ctx{window, {}};
            EnumWindows([](HWND other, LPARAM p) -> BOOL {
                auto* c = reinterpret_cast<Ctx*>(p);
                if (other == c->self || !IsWindowVisible(other) || IsIconic(other)) return TRUE;
                LONG_PTR ex = GetWindowLongPtrW(other, GWL_EXSTYLE);
                if (ex & (WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE)) return TRUE;
                BOOL cloaked = FALSE; DwmGetWindowAttribute(other, DWMWA_CLOAKED, &cloaked, sizeof(cloaked)); if (cloaked) return TRUE;
                wchar_t cls[64]{}; GetClassNameW(other, cls, 64);
                if (!_wcsicmp(cls, L"Progman") || !_wcsicmp(cls, L"WorkerW") || !_wcsicmp(cls, L"Shell_TrayWnd") || !_wcsicmp(cls, L"YDeskDock") || !_wcsicmp(cls, L"YDeskStatusBar")) return TRUE;
                RECT r = Visible(other); if (r.right - r.left < 50 || r.bottom - r.top < 30) return TRUE;
                c->rects.push_back(r); return TRUE;
            }, reinterpret_cast<LPARAM>(&ctx));
            for (auto const& r : ctx.rects) { addX(r.left); addX(r.right); addY(ys, r.top); addY(ys, r.bottom); }
            auto bestShift = [&](int low, int size, std::vector<int> const& edges) {
                int best = 0, bestAbs = distance + 1;
                for (int edge : edges) {
                    for (int d : {edge - low, edge - (low + size)}) if (std::abs(d) <= distance && std::abs(d) < bestAbs) { best = d; bestAbs = std::abs(d); }
                }
                return best;
            };
            vl += bestShift(vl, vw, xs);
            vt += bestShift(vt, vh, ys);
        }
        RECT out{vl - offL, vt - offT, vl - offL + w, vt - offT + h};
        (void)offR; (void)offB;
        return out;
    }
    static void addY(std::vector<int>& v, int edge) { v.push_back(edge); }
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
    HWND m_window{}; RECT m_startRect{}; std::vector<Sample> m_samples;
    std::atomic<bool> m_cancel{false};
};
}  // namespace ydesk
