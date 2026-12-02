// Read-only report of the installed providers YDesk works with (PowerToys, Windhawk): what is
// installed, which version, what is running, which modules/mods are enabled. Milestone 1 of
// PLANS/PROVIDER_INTEGRATION_2026-11-15.md. It reads the registry, the service manager, the
// process list and PowerToys' settings.json; it starts, stops and writes nothing.
//   ydesk.exe --providers <file>   writes the report as UTF-8 JSON
//   ProviderSummary()              one line each for the Settings page
#pragma once

#include <windows.h>
#include <shlobj.h>
#include <tlhelp32.h>
#include <winsvc.h>

#include <algorithm>
#include <map>
#include <string>
#include <vector>

namespace ydesk {

struct WindhawkMod {
    std::wstring id, version, include;
    bool enabled = false;
};
struct ProviderInfo {
    // PowerToys
    std::wstring ptDir, ptVersion, ptSettingsFile;
    bool ptRunner = false, ptSettingsReadable = false;
    size_t ptProcesses = 0;
    std::map<std::wstring, bool> ptEnabled;
    // Windhawk
    std::wstring whService = L"not installed", whServicePath;
    std::vector<WindhawkMod> whMods;
};

namespace provider_status_detail {

inline std::wstring Escape(std::wstring const& text) {
    std::wstring out;
    for (wchar_t c : text) {
        if (c == L'\\' || c == L'"') { out += L'\\'; out += c; }
        else if (c == L'\n') out += L"\\n";
        else if (c < 0x20) out += L' ';
        else out += c;
    }
    return out;
}
inline std::wstring Quote(std::wstring const& text) { return L"\"" + Escape(text) + L"\""; }

inline std::wstring RegString(HKEY key, wchar_t const* name) {
    wchar_t value[2048]{};
    DWORD size = sizeof(value);
    return RegGetValueW(key, nullptr, name, RRF_RT_REG_SZ, nullptr, value, &size) == ERROR_SUCCESS ? value : L"";
}
inline int RegDword(HKEY key, wchar_t const* name, int otherwise) {
    DWORD value = 0, size = sizeof(value);
    return RegGetValueW(key, nullptr, name, RRF_RT_REG_DWORD, nullptr, &value, &size) == ERROR_SUCCESS ? static_cast<int>(value) : otherwise;
}

inline std::wstring FileVersion(std::wstring const& path) {
    DWORD ignored = 0, size = GetFileVersionInfoSizeW(path.c_str(), &ignored);
    if (!size) return L"";
    std::vector<BYTE> data(size);
    if (!GetFileVersionInfoW(path.c_str(), 0, size, data.data())) return L"";
    VS_FIXEDFILEINFO* info = nullptr;
    UINT length = 0;
    if (!VerQueryValueW(data.data(), L"\\", reinterpret_cast<void**>(&info), &length) || !info) return L"";
    return std::to_wstring(HIWORD(info->dwFileVersionMS)) + L"." + std::to_wstring(LOWORD(info->dwFileVersionMS)) + L"." +
           std::to_wstring(HIWORD(info->dwFileVersionLS)) + L"." + std::to_wstring(LOWORD(info->dwFileVersionLS));
}

inline bool FileExists(std::wstring const& path) {
    DWORD a = GetFileAttributesW(path.c_str());
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}

inline std::wstring ReadUtf8File(std::wstring const& path) {
    HANDLE f = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f == INVALID_HANDLE_VALUE) return L"";
    LARGE_INTEGER size{};
    GetFileSizeEx(f, &size);
    std::string bytes(static_cast<size_t>(std::min<LONGLONG>(size.QuadPart, 4 << 20)), '\0');
    DWORD got = 0;
    ReadFile(f, bytes.data(), static_cast<DWORD>(bytes.size()), &got, nullptr);
    CloseHandle(f);
    bytes.resize(got);
    int n = MultiByteToWideChar(CP_UTF8, 0, bytes.data(), static_cast<int>(bytes.size()), nullptr, 0);
    std::wstring text(n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, bytes.data(), static_cast<int>(bytes.size()), text.data(), n);
    return text;
}

// The "enabled" object of PowerToys' settings.json: { "Name": true|false, ... }. Not a general JSON
// parser: only this flat object of booleans.
inline std::map<std::wstring, bool> EnabledModules(std::wstring const& json) {
    std::map<std::wstring, bool> result;
    size_t at = json.find(L"\"enabled\"");
    if (at == std::wstring::npos) return result;
    size_t open = json.find(L'{', at);
    if (open == std::wstring::npos) return result;
    size_t pos = open + 1;
    while (pos < json.size()) {
        size_t q1 = json.find(L'"', pos);
        size_t close = json.find(L'}', pos);
        if (close != std::wstring::npos && (q1 == std::wstring::npos || close < q1)) break;
        if (q1 == std::wstring::npos) break;
        size_t q2 = json.find(L'"', q1 + 1);
        if (q2 == std::wstring::npos) break;
        std::wstring name = json.substr(q1 + 1, q2 - q1 - 1);
        size_t colon = json.find(L':', q2);
        if (colon == std::wstring::npos) break;
        size_t v = json.find_first_not_of(L" \t\r\n", colon + 1);
        if (v == std::wstring::npos) break;
        if (json.compare(v, 4, L"true") == 0) { result[name] = true; pos = v + 4; }
        else if (json.compare(v, 5, L"false") == 0) { result[name] = false; pos = v + 5; }
        else break;  // (anything but a flat object of booleans: stop rather than guess)
    }
    return result;
}

}  // namespace provider_status_detail

