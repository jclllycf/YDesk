// YDesk-owned Awake. Native port of PowerToys Awake (MIT, src/modules/awake, v0.102.3101).
// Behaviour kept from the original: Passive / Indefinite / Timed / Expirable (until a date and time),
// "keep screen on" with the original state rule (display is NOT required while the session is
// locked: AwakeStateCalculator), re-applying the state after resume from sleep, release of the
// execution state when the mode ends or the module is disabled, expiry back to passive.
// Not carried over: the tray icon and its custom-time menu (YDesk's own settings replace them).
// The original is a .NET app + Runner IPC; the function is SetThreadExecutionState on a thread that
// stays alive, so it is ported instead of bundling a runtime.
#pragma once
#include <windows.h>
#include <powrprof.h>
#include <wtsapi32.h>
#include <atomic>
#include <mutex>
#include <string>
#include <thread>

namespace ydesk {
enum class AwakeMode { Passive, Indefinite, Timed, Expirable };

inline AwakeMode ParseAwakeMode(std::wstring const& v) {
    return v == L"indefinite" ? AwakeMode::Indefinite : v == L"timed" ? AwakeMode::Timed : v == L"expirable" ? AwakeMode::Expirable : AwakeMode::Passive;
}
inline bool ValidAwakeMode(std::wstring const& v) { return v == L"passive" || v == L"indefinite" || v == L"timed" || v == L"expirable"; }
inline bool ValidAwakeMinutes(std::wstring const& v) {
    if (v.empty() || v.size() > 4) return false;
    unsigned n = 0;
    for (wchar_t ch : v) { if (ch < L'0' || ch > L'9') return false; n = n * 10 + (ch - L'0'); }
    return n >= 1 && n <= 1440 && v.front() != L'0';
}
// "YYYY-MM-DDTHH:MM" in local time.
inline bool ParseAwakeUntil(std::wstring const& v, SYSTEMTIME& local) {
    if (v.size() != 16 || v[4] != L'-' || v[7] != L'-' || v[10] != L'T' || v[13] != L':') return false;
    for (size_t i : {0, 1, 2, 3, 5, 6, 8, 9, 11, 12, 14, 15}) if (v[i] < L'0' || v[i] > L'9') return false;
    local = {};
    local.wYear = static_cast<WORD>(_wtoi(v.substr(0, 4).c_str())); local.wMonth = static_cast<WORD>(_wtoi(v.substr(5, 2).c_str()));
    local.wDay = static_cast<WORD>(_wtoi(v.substr(8, 2).c_str())); local.wHour = static_cast<WORD>(_wtoi(v.substr(11, 2).c_str()));
    local.wMinute = static_cast<WORD>(_wtoi(v.substr(14, 2).c_str()));
    FILETIME probe;
    return local.wMonth >= 1 && local.wMonth <= 12 && local.wDay >= 1 && local.wDay <= 31 && local.wHour < 24 && local.wMinute < 60 && SystemTimeToFileTime(&local, &probe);
}
inline bool ValidAwakeUntil(std::wstring const& v) { SYSTEMTIME t; return v.empty() || ParseAwakeUntil(v, t); }
// Milliseconds from now to the local date-time; <= 0 when it has passed; INT64_MIN when unparsable.
inline long long MillisUntilLocal(std::wstring const& v) {
    SYSTEMTIME local, utc;
    if (!ParseAwakeUntil(v, local) || !TzSpecificLocalTimeToSystemTime(nullptr, &local, &utc)) return INT64_MIN;
    FILETIME target, now; SystemTimeToFileTime(&utc, &target); GetSystemTimeAsFileTime(&now);
    auto q = [](FILETIME f) { return static_cast<long long>((static_cast<unsigned long long>(f.dwHighDateTime) << 32) | f.dwLowDateTime); };
    return (q(target) - q(now)) / 10000;
}
// The original's rule (AwakeStateCalculator), plus Passive/expired = release.
inline EXECUTION_STATE AwakeExecutionState(AwakeMode mode, bool keepDisplayOn, bool expired, bool screenLocked = false) {
    if (mode == AwakeMode::Passive || expired) return ES_CONTINUOUS;
    return ES_CONTINUOUS | ES_SYSTEM_REQUIRED | (keepDisplayOn && !screenLocked ? ES_DISPLAY_REQUIRED : 0);
}
// What all applications hold together right now (diagnostics and tests).
inline ULONG AggregatedExecutionState() {
    ULONG state = 0;
    if (CallNtPowerInformation(::SystemExecutionState, nullptr, 0, &state, sizeof(state)) != 0) return 0;
    return state;
}
inline bool SessionLocked() {
    HDESK desktop = OpenInputDesktop(0, FALSE, DESKTOP_SWITCHDESKTOP);
    if (!desktop) return true;  // the secure desktop (lock screen) refuses
    CloseHandle(reinterpret_cast<HANDLE>(desktop));
    return false;
}

class AwakeModule {
public:
    AwakeModule() = default;
    AwakeModule(AwakeModule const&) = delete;
    AwakeModule& operator=(AwakeModule const&) = delete;
    ~AwakeModule() { Stop(); }

