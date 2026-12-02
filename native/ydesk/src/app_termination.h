// Explicit End task only. Close Window continues to send WM_CLOSE.
#pragma once
#include "shell_apps.h"
#include "app_running_state.h"
#include <memory>
#include <string>
#include <vector>

namespace ydesk {
class AppTaskTargets {
public:
    ~AppTaskTargets() { for (HANDLE process : m_processes) CloseHandle(process); }
    AppTaskTargets() = default;
    AppTaskTargets(AppTaskTargets const&) = delete;
    bool Empty() const { return m_processes.empty() && m_denied == 0; }
    static std::shared_ptr<AppTaskTargets> Capture(AppEntry const& app) {
        using namespace app_running_detail;
        auto targets = std::make_shared<AppTaskTargets>();
        std::wstring image = FullPath(app.targetPath.empty() ? ResolveAppIdPath(app.appId) : app.targetPath);
        bool packaged = app.appId.find(L'!') != std::wstring::npos;
        bool steam = app.appId == kSteamClientId && !SteamClientImage(image).empty();
        bool byImage = !image.empty() && IsImplicitAppId(app.appId);
        auto name = std::filesystem::path(image).filename().wstring();

        // Explicit desktop identities can share an executable (browser profiles
        // and web apps). Limit those to processes that own a matching window.
        std::vector<std::pair<HWND, DWORD>> owners;
        if (!packaged && !steam) {
            for (HWND window : app.windows) {
                DWORD pid = 0;
                GetWindowThreadProcessId(window, &pid);
                if (!pid) continue;
                auto windowId = WindowAppId(window);
                if (!app.appId.empty() && (Same(windowId, app.appId) ||
                    (windowId.empty() && !image.empty() && Same(FullPath(WindowExe(window)), image))))
                    owners.emplace_back(window, pid);
            }
        }
        if (!packaged && !steam && !byImage && owners.empty()) return targets;

        wchar_t windows[MAX_PATH]{}, self[32768]{};
        if (!GetWindowsDirectoryW(windows, ARRAYSIZE(windows)) ||
            !GetModuleFileNameW(nullptr, self, ARRAYSIZE(self))) return targets;
        std::wstring system = Lower(windows) + L"\\";
        auto ownImage = FullPath(self);
        DWORD session = 0;
        if (!ProcessIdToSessionId(GetCurrentProcessId(), &session)) return targets;
        Handle snapshot(CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0));
        if (snapshot.value == INVALID_HANDLE_VALUE) return targets;
        PROCESSENTRY32W entry{sizeof(entry)};
        for (BOOL ok = Process32FirstW(snapshot.value, &entry); ok; ok = Process32NextW(snapshot.value, &entry)) {
            DWORD pid = entry.th32ProcessID, otherSession = 0;
            if (!pid || pid == GetCurrentProcessId() || ProtectedHost(entry.szExeFile)) continue;
            auto owner = std::ranges::find_if(owners, [pid](auto const& window) { return window.second == pid; });
            bool imageCandidate = byImage && Same(entry.szExeFile, name);
            bool steamCandidate = steam && (Same(entry.szExeFile, name) || Same(entry.szExeFile, L"steamwebhelper.exe"));
            if (!packaged && !imageCandidate && !steamCandidate && owner == owners.end()) continue;
            if (!ProcessIdToSessionId(pid, &otherSession) || otherSession != session) continue;

            constexpr DWORD query = PROCESS_QUERY_LIMITED_INFORMATION | SYNCHRONIZE;
            HANDLE terminable = OpenProcess(query | PROCESS_TERMINATE, FALSE, pid);
            Handle process(terminable ? terminable : OpenProcess(query, FALSE, pid));
            if (!process.value || WaitForSingleObject(process.value, 0) != WAIT_TIMEOUT) continue;
            wchar_t buffer[32768]{};
            DWORD size = ARRAYSIZE(buffer);
            if (!QueryFullProcessImageNameW(process.value, 0, buffer, &size)) continue;
            std::wstring path = FullPath(buffer);
            BOOL critical = TRUE;
            if (path.empty() || Same(path, ownImage) || Lower(path).starts_with(system) ||
                !IsProcessCritical(process.value, &critical) || critical) continue;

            DWORD currentOwner = 0;
            if (owner != owners.end()) GetWindowThreadProcessId(owner->first, &currentOwner);
            auto ownerId = currentOwner == pid ? WindowAppId(owner->first) : std::wstring{};
            bool matches = packaged ? Same(ProcessAppId(process.value), app.appId) :
                (currentOwner == pid && (Same(ownerId, app.appId) || (ownerId.empty() && Same(path, image)))) ||
                (imageCandidate && Same(path, image)) ||
                (steamCandidate && Same(SteamClientImage(path), image));
            if (!matches) continue;
            if (terminable) targets->m_processes.push_back(std::exchange(process.value, nullptr));
            else ++targets->m_denied;
        }
        return targets;
    }
    // Handles retain identity across PID reuse. Never reopen by PID or kill by basename.
    unsigned End() const {
        unsigned failed = m_denied;
        for(HANDLE process:m_processes)
            if(WaitForSingleObject(process,0)==WAIT_TIMEOUT && !TerminateProcess(process,1)) ++failed;
        return failed;
    }
private:
    static bool ProtectedHost(std::wstring const& name) {
        // Shared runtimes do not identify an app by executable alone.
        for (auto host : {L"dotnet.exe", L"python.exe", L"pythonw.exe", L"java.exe", L"javaw.exe",
                          L"rundll32.exe", L"dllhost.exe", L"explorer.exe", L"msedgewebview2.exe",
                          L"chrome_proxy.exe", L"msedge_proxy.exe", L"brave_proxy.exe"})
            if (app_running_detail::Same(name, host)) return true;
        return false;
    }
    std::vector<HANDLE> m_processes;
    unsigned m_denied = 0;
};
}
