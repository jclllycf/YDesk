#pragma once
#include <windows.h>
#include <tlhelp32.h>
#include <appmodel.h>
#include <shobjidl.h>
#include <optional>
#include <string>
#include <vector>

namespace ydesk {
namespace app_running_detail {
struct Handle {
    HANDLE value = nullptr;
    explicit Handle(HANDLE h) : value(h) {}
    ~Handle() { if (value && value != INVALID_HANDLE_VALUE) CloseHandle(value); }
    Handle(Handle const&) = delete;
    Handle& operator=(Handle const&) = delete;
};
inline bool Same(std::wstring const& left, std::wstring const& right) {
    return CompareStringOrdinal(left.c_str(), -1, right.c_str(), -1, TRUE) == CSTR_EQUAL;
}
inline std::wstring FullPath(std::wstring path) {
    for (auto& c : path) if (c == L'/') c = L'\\';
    if (path.starts_with(L"\\\\?\\UNC\\")) path = L"\\\\" + path.substr(8);
    else if (path.starts_with(L"\\\\?\\")) path.erase(0, 4);
    // Relative names, shell URLs and arbitrary desktop AppIDs cannot identify
    // a process by executable path. Never guess using only a basename.
    bool drive = path.size() > 3 && ((path[0] >= L'A' && path[0] <= L'Z') || (path[0] >= L'a' && path[0] <= L'z')) && path[1] == L':' && path[2] == L'\\';
    bool unc = path.size() > 3 && path[0] == L'\\' && path[1] == L'\\';
    if ((!drive && !unc) || path.find(L'"') != std::wstring::npos) return {};
    DWORD size = GetFullPathNameW(path.c_str(), 0, nullptr, nullptr);
    if (!size || size > 32768) return {};
    std::wstring full(size, L'\0');
    DWORD written = GetFullPathNameW(path.c_str(), size, full.data(), nullptr);
    if (!written || written >= size) return {};
    full.resize(written);
    // Resolve DOS short names when available without making file existence a
    // prerequisite (a fresh install may not yet have its target on disk).
    size = GetLongPathNameW(full.c_str(), nullptr, 0);
    if (size && size <= 32768) {
        std::wstring longName(size, L'\0');
        written = GetLongPathNameW(full.c_str(), longName.data(), size);
        if (written && written < size) { longName.resize(written); full = std::move(longName); }
    }
    return full;
}
inline bool Exited(HANDLE process) {
    DWORD code = STILL_ACTIVE;
    return GetExitCodeProcess(process, &code) && code != STILL_ACTIVE;
}
inline std::wstring PackagedTarget(std::wstring const& appId) {
    // Same read-only AppsFolder property already used by ResolveIconApp. The
    // UI caller owns its COM initialization. A missing Shell target is unknown,
    // not permission to scan unrelated protected processes or guess a name.
    IShellItem2* item = nullptr;
    std::wstring parsing = L"shell:AppsFolder\\" + appId;
    if (FAILED(SHCreateItemFromParsingName(parsing.c_str(), nullptr, IID_PPV_ARGS(&item)))) return {};
    constexpr PROPERTYKEY targetKey{{0xB9B4B3FC,0x2B51,0x4A42,{0xB5,0xD8,0x32,0x41,0x46,0xAF,0xCF,0x25}},2};
    wchar_t* value = nullptr;
    HRESULT result = item->GetString(targetKey, &value);
    std::wstring target = SUCCEEDED(result) && value ? FullPath(value) : std::wstring{};
    CoTaskMemFree(value);item->Release();
    // A shortcut target needs a separate resolver; treating its .lnk basename
    // as an executable would falsely report that the packaged app is closed.
    if (target.size() >= 4 && Same(target.substr(target.size()-4), L".lnk")) return {};
    return target;
}
} // namespace app_running_detail

// One read-only snapshot immediately before launching; never a polling loop.
// false means no matching same-session process was found conclusively. Unknown
// must suppress launch-only motion, rather than pretending the app is closed.
inline std::optional<bool> IsAppRunning(std::wstring const& executableAbsolutePath,
                                       std::wstring const& appId) {
    using namespace app_running_detail;
    const auto bang = appId.find(L'!');
    const bool packaged = bang != std::wstring::npos && bang > 0 && bang + 1 < appId.size();
    std::wstring target = FullPath(executableAbsolutePath);
    if (packaged && target.empty()) target = PackagedTarget(appId);
    if (target.empty()) return std::nullopt;
    const std::wstring basename = target.substr(target.find_last_of(L'\\') + 1);
    DWORD currentSession = 0;
    if (!ProcessIdToSessionId(GetCurrentProcessId(), &currentSession)) return std::nullopt;
    Handle snapshot(CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0));
    if (snapshot.value == INVALID_HANDLE_VALUE) return std::nullopt;
    PROCESSENTRY32W entry{}; entry.dwSize = sizeof(entry);
    if (!Process32FirstW(snapshot.value, &entry)) return std::nullopt;
    bool uncertain = false;
    do {
        if (!entry.th32ProcessID) continue;
        // Basename is only a prefilter. A positive result always needs complete
        // executable identity or the exact packaged application identity.
        if (!Same(entry.szExeFile, basename)) continue;
        DWORD session = 0;
        if (!ProcessIdToSessionId(entry.th32ProcessID, &session)) {
            if (GetLastError() != ERROR_INVALID_PARAMETER) uncertain = true;
            continue;
        }
        if (session != currentSession) continue;
        Handle process(OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, entry.th32ProcessID));
        if (!process.value) {
            if (GetLastError() != ERROR_INVALID_PARAMETER) uncertain = true;
            continue;
        }
        if (packaged) {
            UINT32 size = 0;
            LONG result = GetApplicationUserModelId(process.value, &size, nullptr);
            if (result == APPMODEL_ERROR_NO_APPLICATION) continue;
            if (result != ERROR_INSUFFICIENT_BUFFER || size <= 1 || size > 32768) {
                if (!Exited(process.value)) uncertain = true;
                continue;
            }
            std::wstring identity(size, L'\0');
            result = GetApplicationUserModelId(process.value, &size, identity.data());
            if (result == ERROR_SUCCESS) {
                identity.resize(wcslen(identity.c_str()));
                if (Same(identity, appId)) return true;
            } else if (result != APPMODEL_ERROR_NO_APPLICATION && !Exited(process.value)) uncertain = true;
        } else {
            DWORD size = 32768;
            std::wstring path(size, L'\0');
            if (QueryFullProcessImageNameW(process.value, 0, path.data(), &size)) {
                path.resize(size);
                if (Same(FullPath(path), target)) return true;
            } else if (!Exited(process.value)) uncertain = true;
        }
    } while (Process32NextW(snapshot.value, &entry));
    if (GetLastError() != ERROR_NO_MORE_FILES) uncertain = true;
    return uncertain ? std::optional<bool>{} : std::optional<bool>{false};
}

} // namespace ydesk