// The key under "enabled" in PowerToys' settings.json for each YDesk tool id (productivity_tools.h).
// nullptr: the tool is not one module's switch (settings page / startup).
inline wchar_t const* PowerToysModuleKey(std::wstring const& toolId) {
    struct Pair { wchar_t const* tool; wchar_t const* module; };
    static constexpr Pair pairs[] = {
        {L"advanced-paste", L"AdvancedPaste"}, {L"text-extractor", L"TextExtractor"}, {L"color-picker", L"ColorPicker"},
        {L"quick-accent", L"QuickAccent"}, {L"always-on-top", L"AlwaysOnTop"}, {L"crop-thumbnail", L"CropAndLock"},
        {L"crop-reparent", L"CropAndLock"}, {L"crop-screenshot", L"CropAndLock"}, {L"grab-and-move", L"GrabAndMove"},
        {L"find-mouse", L"FindMyMouse"}, {L"mouse-highlighter", L"MouseHighlighter"}, {L"screen-ruler", L"Measure Tool"},
        {L"peek", L"Peek"}, {L"explorer-addons", L"File Explorer Preview"}, {L"file-locksmith", L"File Locksmith"},
        {L"image-resizer", L"Image Resizer"}, {L"new-plus", L"NewPlus"}, {L"power-rename", L"PowerRename"},
        {L"awake", L"Awake"}, {L"command-palette", L"CmdPal"}, {L"shortcut-guide", L"Shortcut Guide"},
        {L"environment", L"EnvironmentVariables"}, {L"registry-preview", L"RegistryPreview"}, {L"command-not-found", L"CmdNotFound"},
    };
    for (auto const& p : pairs) if (toolId == p.tool) return p.module;
    return nullptr;
}

// Whether PowerToys itself has the tool's module switched on: 1 on, 0 off, -1 unknown (no settings
// file, or the module is not listed). Reads one small file; nothing is written.
inline int ToolEnabledInPowerToys(std::wstring const& toolId) {
    auto key = PowerToysModuleKey(toolId);
    if (!key) return -1;
    wchar_t* local = nullptr;
    std::wstring path;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &local))) path = std::wstring(local) + L"\\Microsoft\\PowerToys\\settings.json";
    CoTaskMemFree(local);
    auto enabled = provider_status_detail::EnabledModules(provider_status_detail::ReadUtf8File(path));
    auto it = enabled.find(key);
    return it == enabled.end() ? -1 : (it->second ? 1 : 0);
}

