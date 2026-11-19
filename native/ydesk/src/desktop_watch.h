#pragma once
#include "log.h"
#include <windows.h>
#include <winrt/base.h>
#include <functional>
#include <string>
#include <thread>
#include <vector>

namespace ydesk {
// Event driven: sleeps indefinitely when the directories are unchanged.
class DesktopWatch {
public:
    DesktopWatch(std::vector<std::wstring> const& paths, std::function<void()> changed, bool subtree = false, bool initial = true) {
        m_stop = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        if (!m_stop) return;
        m_handles.push_back(m_stop);
        for (auto const& path : paths) {
            if (path.empty() || m_handles.size() >= MAXIMUM_WAIT_OBJECTS) continue;
            HANDLE h = FindFirstChangeNotificationW(path.c_str(), subtree ? TRUE : FALSE,
                FILE_NOTIFY_CHANGE_FILE_NAME | FILE_NOTIFY_CHANGE_DIR_NAME |
                FILE_NOTIFY_CHANGE_LAST_WRITE | FILE_NOTIFY_CHANGE_SIZE | FILE_NOTIFY_CHANGE_ATTRIBUTES);
            if (h != INVALID_HANDLE_VALUE) m_handles.push_back(h);
            else Log(L"Apps: desktop watch unavailable (%lu)", GetLastError());
        }
        m_thread = std::thread([this, changed = std::move(changed), initial] {
            winrt::init_apartment(winrt::apartment_type::single_threaded);
            SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
            auto refresh = [&] {
                try { changed(); }
                catch (...) { Log(L"Apps: desktop refresh failed; retaining previous catalog"); }
            };
            if (initial) refresh(); // Watches are armed before the initial reconciliation.
            while (true) {
                DWORD result = WaitForMultipleObjects(static_cast<DWORD>(m_handles.size()), m_handles.data(), FALSE, INFINITE);
                if (result == WAIT_OBJECT_0 || result == WAIT_FAILED) break;
                size_t index = result - WAIT_OBJECT_0;
                if (index >= m_handles.size()) break;
                if (!FindNextChangeNotification(m_handles[index])) break;
                if (WaitForSingleObject(m_stop, 350) == WAIT_OBJECT_0) break;
                refresh(); // Coalesce copy/rename bursts; rearm before enumeration.
            }
            winrt::uninit_apartment();
        });
    }
    ~DesktopWatch() {
        if (m_stop) SetEvent(m_stop);
        if (m_thread.joinable()) m_thread.join();
        for (size_t i = 1; i < m_handles.size(); ++i) FindCloseChangeNotification(m_handles[i]);
        if (m_stop) CloseHandle(m_stop);
    }
    DesktopWatch(DesktopWatch const&) = delete;
    DesktopWatch& operator=(DesktopWatch const&) = delete;
private:
    HANDLE m_stop = nullptr;
    std::vector<HANDLE> m_handles;
    std::thread m_thread;
};
}