    // Replaces the running configuration. Passive stops the worker entirely: a disabled module holds
    // no thread, window or timer. durationMs applies to Timed and Expirable (time until the deadline).
    bool Apply(AwakeMode mode, bool keepDisplayOn, unsigned long long durationMs) {
        std::lock_guard<std::mutex> lock(m_mutex);
        StopLocked();
        m_mode = mode; m_expired = false;
        if (mode == AwakeMode::Passive) return true;
        m_keepDisplay = keepDisplayOn;
        m_deadlineMs = (mode == AwakeMode::Timed || mode == AwakeMode::Expirable) ? durationMs : 0;
        if (m_deadlineMs == 0 && (mode == AwakeMode::Timed || mode == AwakeMode::Expirable)) { m_expired = true; m_mode = AwakeMode::Passive; return true; }  // already past
        HANDLE ready = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        m_thread = std::thread([this, ready] { Run(ready); });
        WaitForSingleObject(ready, 3000);
        CloseHandle(ready);
        return m_window != nullptr;
    }
    void Stop() { std::lock_guard<std::mutex> lock(m_mutex); StopLocked(); m_mode = AwakeMode::Passive; }
    bool Running() const { return m_thread.joinable() && !m_expired; }
    bool Expired() const { return m_expired; }
    bool ScreenLocked() const { return m_locked; }
    AwakeMode Mode() const { return m_mode; }
    unsigned Reapplied() const { return m_reapplied; }  // resume-from-sleep reapplications

private:
    static constexpr UINT_PTR kExpiry = 1;
    static LRESULT CALLBACK Proc(HWND hwnd, UINT message, WPARAM wp, LPARAM lp) {
        auto* self = reinterpret_cast<AwakeModule*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        if (message == WM_NCCREATE) { SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams)); return TRUE; }
        if (!self) return DefWindowProcW(hwnd, message, wp, lp);
        switch (message) {
        case WM_WTSSESSION_CHANGE:
            if (wp == WTS_SESSION_LOCK) { self->m_locked = true; self->Reapply(); }
            else if (wp == WTS_SESSION_UNLOCK) { self->m_locked = false; self->Reapply(); }
            return 0;
        case WM_POWERBROADCAST:
            if (wp == PBT_APMRESUMEAUTOMATIC || wp == PBT_APMRESUMESUSPEND) { ++self->m_reapplied; self->Reapply(); }
            return TRUE;
        case WM_TIMER:
            if (wp == kExpiry) { KillTimer(hwnd, kExpiry); self->m_expired = true; SetThreadExecutionState(ES_CONTINUOUS); }
            return 0;
        case WM_APP + 1: DestroyWindow(hwnd); return 0;
        case WM_DESTROY: PostQuitMessage(0); return 0;
        }
        return DefWindowProcW(hwnd, message, wp, lp);
    }
    void Reapply() { if (!m_expired) SetThreadExecutionState(AwakeExecutionState(m_mode, m_keepDisplay, false, m_locked)); }
    void Run(HANDLE ready) {
        WNDCLASSW wc{}; wc.lpfnWndProc = Proc; wc.hInstance = GetModuleHandleW(nullptr); wc.lpszClassName = L"YDeskAwakeHost";
        RegisterClassW(&wc);
        m_window = CreateWindowExW(0, wc.lpszClassName, L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, wc.hInstance, this);
        if (m_window) {
            m_locked = SessionLocked();
            WTSRegisterSessionNotification(m_window, NOTIFY_FOR_THIS_SESSION);
            // The flag belongs to this thread: it holds it until it clears it or exits.
            Reapply();
            if (m_deadlineMs) SetTimer(m_window, kExpiry, static_cast<UINT>(std::min<unsigned long long>(m_deadlineMs, 0x7FFFFFF0ull)), nullptr);
        }
        SetEvent(ready);
        MSG message;
        while (m_window && GetMessageW(&message, nullptr, 0, 0) > 0) { TranslateMessage(&message); DispatchMessageW(&message); }
        SetThreadExecutionState(ES_CONTINUOUS);
        UnregisterClassW(wc.lpszClassName, wc.hInstance);
    }
    void StopLocked() {
        if (m_window) {
            HWND window = m_window;
            WTSUnRegisterSessionNotification(window);
            PostMessageW(window, WM_APP + 1, 0, 0);
        }
        if (m_thread.joinable()) m_thread.join();
        m_window = nullptr;
    }
    std::mutex m_mutex;
    std::thread m_thread;
    std::atomic<HWND> m_window{};
    std::atomic<bool> m_expired{false}, m_locked{false};
    std::atomic<unsigned> m_reapplied{0};
    bool m_keepDisplay{false};
    unsigned long long m_deadlineMs{0};
    AwakeMode m_mode{AwakeMode::Passive};
};
} // namespace ydesk
