#pragma once

#include <windows.h>
#include <appmodel.h>
#include <psapi.h>
#include <tlhelp32.h>
#include <winrt/base.h>

#include <algorithm>
#include <string>
#include <vector>

namespace ydesk {

struct ProcessMemoryEntry {
    DWORD pid{};
    std::wstring image;
    SIZE_T privateBytes{}, workingSet{};
    bool packaged = false;
    bool measured = false;
};

// The product owns copies of the bundled executables below its install root.
// Windows Shell hosts are shared, and a signed package has its own identity.
inline std::vector<ProcessMemoryEntry> ReadProcessMemory(std::wstring const& installRoot, bool includePalette) {
    std::vector<ProcessMemoryEntry> result;
    HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snapshot == INVALID_HANDLE_VALUE) return result;
    winrt::handle processes{snapshot};
    DWORD session = 0;
    if (!ProcessIdToSessionId(GetCurrentProcessId(), &session)) return result;
    const auto pathPrefix = installRoot + L"\\";
    PROCESSENTRY32W item{sizeof(item)};
    for (BOOL more = Process32FirstW(processes.get(), &item); more; more = Process32NextW(processes.get(), &item)) {
        const DWORD pid = item.th32ProcessID;
        DWORD processSession = 0;
        if (!ProcessIdToSessionId(pid, &processSession) || processSession != session) continue;
        winrt::handle process{OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid)};
        if (!process) continue;
        wchar_t image[32768]{};
        DWORD count = ARRAYSIZE(image);
        if (!QueryFullProcessImageNameW(process.get(), 0, image, &count)) continue;
        const bool owned = count > pathPrefix.size() &&
            CompareStringOrdinal(image, static_cast<int>(pathPrefix.size()), pathPrefix.c_str(),
                                 static_cast<int>(pathPrefix.size()), TRUE) == CSTR_EQUAL;
        bool packaged = false;
        if (!owned && includePalette && !_wcsicmp(item.szExeFile, L"Microsoft.CmdPal.UI.exe")) {
            wchar_t family[128]{};
            UINT32 length = ARRAYSIZE(family);
            packaged = GetPackageFamilyName(process.get(), &length, family) == ERROR_SUCCESS &&
                !_wcsicmp(family, L"Microsoft.CommandPalette_8wekyb3d8bbwe");
        }
        if (!owned && !packaged) continue;
        PROCESS_MEMORY_COUNTERS_EX counters{};
        counters.cb = sizeof(counters);
        const bool measured = GetProcessMemoryInfo(process.get(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&counters),
                                                   sizeof(counters)) != FALSE;
        result.push_back({pid, item.szExeFile, counters.PrivateUsage, counters.WorkingSetSize, packaged, measured});
    }
    std::sort(result.begin(), result.end(), [](auto const& a, auto const& b) {
        if (a.packaged != b.packaged) return !a.packaged;
        if (a.privateBytes != b.privateBytes) return a.privateBytes > b.privateBytes;
        return a.pid < b.pid;
    });
    return result;
}

}  // namespace ydesk
