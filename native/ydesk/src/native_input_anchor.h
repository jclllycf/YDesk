// Keep Windows' input switcher (and all TSF/profile/key-release behavior),
// anchored below YDesk's input indicator. No keyboard hook or input replacement.
#pragma once
#include <windows.h>
#include <algorithm>
#include <map>

namespace ydesk {
inline POINT InputSwitcherPosition(RECT work, RECT current, LONG right, LONG top) {
    const LONG w = current.right - current.left, h = current.bottom - current.top;
    return {std::clamp(right - w, work.left, std::max(work.left, work.right - w)),
            std::clamp(top, work.top, std::max(work.top, work.bottom - h))};
}
class NativeInputAnchor {
public:
    explicit NativeInputAnchor(HWND bar) : m_bar(bar) {
        s_self = this;
        m_events = SetWinEventHook(EVENT_OBJECT_SHOW, EVENT_OBJECT_LOCATIONCHANGE, nullptr, Event, 0, 0,
                                  WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
    }
    ~NativeInputAnchor() {
        if (m_events) UnhookWinEvent(m_events);
        s_self = nullptr;
        for (auto const& [h, saved] : m_saved) {
            RECT now{};
            if (IsSwitcher(h) && GetWindowRect(h, &now) && EqualRect(&now, &saved.applied))
                SetWindowPos(h, nullptr, saved.before.left, saved.before.top, 0, 0,
                             SWP_NOACTIVATE | SWP_NOZORDER | SWP_NOSIZE | SWP_ASYNCWINDOWPOS);
        }
    }
private:
    struct Saved { RECT before, applied; };
    static bool IsSwitcher(HWND h) {
        wchar_t cls[80]{};
        return GetClassNameW(h, cls, 80) && !wcscmp(cls, L"Shell_InputSwitchTopLevelWindow");
    }
    static void CALLBACK Event(HWINEVENTHOOK, DWORD event, HWND h, LONG object, LONG child, DWORD, DWORD) {
        if (s_self && object == OBJID_WINDOW && child == CHILDID_SELF &&
            (event == EVENT_OBJECT_SHOW || event == EVENT_OBJECT_LOCATIONCHANGE) && IsSwitcher(h)) s_self->Place(h);
    }
    void Place(HWND h) {
        if (!IsWindowVisible(h) || !IsWindowVisible(m_bar)) return;
        RECT r{}, bar{};
        if (!GetWindowRect(h, &r) || !GetWindowRect(m_bar, &bar) || r.right <= r.left || r.bottom <= r.top) return;
        HMONITOR monitor = MonitorFromWindow(h, MONITOR_DEFAULTTONEAREST);
        MONITORINFO mi{sizeof(mi)};
        if (!GetMonitorInfoW(monitor, &mi)) return;
        LONG gap = MulDiv(8, GetDpiForWindow(h), 96);
        LONG right = mi.rcWork.right - gap, top = mi.rcWork.top + gap;
        if (monitor == MonitorFromWindow(m_bar, MONITOR_DEFAULTTONEAREST)) {
            if (auto anchor = GetPropW(m_bar, L"YDesk.InputAnchorRight")) right = static_cast<LONG>(reinterpret_cast<INT_PTR>(anchor));
            top = std::max(bar.bottom, mi.rcWork.top) + gap;
        }
        auto at = InputSwitcherPosition(mi.rcWork, r, right, top);
        if (r.left == at.x && r.top == at.y) return;
        RECT applied{at.x, at.y, at.x + r.right - r.left, at.y + r.bottom - r.top};
        auto [it, added] = m_saved.try_emplace(h, Saved{r, applied});
        if (!added) {
            if (!EqualRect(&r, &it->second.applied)) it->second.before = r;
            it->second.applied = applied;
        }
        SetWindowPos(h, nullptr, at.x, at.y, 0, 0, SWP_NOACTIVATE | SWP_NOZORDER | SWP_NOSIZE | SWP_ASYNCWINDOWPOS);
    }
    HWND m_bar;
    HWINEVENTHOOK m_events = nullptr;
    std::map<HWND, Saved> m_saved;
    static inline NativeInputAnchor* s_self = nullptr;
};
} // namespace ydesk
