#pragma once
#include <windows.h>
#include <shellapi.h>
#include <objbase.h>
#include <atomic>
#include <memory>
#include "shell_probe_worker.h"

namespace ydesk {
// The Shell query can block for seconds during Explorer/styler transitions.
// A single in-flight query owns only shared atomics: no Dock/XAML/HWND access,
// no UI-thread wait, and safe completion even after the Dock has been destroyed.
class ShellNotificationProbe {
public:
    using Query = HRESULT (WINAPI*)(QUERY_USER_NOTIFICATION_STATE*);
    explicit ShellNotificationProbe(Query query = SHQueryUserNotificationState) : m_query(query) {}
    bool Sample(ULONGLONG now = GetTickCount64()) {
        auto state = m_state;
        auto completed = state->completed.load();
        bool exclusive = completed && now >= completed && now - completed < 3000 && state->exclusive.load();
        if ((!m_requested || now - m_requested >= 1000) && !state->busy.exchange(true)) {
            m_requested = now;
            SubmitShellProbe(state, [query = m_query](State& result) {
                auto began = GetTickCount64();
                QUERY_USER_NOTIFICATION_STATE value{};
                bool known = SUCCEEDED(query(&value));
                auto finished = GetTickCount64();
                result.exclusive = known && finished - began < 1500 &&
                    (value == QUNS_RUNNING_D3D_FULL_SCREEN || value == QUNS_PRESENTATION_MODE);
                result.completed = finished;
            });
        }
        return exclusive;
    }
private:
    struct State {
        std::atomic<bool> busy{false}, exclusive{false};
        std::atomic<ULONGLONG> completed{0};
    };
    std::shared_ptr<State> m_state = std::make_shared<State>();
    Query m_query;
    ULONGLONG m_requested = 0;
};
} // namespace ydesk
