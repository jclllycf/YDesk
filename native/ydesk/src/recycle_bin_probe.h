#pragma once
#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>
#include <objbase.h>
#include <atomic>
#include <memory>
#include "shell_probe_worker.h"

namespace ydesk {
// Enumerating recycle bins can wait on disconnected drives. Keep that wait
// independent of both UI dispatch and running-window discovery.
class RecycleBinProbe {
public:
    using Query = HRESULT (WINAPI*)(LPCWSTR, LPSHQUERYRBINFO);
    explicit RecycleBinProbe(Query query = SHQueryRecycleBinW) : m_query(query) {}
    RecycleBinProbe(RecycleBinProbe const&) = delete;
    RecycleBinProbe& operator=(RecycleBinProbe const&) = delete;
    ~RecycleBinProbe() { StopWatching(); }

    void Watch(HWND hwnd, UINT message) {
        if (m_watch) return;
        PIDLIST_ABSOLUTE bin = nullptr;
        if (FAILED(SHGetKnownFolderIDList(FOLDERID_RecycleBinFolder, KF_FLAG_DONT_VERIFY, nullptr, &bin))) return;
        SHChangeNotifyEntry entry{bin, TRUE};
        m_watch = SHChangeNotifyRegister(hwnd, SHCNRF_ShellLevel | SHCNRF_NewDelivery,
                                         SHCNE_DISKEVENTS, message, 1, &entry);
        CoTaskMemFree(bin);
    }
    void StopWatching() {
        if (m_watch) SHChangeNotifyDeregister(m_watch);
        m_watch = 0;
    }
    void Invalidate() { m_dirty = true; }

    // A global query can report success even if one volume is missing.
    // Coalesce Shell events and use a slow safety poll for missed changes.
    // While hidden, remember the change without touching any volumes.
    int Sample(ULONGLONG now = GetTickCount64(), bool visible = true) {
        auto state = m_state;
        int cached = state->value.load(); // -1 unknown, 0 empty, 1 full
        if (!visible) { Invalidate(); return cached; }
        auto retry = state->retryAt.load();
        auto interval = m_dirty || retry ? 3000u : (m_watch ? 60000u : 10000u);
        if ((!m_requested || now - m_requested >= interval) && now >= retry && !state->busy.exchange(true)) {
            m_dirty = false;
            m_requested = now;
            SubmitShellProbe(state, [query = m_query](State& result) {
                DWORD previous = 0;
                bool changed = SetThreadErrorMode(GetThreadErrorMode() | SEM_FAILCRITICALERRORS, &previous);
                auto began = GetTickCount64();
                SHQUERYRBINFO bin{sizeof(bin)};
                HRESULT hr = query(nullptr, &bin);
                auto end = GetTickCount64();
                if (changed) SetThreadErrorMode(previous, nullptr);
                if (SUCCEEDED(hr)) result.value = bin.i64NumItems > 0 ? 1 : 0;
                // A missing volume can stall the all-drives query. Keep the
                // last good icon and avoid repeatedly waking the same disk.
                if (FAILED(hr) || end - began >= 1500) {
                    result.retryAt = end + result.backoff;
                    if (result.backoff < 240000) result.backoff *= 2;
                } else {
                    result.retryAt = 0;
                    result.backoff = 30000;
                }
            });
        }
        return cached;
    }
private:
    struct State {
        std::atomic<bool> busy{false};
        std::atomic<int> value{-1};
        std::atomic<ULONGLONG> retryAt{0};
        DWORD backoff = 30000;
    };
    std::shared_ptr<State> m_state = std::make_shared<State>();
    Query m_query;
    ULONGLONG m_requested = 0;
    ULONG m_watch = 0;
    bool m_dirty = true;
};
} // namespace ydesk