// Reads everything; changes nothing. Safe to call from any thread, a few milliseconds.
inline ProviderInfo ReadProviders() {
    using namespace provider_status_detail;
    ProviderInfo info;
    for (HKEY root : {HKEY_CURRENT_USER, HKEY_LOCAL_MACHINE}) {
        HKEY uninstall{};
        if (RegOpenKeyExW(root, L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall", 0, KEY_READ | KEY_WOW64_64KEY, &uninstall) != ERROR_SUCCESS) continue;
        for (DWORD i = 0; info.ptDir.empty(); ++i) {
            wchar_t name[256]{};
            DWORD len = 256;
            if (RegEnumKeyExW(uninstall, i, name, &len, nullptr, nullptr, nullptr, nullptr) != ERROR_SUCCESS) break;
            HKEY entry{};
            if (RegOpenKeyExW(uninstall, name, 0, KEY_READ, &entry) != ERROR_SUCCESS) continue;
            auto display = RegString(entry, L"DisplayName"), where = RegString(entry, L"InstallLocation");
            RegCloseKey(entry);
            if (display.rfind(L"PowerToys", 0) == 0 && !where.empty()) {
                if (where.back() != L'\\') where += L'\\';
                if (FileExists(where + L"PowerToys.exe")) info.ptDir = where;
            }
        }
        RegCloseKey(uninstall);
        if (!info.ptDir.empty()) break;
    }
    if (!info.ptDir.empty()) info.ptVersion = FileVersion(info.ptDir + L"PowerToys.exe");
    if (HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0); snap != INVALID_HANDLE_VALUE) {
        PROCESSENTRY32W e{sizeof(e)};
        if (Process32FirstW(snap, &e)) do {
            std::wstring n = e.szExeFile;
            if (n.rfind(L"PowerToys", 0) == 0) {
                bool ownShim = false;
                if (n == L"PowerToys.exe") {
                    if (HANDLE p = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, e.th32ProcessID)) {
                        wchar_t img[MAX_PATH * 2]{}; DWORD sz = ARRAYSIZE(img);
                        if (QueryFullProcessImageNameW(p, 0, img, &sz)) {
                            std::wstring lower = img;
                            for (auto& ch : lower) ch = static_cast<wchar_t>(towlower(ch));
                            if (lower.find(L"\\ydesk\\modules\\") != std::wstring::npos) ownShim = true;
                        }
                        CloseHandle(p);
                    }
                }
                if (!ownShim) {
                    info.ptProcesses++;
                    if (n == L"PowerToys.exe") info.ptRunner = true;
                }
            }
        } while (Process32NextW(snap, &e));
        CloseHandle(snap);
    }
    wchar_t* local = nullptr;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &local))) info.ptSettingsFile = std::wstring(local) + L"\\Microsoft\\PowerToys\\settings.json";
    CoTaskMemFree(local);
    info.ptEnabled = EnabledModules(ReadUtf8File(info.ptSettingsFile));
    info.ptSettingsReadable = !info.ptEnabled.empty();

    if (SC_HANDLE scm = OpenSCManagerW(nullptr, nullptr, SC_MANAGER_CONNECT)) {
        if (SC_HANDLE svc = OpenServiceW(scm, L"Windhawk", SERVICE_QUERY_STATUS | SERVICE_QUERY_CONFIG)) {
            SERVICE_STATUS status{};
            if (QueryServiceStatus(svc, &status))
                info.whService = status.dwCurrentState == SERVICE_RUNNING ? L"running" : status.dwCurrentState == SERVICE_STOPPED ? L"stopped" : L"other";
            DWORD need = 0;
            QueryServiceConfigW(svc, nullptr, 0, &need);
            if (need) {
                std::vector<BYTE> buffer(need);
                auto* config = reinterpret_cast<QUERY_SERVICE_CONFIGW*>(buffer.data());
                if (QueryServiceConfigW(svc, config, need, &need) && config->lpBinaryPathName) info.whServicePath = config->lpBinaryPathName;
            }
            CloseServiceHandle(svc);
        }
        CloseServiceHandle(scm);
    }
    HKEY mods{};
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Windhawk\\Engine\\Mods", 0, KEY_READ | KEY_WOW64_64KEY, &mods) == ERROR_SUCCESS) {
        for (DWORD i = 0;; ++i) {
            wchar_t id[256]{};
            DWORD len = 256;
            if (RegEnumKeyExW(mods, i, id, &len, nullptr, nullptr, nullptr, nullptr) != ERROR_SUCCESS) break;
            HKEY mod{};
            if (RegOpenKeyExW(mods, id, 0, KEY_READ | KEY_WOW64_64KEY, &mod) != ERROR_SUCCESS) continue;
            info.whMods.push_back({id, RegString(mod, L"Version"), RegString(mod, L"Include"), RegDword(mod, L"Disabled", 0) == 0});
            RegCloseKey(mod);
        }
        RegCloseKey(mods);
    }
    return info;
}

