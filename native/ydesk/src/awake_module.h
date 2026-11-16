// YDesk-owned Awake module. Native port of the behaviour of PowerToys Awake
// (MIT, src/modules/awake): keep the system (and optionally the display) awake
// indefinitely or for a set time, then return to the normal power policy.
// The original is a .NET app + Runner IPC; the function itself is one
// SetThreadExecutionState call on a thread that stays alive, so it is ported
// instead of bundling the .NET runtime. Not ported yet: lock-aware display
// relaxation, expirable-at-date mode, tray icon (YDesk's own status UI is used).
#pragma once
#include <windows.h>
#include <powrprof.h>
#include <atomic>
#include <mutex>
#include <string>
#include <thread>

namespace ydesk {
enum class AwakeMode { Passive, Indefinite, Timed };

inline AwakeMode ParseAwakeMode(std::wstring const& value) {
    return value == L"indefinite" ? AwakeMode::Indefinite : value == L"timed" ? AwakeMode::Timed : AwakeMode::Passive;
}
inline bool ValidAwakeMode(std::wstring const& value) { return value == L"passive" || value == L"indefinite" || value == L"timed"; }
// Minutes offered by the UI; the original offers free-form hours/minutes.
inline bool ValidAwakeMinutes(std::wstring const& value) {
    if (value.empty() || value.size() > 4) return false;
    unsigned n = 0;
    for (wchar_t ch : value) { if (ch < L'0' || ch > L'9') return false; n = n * 10 + (ch - L'0'); }
    return n >= 1 && n <= 1440 && value.front() != L'0';
}
// Pure function so the policy is unit-testable without touching power state.
inline EXECUTION_STATE AwakeExecutionState(AwakeMode mode, bool keepDisplayOn, bool expired) {
    if (mode == AwakeMode::Passive || expired) return ES_CONTINUOUS;
    return ES_CONTINUOUS | ES_SYSTEM_REQUIRED | (keepDisplayOn ? ES_DISPLAY_REQUIRED : 0);
}
// The system-wide aggregated execution state (what all applications hold now).
inline ULONG AggregatedExecutionState() {
    ULONG state = 0;
    if (CallNtPowerInformation(::SystemExecutionState, nullptr, 0, &state, sizeof(state)) != 0) return 0;
    return state;
}

class AwakeModule {
public:
    AwakeModule() = default;
    AwakeModule(AwakeModule const&) = delete;
    AwakeModule& operator=(AwakeModule const&) = delete;
    ~AwakeModule() { Stop(); }

    // Replaces the running configuration. Passive stops the worker entirely so a
    // disabled module holds no thread or event. durationMs is used for Timed only.
    bool Apply(AwakeMode mode, bool keepDisplayOn, unsigned long long durationMs) {
        std::lock_guard<std::mutex> lock(m_mutex);
        StopLocked();
        m_mode = mode;
        if (mode == AwakeMode::Passive) return true;
        m_stop = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        if (!m_stop) return false;
        m_expired = false;
        HANDLE ready = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        HANDLE stop = m_stop;
        DWORD wait = mode == AwakeMode::Timed ? static_cast<DWORD>(std::min<unsigned long long>(durationMs, 0x7FFFFFF0ull)) : INFINITE;
        m_thread = std::thread([this, mode, keepDisplayOn, wait, stop, ready] {
            // The flag is per-thread: this thread owns it until it exits or clears it.
            SetThreadExecutionState(AwakeExecutionState(mode, keepDisplayOn, false));
            SetEvent(ready);
            if (WaitForSingleObject(stop, wait) == WAIT_TIMEOUT) m_expired = true;
            SetThreadExecutionState(ES_CONTINUOUS);
        });
        WaitForSingleObject(ready, 2000);
        CloseHandle(ready);
        return true;
    }
    void Stop() { std::lock_guard<std::mutex> lock(m_mutex); StopLocked(); m_mode = AwakeMode::Passive; }
    bool Running() const { return m_thread.joinable() && !m_expired; }
    bool Expired() const { return m_expired; }
    AwakeMode Mode() const { return m_mode; }

private:
    void StopLocked() {
        if (m_stop) SetEvent(m_stop);
        if (m_thread.joinable()) m_thread.join();
        if (m_stop) { CloseHandle(m_stop); m_stop = nullptr; }
    }
    std::mutex m_mutex;
    std::thread m_thread;
    HANDLE m_stop{};
    std::atomic<bool> m_expired{false};
    AwakeMode m_mode{AwakeMode::Passive};
};
} // namespace ydesk
