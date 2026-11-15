// YDesk's integration boundary. The bundled original runners load their own
// unchanged features; this code handles paths, ownership and graceful control.
#pragma once
#include <windows.h>
#include <tlhelp32.h>
#include <psapi.h>
#include <string>
#include <vector>
#include <algorithm>
#include <cwctype>

#include "strings.h"

namespace ydesk {
inline std::wstring RuntimeProductDirectory() {
    wchar_t exe[32768]{}; GetModuleFileNameW(nullptr, exe, 32768);
    std::wstring path(exe); auto at = path.find_last_of(L"\\/");
    return at == std::wstring::npos ? L"" : path.substr(0, at + 1);
}
inline bool RuntimeFile(std::wstring const& file) {
    DWORD a = GetFileAttributesW(file.c_str());
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}
// Mainline (R18 behaviour, 2026-11-15): the bundled-runtime experiment (R21)
// was rolled back. Leftover Runtimes\ folders beside the exe must never
// redirect productivity tools away from the user's installed PowerToys or
// Windhawk, so bundled runtimes are only honoured with an explicit opt-in:
// [runtime] bundled=1 in settings.ini (off by default; not a shipped feature).
inline bool BundledRuntimeOptIn() { return GetPrivateProfileIntW(L"runtime", L"bundled", 0, SettingsPath().c_str()) == 1; }
inline std::wstring BundledPowerToysDirectory() {
    if (!BundledRuntimeOptIn()) return L"";
    auto root = RuntimeProductDirectory();
    auto path = root + L"Runtimes\\PowerToys\\";
    return RuntimeFile(root + L"runtime-layout.json") && RuntimeFile(path + L"PowerToys.exe") ? path : L"";
}
inline std::wstring BundledAdapterDirectory() {
    if (!BundledRuntimeOptIn()) return L"";
    auto root = RuntimeProductDirectory();
    auto path = root + L"Runtimes\\Windhawk\\";
    return RuntimeFile(root + L"runtime-layout.json") && RuntimeFile(path + L"windhawk.exe") &&
        GetPrivateProfileIntW(L"Storage", L"Portable", 0, (path + L"windhawk.ini").c_str()) == 1 ? path : L"";
}
struct RuntimeProcess {
    DWORD pid{};
    std::wstring image;
    unsigned long long workingBytes{}, privateBytes{};
    unsigned long long created{};
};
inline unsigned g_backgroundForcedStops{};
inline DWORD (*g_preparePowerRuntime)(std::wstring const&){};
inline bool RuntimePathInside(std::wstring const& path, std::wstring const& directory) {
    return !directory.empty() && path.size() > directory.size() &&
        _wcsnicmp(path.c_str(), directory.c_str(), directory.size()) == 0;
}
// One coordinator per product directory; a cold start and an activation may
// arrive together, but must never race an exit or a second runner launch.
struct RuntimeGate {
    HANDLE handle{};
    bool owned{};
    RuntimeGate() {
        auto directory = RuntimeProductDirectory();
        unsigned long long hash = 14695981039346656037ull;
        for (auto c : directory) { hash ^= static_cast<unsigned>(towlower(c)); hash *= 1099511628211ull; }
        auto name = L"Local\\YDesk.Runtime." + std::to_wstring(hash);
        handle = CreateMutexW(nullptr, FALSE, name.c_str());
        if (handle) { auto wait = WaitForSingleObject(handle, 120000); owned = wait == WAIT_OBJECT_0 || wait == WAIT_ABANDONED; }
    }
    ~RuntimeGate() { if (owned) ReleaseMutex(handle); if (handle) CloseHandle(handle); }
};
inline std::vector<RuntimeProcess> RuntimeProcesses(std::wstring const& directory, bool exact = false, wchar_t const* basename = nullptr) {
    std::vector<RuntimeProcess> result;
    if (directory.empty()) return result;
    HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snapshot == INVALID_HANDLE_VALUE) return result;
    PROCESSENTRY32W entry{sizeof(entry)};
    if (Process32FirstW(snapshot, &entry)) do {
        if (basename && _wcsicmp(entry.szExeFile, basename)) continue;
        HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | PROCESS_VM_READ, FALSE, entry.th32ProcessID);
        if (!process) process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, entry.th32ProcessID);
        if (!process) continue;
        wchar_t image[32768]{}; DWORD chars = 32768;
        if (QueryFullProcessImageNameW(process, 0, image, &chars) &&
            (exact ? _wcsicmp(image, directory.c_str()) == 0 : RuntimePathInside(image, directory))) {
            PROCESS_MEMORY_COUNTERS_EX memory{}; memory.cb = sizeof(memory);
            GetProcessMemoryInfo(process, reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&memory), sizeof(memory));
            FILETIME created{}, exited{}, kernel{}, user{};
            GetProcessTimes(process, &created, &exited, &kernel, &user);
            ULARGE_INTEGER stamp{}; stamp.LowPart = created.dwLowDateTime; stamp.HighPart = created.dwHighDateTime;
            result.push_back({entry.th32ProcessID, image, memory.WorkingSetSize, memory.PrivateUsage, stamp.QuadPart});
        }
        CloseHandle(process);
    } while (Process32NextW(snapshot, &entry));
    CloseHandle(snapshot); return result;
}
inline DWORD SettlePowerToysAt(std::wstring const& directory) {
    auto root = RuntimeProcesses(directory + L"PowerToys.exe", true, L"PowerToys.exe");
    if (root.empty()) return ERROR_PROCESS_ABORTED;
    HANDLE runner = OpenProcess(SYNCHRONIZE | PROCESS_QUERY_LIMITED_INFORMATION, FALSE, root[0].pid);
    if (!runner) return GetLastError();
    // The stock runner creates its tray before loading modules. Input-idle
    // waits until its initial module loading has reached the message loop.
    DWORD idle = WaitForInputIdle(runner, 30000);
    bool alive = WaitForSingleObject(runner, 0) == WAIT_TIMEOUT;
    CloseHandle(runner);
    return !alive ? ERROR_PROCESS_ABORTED : idle == WAIT_TIMEOUT ? ERROR_TIMEOUT : 0;
}
inline DWORD StopLatePowerChildren(std::wstring const& directory) {
    struct Background { wchar_t const* exe; wchar_t const* event; };
    // Use the original, documented-in-source graceful events for these
    // single-instance background tools only. Never signal another directory's
    // copy, or use an event when another same-name process has unknown ownership.
    Background background[] = {
        {L"PowerToys.ColorPickerUI.exe", L"Local\\TerminateColorPickerEvent-3d676258-c4d5-424e-a87a-4be22020e813"},
        {L"PowerToys.PowerOCR.exe", L"Local\\TerminatePowerOCREvent-08e5de9d-15df-4ea8-8840-487c13435a67"},
        {L"PowerToys.Peek.UI.exe", L"Local\\TerminatePeekEvent-267149fe-7ed2-427d-a3ad-9e18203c037c"},
        {L"PowerToys.PowerAccent.exe", L"Local\\PowerToysPowerAccentExitEvent-53e93389-d19a-4fbb-9b36-1981c8965e17"}
    };
    // On a cold machine a self-contained WinUI child may reach OnLaunched
    // after the runner has already exited. Give its original parent watcher
    // time to finish before inspecting or signaling the event listeners.
    for (int i = 0; i < 300; ++i) {
        bool remaining = false;
        for (auto const& tool : background) remaining = remaining || !RuntimeProcesses(directory, false, tool.exe).empty();
        if (!remaining) return 0;
        Sleep(100);
    }
    for (auto const& tool : background) {
        auto own = RuntimeProcesses(directory, false, tool.exe);
        if (own.empty()) continue;
        HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
        if (snapshot == INVALID_HANDLE_VALUE) return GetLastError();
        PROCESSENTRY32W entry{sizeof(entry)}; bool ambiguous = false;
        if (Process32FirstW(snapshot, &entry)) do {
            if (_wcsicmp(entry.szExeFile, tool.exe)) continue;
            if (std::none_of(own.begin(), own.end(), [&](auto const& p) { return p.pid == entry.th32ProcessID; })) ambiguous = true;
        } while (Process32NextW(snapshot, &entry));
        CloseHandle(snapshot);
        if (ambiguous) return ERROR_BUSY;
        HANDLE event = OpenEventW(EVENT_MODIFY_STATE, FALSE, tool.event);
        if (!event) return ERROR_NOT_READY;
        bool sent = SetEvent(event) != FALSE; CloseHandle(event);
        if (!sent) return GetLastError();
        for (int i = 0; i < 100 && !RuntimeProcesses(directory, false, tool.exe).empty(); ++i) Sleep(100);
        if (!RuntimeProcesses(directory, false, tool.exe).empty()) {
            // The upstream module interfaces use the same bounded fallback
            // after their exit event. Limit this to the four background-only
            // tools above; never apply it to an editor, Explorer or a browser.
            for (auto const& item : own) {
                HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | PROCESS_TERMINATE | SYNCHRONIZE, FALSE, item.pid);
                if (!process) { if (GetLastError() == ERROR_INVALID_PARAMETER) continue; return GetLastError(); }
                wchar_t image[32768]{}; DWORD length = 32768;
                FILETIME created{}, exited{}, kernel{}, user{};
                ULARGE_INTEGER stamp{};
                bool identity = QueryFullProcessImageNameW(process, 0, image, &length) &&
                    GetProcessTimes(process, &created, &exited, &kernel, &user);
                stamp.LowPart = created.dwLowDateTime; stamp.HighPart = created.dwHighDateTime;
                identity = identity && item.created && stamp.QuadPart == item.created && !_wcsicmp(image, item.image.c_str());
                DWORD code = 0;
                if (!identity) code = ERROR_INVALID_OWNER;
                else if (WaitForSingleObject(process, 0) == WAIT_TIMEOUT) {
                    if (!TerminateProcess(process, 0)) code = GetLastError();
                    else { ++g_backgroundForcedStops; if (WaitForSingleObject(process, 5000) != WAIT_OBJECT_0) code = ERROR_TIMEOUT; }
                }
                CloseHandle(process); if (code) return code;
            }
        }
    }
    return 0;
}
inline DWORD RuntimeLaunch(std::wstring const& exe, std::wstring const& args, bool wait = false, DWORD timeout = 15000) {
    if (!RuntimeFile(exe)) return ERROR_FILE_NOT_FOUND;
    std::wstring command = L"\"" + exe + L"\" " + args;
    auto at = exe.find_last_of(L"\\/"); auto directory = exe.substr(0, at);
    STARTUPINFOW startup{sizeof(startup)}; PROCESS_INFORMATION pi{};
    startup.dwFlags = STARTF_USESHOWWINDOW; startup.wShowWindow = SW_HIDE;
    if (!CreateProcessW(exe.c_str(), command.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW,
                        nullptr, directory.c_str(), &startup, &pi)) return GetLastError();
    DWORD result = ERROR_SUCCESS;
    if (wait) {
        DWORD state = WaitForSingleObject(pi.hProcess, timeout);
        if (state == WAIT_OBJECT_0) { if (!GetExitCodeProcess(pi.hProcess, &result)) result = GetLastError(); }
        else result = state == WAIT_TIMEOUT ? ERROR_TIMEOUT : GetLastError();
    }
    CloseHandle(pi.hThread); CloseHandle(pi.hProcess); return result;
}
inline DWORD StopPowerToysAt(std::wstring const& directory) {
    auto processes = RuntimeProcesses(directory + L"PowerToys.exe", true, L"PowerToys.exe");
    for (auto const& item : processes) {
        DWORD ready = SettlePowerToysAt(directory); if (ready) return ready;
        HANDLE process = OpenProcess(SYNCHRONIZE | PROCESS_QUERY_LIMITED_INFORMATION, FALSE, item.pid);
        if (!process) return GetLastError();
        wchar_t image[32768]{}; DWORD chars = 32768;
        if (!QueryFullProcessImageNameW(process, 0, image, &chars) || _wcsicmp(image, (directory + L"PowerToys.exe").c_str())) {
            CloseHandle(process); return ERROR_INVALID_OWNER;
        }
        struct Request { DWORD pid; bool sent; } request{item.pid, false};
        EnumWindows([](HWND hwnd, LPARAM lp) -> BOOL {
            auto& r = *reinterpret_cast<Request*>(lp); DWORD pid{}; GetWindowThreadProcessId(hwnd, &pid);
            wchar_t name[128]{}; GetClassNameW(hwnd, name, 128);
            if (pid == r.pid && !_wcsicmp(name, L"PToyTrayIconWindow")) {
                r.sent = PostMessageW(hwnd, WM_CLOSE, 0, 0) != FALSE;
                return FALSE;
            }
            return TRUE;
        }, reinterpret_cast<LPARAM>(&request));
        DWORD code = request.sent ? (WaitForSingleObject(process, 15000) == WAIT_OBJECT_0 ? 0 : ERROR_TIMEOUT) : ERROR_NOT_FOUND;
        // Preserve the terminated runner's process object/PID until late WinUI
        // children have attached their original OpenProcess(SYNCHRONIZE)
        // watcher. Releasing it earlier can turn their wait into an invalid
        // handle and leave the original child alive without its runner.
        if (!code) code = StopLatePowerChildren(directory);
        CloseHandle(process); if (code) return code;
    }
    return StopLatePowerChildren(directory);
}
inline constexpr wchar_t const* kIntegratedAdapterIds[] = {
    L"chrome-wheel-scroll-tabs", L"explorer-details-better-file-sizes", L"local@ydesk-control-center",
    L"taskbar-on-top", L"windows-11-start-menu-styler", L"windows-11-taskbar-styler"
};
inline bool KnownIntegratedAdapter(std::wstring const& id) {
    for (auto name : kIntegratedAdapterIds) if (id == name) return true;
    return false;
}
inline bool ExternalAdapterControllerRunning() {
    auto own = BundledAdapterDirectory();
    HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snapshot == INVALID_HANDLE_VALUE) return true; // Unknown ownership is not safe to duplicate.
    PROCESSENTRY32W entry{sizeof(entry)}; bool external = false;
    if (Process32FirstW(snapshot, &entry)) do {
        if (_wcsicmp(entry.szExeFile, L"windhawk.exe")) continue;
        HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, entry.th32ProcessID);
        wchar_t image[32768]{}; DWORD length = 32768;
        external = !process || !QueryFullProcessImageNameW(process, 0, image, &length) || !RuntimePathInside(image, own);
        if (process) CloseHandle(process);
        if (external) break;
    } while (Process32NextW(snapshot, &entry));
    CloseHandle(snapshot); return external;
}
inline int IntegratedAdapterState(std::wstring const& id) {
    if (!KnownIntegratedAdapter(id)) return -1;
    auto root = BundledAdapterDirectory(); if (root.empty()) return -1;
    auto path = root + L"Data\\Engine\\Mods\\" + id + L".ini";
    if (!RuntimeFile(path)) return -1;
    return !GetPrivateProfileIntW(L"Mod", L"Disabled", 1, path.c_str());
}
inline DWORD SetIntegratedAdapter(std::wstring const& id, bool enabled) {
    if (IntegratedAdapterState(id) < 0) return ERROR_FILE_NOT_FOUND;
    if (enabled && ExternalAdapterControllerRunning()) return ERROR_ALREADY_EXISTS;
    auto root = BundledAdapterDirectory();
    auto ini = root + L"Data\\Engine\\Mods\\" + id + L".ini";
    wchar_t oldDisabled[16]{}, oldStamp[64]{};
    GetPrivateProfileStringW(L"Mod", L"Disabled", L"1", oldDisabled, 16, ini.c_str());
    GetPrivateProfileStringW(L"Mod", L"SettingsChangeTime", L"", oldStamp, 64, ini.c_str());
    if (!WritePrivateProfileStringW(L"Mod", L"Disabled", enabled ? L"0" : L"1", ini.c_str())) return GetLastError();
    FILETIME ft{}; GetSystemTimeAsFileTime(&ft); ULARGE_INTEGER now{}; now.LowPart = ft.dwLowDateTime; now.HighPart = ft.dwHighDateTime;
    auto stamp = std::to_wstring(now.QuadPart / 10000000ull - 11644473600ull);
    if (!WritePrivateProfileStringW(L"Mod", L"SettingsChangeTime", stamp.c_str(), ini.c_str())) {
        DWORD error = GetLastError();
        WritePrivateProfileStringW(L"Mod", L"Disabled", oldDisabled, ini.c_str());
        WritePrivateProfileStringW(L"Mod", L"SettingsChangeTime", oldStamp[0] ? oldStamp : nullptr, ini.c_str());
        return error;
    }
    WritePrivateProfileStringW(nullptr, nullptr, nullptr, ini.c_str());
    return 0;
}
inline DWORD RunIntegratedRuntime(std::wstring const& action, std::wstring const& externalPowerToys = L"") {
    RuntimeGate gate; if (!gate.owned) return ERROR_TIMEOUT;
    auto pt = BundledPowerToysDirectory(), wh = BundledAdapterDirectory();
    if (action == L"stop-external-power") return externalPowerToys.empty() ? 0 : StopPowerToysAt(externalPowerToys);
    if (action == L"start-all") {
        DWORD power = RunIntegratedRuntime(L"start-power", externalPowerToys);
        bool active = false;
        for (auto id : kIntegratedAdapterIds) active = active || IntegratedAdapterState(id) == 1;
        DWORD adapters = active ? RunIntegratedRuntime(L"start-adapters", externalPowerToys) : 0;
        return power ? power : adapters;
    }
    if (action == L"stop-all") {
        DWORD adapters = wh.empty() ? 0 : RunIntegratedRuntime(L"stop-adapters", externalPowerToys);
        DWORD power = pt.empty() ? 0 : RunIntegratedRuntime(L"stop-power", externalPowerToys);
        return power ? power : adapters;
    }
    if (action == L"stop-power") return pt.empty() ? ERROR_FILE_NOT_FOUND : StopPowerToysAt(pt);
    if (action == L"stop-adapters") {
        if (wh.empty()) return ERROR_FILE_NOT_FOUND;
        // Upstream portable -exit addresses a shared window class. Never send
        // it unless the actual daemon belongs to this product directory.
        if (RuntimeProcesses(wh + L"windhawk.exe", true).empty()) return 0;
        if (ExternalAdapterControllerRunning()) return ERROR_ALREADY_EXISTS;
        return RuntimeLaunch(wh + L"windhawk.exe", L"-exit -wait -timeout 15000", true, 18000);
    }
    if (action == L"start-adapters") {
        if (wh.empty()) return ERROR_FILE_NOT_FOUND;
        if (ExternalAdapterControllerRunning()) return ERROR_ALREADY_EXISTS;
        if (!RuntimeProcesses(wh + L"windhawk.exe", true).empty()) return 0;
        DWORD error = RuntimeLaunch(wh + L"windhawk.exe", L"-tray-only");
        if (error) return error;
        Sleep(1000);
        return RuntimeProcesses(wh + L"windhawk.exe", true).empty() ? ERROR_PROCESS_ABORTED : 0;
    }
    bool enable = action.starts_with(L"enable:");
    if (enable || action.starts_with(L"disable:")) {
        auto id = action.substr(enable ? 7 : 8);
        int previous = IntegratedAdapterState(id);
        DWORD result = SetIntegratedAdapter(id, enable);
        if (result || !enable) return result;
        // Recursive named mutex ownership is supported, keeping the entire
        // preference + launch transaction serialized with stop/start actions.
        result = RunIntegratedRuntime(L"start-adapters", externalPowerToys);
        if (result) SetIntegratedAdapter(id, previous == 1);
        return result;
    }
    if (action == L"start-power" || action == L"takeover-power") {
        if (pt.empty()) return ERROR_FILE_NOT_FOUND;
        if (action == L"takeover-power" && !externalPowerToys.empty() && _wcsicmp(pt.c_str(), externalPowerToys.c_str())) {
            DWORD stopped = StopPowerToysAt(externalPowerToys); if (stopped) return stopped;
        }
        if (!RuntimeProcesses(pt + L"PowerToys.exe", true).empty()) return 0;
        // A stock Runner is single-instance. Report the existing external owner
        // instead of claiming our relocated runtime started when it did not.
        if (!externalPowerToys.empty() && _wcsicmp(pt.c_str(), externalPowerToys.c_str()) &&
            !RuntimeProcesses(externalPowerToys + L"PowerToys.exe", true).empty()) return ERROR_ALREADY_EXISTS;
        if (g_preparePowerRuntime) { DWORD prepared = g_preparePowerRuntime(pt); if (prepared) return prepared; }
        DWORD launched = RuntimeLaunch(pt + L"PowerToys.exe", L"");
        if (launched) return launched;
        for (int i = 0; i < 80; ++i) {
            auto running = RuntimeProcesses(pt + L"PowerToys.exe", true);
            if (!running.empty()) return SettlePowerToysAt(pt);
            Sleep(100);
        }
        return ERROR_TIMEOUT;
    }
    return ERROR_INVALID_PARAMETER;
}
inline bool IntegratedManagementEnabled() {
    return GetPrivateProfileIntW(L"runtime", L"manage", 0, SettingsPath().c_str()) != 0 && !BundledPowerToysDirectory().empty();
}
} // namespace ydesk
