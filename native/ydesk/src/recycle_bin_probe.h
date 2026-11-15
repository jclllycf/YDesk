#pragma once
#include <windows.h>
#include <shellapi.h>
#include <objbase.h>
#include <atomic>
#include <memory>
#include <thread>

namespace ydesk {
// Enumerating recycle bins can wait on disconnected drives. Keep that wait
// independent of both UI dispatch and running-window discovery.
class RecycleBinProbe {
public:
    using Query = HRESULT (WINAPI*)(LPCWSTR, LPSHQUERYRBINFO);
    explicit RecycleBinProbe(Query query = SHQueryRecycleBinW) : m_query(query) {}
    int Sample(ULONGLONG now = GetTickCount64()) {
        auto state = m_state;
        int cached = state->value.load(); // -1 unknown, 0 empty, 1 full
        if ((!m_requested || now - m_requested >= 3000) && !state->busy.exchange(true)) {
            m_requested = now;
            try {
                std::thread([state, query = m_query] {
                    HRESULT apartment = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
                    SHQUERYRBINFO bin{sizeof(bin)};
                    if (SUCCEEDED(query(nullptr, &bin))) state->value = bin.i64NumItems > 0 ? 1 : 0;
                    if (SUCCEEDED(apartment)) CoUninitialize();
                    state->busy = false;
                }).detach();
            } catch (...) { state->busy = false; }
        }
        return cached;
    }
private:
    struct State { std::atomic<bool> busy{false}; std::atomic<int> value{-1}; };
    std::shared_ptr<State> m_state = std::make_shared<State>();
    Query m_query;
    ULONGLONG m_requested = 0;
};
} // namespace ydesk