inline std::wstring ProviderStatusReport(ProviderInfo const& info, std::wstring const& extra = L"") {
    using namespace provider_status_detail;
    auto yes = [](bool b) { return std::wstring(b ? L"true" : L"false"); };
    std::wstring json = L"{\n  \"powertoys\": {\n";
    json += L"    \"installed\": " + yes(!info.ptDir.empty()) + L",\n    \"path\": " + Quote(info.ptDir) + L",\n    \"version\": " + Quote(info.ptVersion) + L",\n";
    json += L"    \"runnerRunning\": " + yes(info.ptRunner) + L",\n    \"processCount\": " + std::to_wstring(info.ptProcesses) + L",\n";
    json += L"    \"settingsFile\": " + Quote(info.ptSettingsFile) + L",\n    \"settingsReadable\": " + yes(info.ptSettingsReadable) + L",\n    \"enabledModules\": {";
    bool first = true;
    for (auto const& [name, on] : info.ptEnabled) {
        json += (first ? L"\n      " : L",\n      ") + Quote(name) + L": " + yes(on);
        first = false;
    }
    json += L"\n    }\n  },\n  \"windhawk\": {\n    \"service\": " + Quote(info.whService) + L",\n    \"servicePath\": " + Quote(info.whServicePath) + L",\n    \"mods\": [";
    first = true;
    for (auto const& m : info.whMods) {
        json += (first ? L"\n      " : L",\n      ");
        json += L"{\"id\": " + Quote(m.id) + L", \"enabled\": " + yes(m.enabled) + L", \"version\": " + Quote(m.version) + L", \"include\": " + Quote(m.include) + L"}";
        first = false;
    }
    json += L"\n    ]\n  },\n" + extra + L"  \"note\": \"read-only report; nothing was started, stopped or written\"\n}\n";
    return json;
}

// Two lines for the Settings page. `zh`: Chinese.
inline std::wstring ProviderSummary(ProviderInfo const& info, bool zh) {
    size_t ptOn = 0, whOn = 0;
    for (auto const& [name, on] : info.ptEnabled) ptOn += on;
    for (auto const& m : info.whMods) whOn += m.enabled;
    std::wstring pt, wh;
    if (zh) {
        pt = info.ptDir.empty() ? L"PowerToys：未安装" : L"PowerToys " + info.ptVersion + (info.ptRunner ? L"：运行中，" : L"：未运行，") + std::to_wstring(ptOn) + L" 个模块已启用";
        wh = info.whService == L"not installed" ? L"Windhawk：未安装" : L"Windhawk：服务" + std::wstring(info.whService == L"running" ? L"运行中" : L"未运行") + L"，" + std::to_wstring(whOn) + L" 个模组已启用";
    } else {
        pt = info.ptDir.empty() ? L"PowerToys: not installed" : L"PowerToys " + info.ptVersion + (info.ptRunner ? L": running, " : L": not running, ") + std::to_wstring(ptOn) + L" modules enabled";
        wh = info.whService == L"not installed" ? L"Windhawk: not installed" : L"Windhawk: service " + info.whService + L", " + std::to_wstring(whOn) + L" mods enabled";
    }
    return pt + L"\n" + wh;
}

}  // namespace ydesk
