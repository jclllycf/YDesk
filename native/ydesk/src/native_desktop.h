// "All YDesk, or plain Windows" (user, 2026-11-06): while YDesk runs it covers
// the native desktop's own chrome — every Windows taskbar is set to auto-hide
// (so it reserves no space) and hidden, and kept hidden if Explorer shows it
// again (a restart of Explorer, a monitor change). Quitting YDesk puts them
// back exactly as they were. No Windhawk, no admin, no change to Explorer
// itself: only the taskbar windows' visibility and Windows' own auto-hide
// setting.
// The state before YDesk is kept in a small lease file
// (%LOCALAPPDATA%\YDesk\native-taskbar.ini) until it is restored, so the
// recovery guardian, `ydesk.exe --restore-native` or the next YDesk can put
// it back after a crash; a lease left by a crashed YDesk keeps the true
// original. [desktop] cover=0 in settings.ini leaves the taskbar alone.
#pragma once

#include "dock_pins.h"
#include "log.h"
#include "strings.h"
#include "tray_bridge.h"

#include <shellapi.h>

#include <filesystem>
#include <string>
#include <thread>

namespace ydesk {

inline bool CoverNativeDesktop() { return GetPrivateProfileIntW(L"desktop", L"cover", 1, SettingsPath().c_str()) != 0; }

class NativeCover {
public:
    static std::filesystem::path LeasePath() { return YDeskDataDir() / L"native-taskbar.ini"; }

    // Puts the taskbar back as the lease says (after YDesk; or after a crash). False when there is no lease.
    static bool RestoreFromLease() {
        auto path = LeasePath();
        std::error_code ec;
        if (!std::filesystem::exists(path, ec)) return false;
        UINT state = GetPrivateProfileIntW(L"taskbar", L"state", ABS_ALWAYSONTOP, path.c_str());
        ShowAll(true);
        SetState(state);
        std::filesystem::remove(path, ec);
        Log(L"Native desktop: taskbar restored (state %u)", state);
        return true;
    }

    ~NativeCover() { Release(); }

    void Apply() {
        auto path = LeasePath();
        std::error_code ec;
        if (!std::filesystem::exists(path, ec)) {
            UINT state = GetState();
            WritePrivateProfileStringW(L"taskbar", L"state", std::to_wstring(state).c_str(), path.c_str());
            m_original = state;
        } else {
            m_original = GetPrivateProfileIntW(L"taskbar", L"state", ABS_ALWAYSONTOP, path.c_str());
            Log(L"Native desktop: a previous YDesk left the taskbar covered; its original state (%u) is kept", m_original);
        }
        // The taskbar's auto-hide setting and visibility are changed in Explorer's
        // process, which answers one request at a time and was measured (log,
        // 2026-11-15) taking 6.7 s over this while YDesk's own app bars were being
        // registered: with this on the UI thread the Dock did not answer the pointer
        // for those seconds after every start (20 s after login). It runs on a
        // worker now; the hook and timer that keep the taskbar hidden are set at once.
        bool compare = TrayCompare();
        UINT original = m_original;
        if (!compare) {
            s_self = this;
            // Shown again (or created again by a new Explorer): hidden again at once.
            m_hook = SetWinEventHook(EVENT_OBJECT_SHOW, EVENT_OBJECT_SHOW, nullptr, &NativeCover::Shown, 0, 0, WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
            m_timer = SetTimer(nullptr, 0, 2000, &NativeCover::Check);  // and a slow check, in case an event is missed
        }
        m_applied = true;
        m_worker = std::thread([compare, original] {
            ULONGLONG began = GetTickCount64();
            SetState(ABS_AUTOHIDE | (original & ABS_ALWAYSONTOP));
            ShowAll(compare);  // (comparing the trays: Windows' taskbar left visible, auto-hidden; restored as ever on quit)
            if (compare) Log(L"Native desktop: tray comparison: taskbar left visible (auto-hide on; it was %u)", original);
            else Log(L"Native desktop: covered (taskbar hidden, auto-hide on; it was %u), %llu ms off the UI thread", original, GetTickCount64() - began);
        });
    }

    // YDesk is quitting: the native desktop as it was.
    void Release() {
        if (m_worker.joinable()) m_worker.join();  // (finish hiding before putting it back)
        if (!m_applied) return;
        m_applied = false;
        if (m_hook) UnhookWinEvent(m_hook);
        if (m_timer) KillTimer(nullptr, m_timer);
        m_hook = nullptr;
        m_timer = 0;
        s_self = nullptr;
        if (!RestoreFromLease()) {
            ShowAll(true);
            SetState(m_original);
        }
    }

private:
    static bool IsTaskbar(HWND hwnd) {
        wchar_t cls[32]{};
        GetClassNameW(hwnd, cls, 32);
        return !wcscmp(cls, L"Shell_TrayWnd") || !wcscmp(cls, L"Shell_SecondaryTrayWnd");
    }
    static void ShowAll(bool show) {
        for (wchar_t const* cls : {L"Shell_TrayWnd", L"Shell_SecondaryTrayWnd"}) {
            for (HWND h = FindWindowExW(nullptr, nullptr, cls, nullptr); h; h = FindWindowExW(nullptr, h, cls, nullptr)) {
                DWORD pid = 0;
                GetWindowThreadProcessId(h, &pid);
                if (pid == GetCurrentProcessId()) continue;  // (the tray bridge's stand-in, tray_bridge.h)
                if (show != (IsWindowVisible(h) != FALSE)) ShowWindow(h, show ? SW_SHOWNOACTIVATE : SW_HIDE);
            }
        }
    }
    static UINT GetState() {
        APPBARDATA abd{sizeof(abd)};
        abd.hWnd = ExplorerTaskbar();
        return static_cast<UINT>(SHAppBarMessage(ABM_GETSTATE, &abd));
    }
    static void SetState(UINT state) {
        APPBARDATA abd{sizeof(abd)};
        abd.hWnd = ExplorerTaskbar();
        if (!abd.hWnd) return;
        abd.lParam = state;
        SHAppBarMessage(ABM_SETSTATE, &abd);
    }
    static void CALLBACK Shown(HWINEVENTHOOK, DWORD, HWND hwnd, LONG object, LONG, DWORD, DWORD) {
        if (!s_self || object != OBJID_WINDOW || !hwnd || !IsTaskbar(hwnd)) return;
        ShowWindow(hwnd, SW_HIDE);
        // A new Explorer starts with its own settings: auto-hide again.
        if (GetState() != (ABS_AUTOHIDE | (s_self->m_original & ABS_ALWAYSONTOP))) SetState(ABS_AUTOHIDE | (s_self->m_original & ABS_ALWAYSONTOP));
    }
    static void CALLBACK Check(HWND, UINT, UINT_PTR, DWORD) {
        if (s_self) ShowAll(false);
    }

    UINT m_original = ABS_ALWAYSONTOP;
    HWINEVENTHOOK m_hook = nullptr;
    UINT_PTR m_timer = 0;
    bool m_applied = false;
    std::thread m_worker;
    static inline NativeCover* s_self = nullptr;
};

}  // namespace ydesk
