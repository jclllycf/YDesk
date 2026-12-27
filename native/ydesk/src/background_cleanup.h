#pragma once

#include "log.h"
#include <psapi.h>

namespace ydesk {

// The existing watchdog calls this after a successful probe. Uptime, elapsed
// sleep and DWM working set are not evidence of a hang. Never disturb the
// shell, the input host or their working sets as part of routine maintenance.
class BackgroundMaintenance {
public:
    void Tick() noexcept {
        auto now = GetTickCount64();
        if (now < m_next) return;
        m_next = now + kInterval;
        try {
            Rotate(LogPath());
            wchar_t path[MAX_PATH]{};
            DWORD n = GetModuleFileNameW(nullptr, path, ARRAYSIZE(path));
            if (n && n < ARRAYSIZE(path)) {
                auto input = std::filesystem::path(path).parent_path() / L"ShellPanels" / L"InputGlass";
                Rotate(input / L"host-preview.log");
                Rotate(input / L"preview.log");
            }
            HANDLE process = GetCurrentProcess();
            PROCESS_MEMORY_COUNTERS_EX memory{sizeof(memory)};
            DWORD handles = 0;
            if (GetProcessMemoryInfo(process, reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&memory), sizeof(memory)) &&
                GetProcessHandleCount(process, &handles)) {
                Log(L"Resources: pid=%lu uptime=%llu min private=%llu KiB handles=%lu GDI=%lu USER=%lu",
                    GetCurrentProcessId(), (now - m_start) / 60000, memory.PrivateUsage / 1024, handles,
                    GetGuiResources(process, GR_GDIOBJECTS), GetGuiResources(process, GR_USEROBJECTS));
            }
        } catch (...) {} // Diagnostics must not take down the shell.
    }

private:
    static void Rotate(std::filesystem::path const& path) {
        std::error_code ec;
        auto bytes = std::filesystem::file_size(path, ec);
        if (!ec && bytes > (8ULL << 20))
            MoveFileExW(path.c_str(), (path.wstring() + L".old").c_str(), MOVEFILE_REPLACE_EXISTING);
    }

    static constexpr ULONGLONG kInterval = 10 * 60 * 1000;
    ULONGLONG m_start = GetTickCount64();
    ULONGLONG m_next = m_start + 30000;  // include an initial settled sample
};

}  // namespace ydesk
