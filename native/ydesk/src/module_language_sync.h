// Synchronizes YDesk's global UI language ([ui] language in settings.ini) to hosted PowerToys
// utilities (%LOCALAPPDATA%\Microsoft\PowerToys\language.json) and Command Palette
// (%LOCALAPPDATA%\Packages\Microsoft.CommandPalette_8wekyb3d8bbwe\LocalState\settings.json),
// and maps PowerToys --open-settings names to YDesk Settings tool pages.
#pragma once

#include <windows.h>
#include <appmodel.h>
#include <dwmapi.h>
#include <shellapi.h>
#include <shlobj.h>
#include <tlhelp32.h>

#include <cwctype>
#include <string>
#include <vector>

#include "json_patch.h"
#include "log.h"
#include "module_catalog.h"
#include "package_module.h"
#include "productivity_tools.h"
#include "settings_app.h"
#include "strings.h"

namespace ydesk {

inline std::wstring NormalizeSettingsLookupKey(std::wstring text) {
    std::wstring out;
    out.reserve(text.size());
    for (wchar_t ch : text) {
        if (iswalnum(ch)) out.push_back(static_cast<wchar_t>(towlower(ch)));
    }
    return out;
}

// Maps a YDesk tool id, PowerToys SettingsWindow enum name, or --open-settings key
// to the numeric page index used by SettingsPanel (-1 if unrecognized).
inline int ResolveToolSettingsPage(std::wstring const& raw) {
    if (raw.empty()) return -1;
    std::wstring key = NormalizeSettingsLookupKey(raw);
    if (key.empty()) return -1;

    if (key == L"general") return 0;
    if (key == L"appearance") return 1;
    if (key == L"dock") return 2;
    if (key == L"statusbar") return 3;
    if (key == L"tools" || key == L"dashboard" || key == L"overview" || key == L"opensettings") return 4;

    if (key == L"awake") return 100;
    if (key == L"colorpicker") return 101;
    if (key == L"peek") return 400;
    if (key == L"classicmenu") return 500;
    if (key == L"windowarrange") return 510;
    if (key == L"folderpicker") return 520;
    if (key == L"resredirect") return 530;
    if (key == L"filesizes") return 540;

    // Catalog modules: page = 102 + index in kCatalog.
    for (size_t i = 0; i < std::size(kCatalog); ++i) {
        if (key == NormalizeSettingsLookupKey(kCatalog[i].id) ||
            key == NormalizeSettingsLookupKey(kCatalog[i].en)) {
            return 102 + static_cast<int>(i);
        }
    }
    // Upstream PowerToys SettingsWindow aliases -> kCatalog ids.
    struct Alias { wchar_t const* alias; wchar_t const* targetId; };
    static constexpr Alias kAliases[] = {
        {L"powerocr", L"textextractor"},
        {L"textextractor", L"textextractor"},
        {L"poweraccent", L"quickaccent"},
        {L"quickaccent", L"quickaccent"},
        {L"measuretool", L"measure"},
        {L"screenruler", L"measure"},
        {L"mouseutils", L"findmymouse"},
        {L"findmymouse", L"findmymouse"},
        {L"mousehighlighter", L"mousehighlighter"},
        {L"environmentvariables", L"envvars"},
        {L"fileexplorer", L"fileexplorer"},
        {L"powerpreview", L"fileexplorer"},
        {L"fileexplorerpreview", L"fileexplorer"},
    };
    for (auto const& a : kAliases) {
        if (key == a.alias) {
            for (size_t i = 0; i < std::size(kCatalog); ++i) {
                if (std::wstring_view(kCatalog[i].id) == a.targetId) return 102 + static_cast<int>(i);
            }
        }
    }

    // Package modules: page = 200 + index in kPackages.
    static constexpr wchar_t const* kPkgAliases[] = {
        L"filelocksmith", L"imageresizer", L"powerrename", L"newplus", L"cmdpal"
    };
    for (size_t i = 0; i < std::size(kPackages) && i < std::size(kPkgAliases); ++i) {
        if (key == NormalizeSettingsLookupKey(kPackages[i].id) || key == kPkgAliases[i]) {
            return 200 + static_cast<int>(i);
        }
    }
    if (key == L"commandpalette") return 204;

    return -1;
}

namespace lang_sync_detail {

inline std::string ReadFileBytes(std::wstring const& path) {
    HANDLE f = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f == INVALID_HANDLE_VALUE) return {};
    std::string out;
    char buf[4096];
    DWORD got = 0;
    while (ReadFile(f, buf, sizeof(buf), &got, nullptr) && got) out.append(buf, got);
    CloseHandle(f);
    return out;
}

inline bool WriteFileAtomic(std::wstring const& path, std::string const& content) {
    auto slash = path.find_last_of(L'\\');
    if (slash != std::wstring::npos) {
        for (size_t i = path.find(L'\\', 3); i != std::wstring::npos && i <= slash; i = path.find(L'\\', i + 1))
            CreateDirectoryW(path.substr(0, i).c_str(), nullptr);
        CreateDirectoryW(path.substr(0, slash).c_str(), nullptr);
    }
    std::wstring tmp = path + L".ydesk.tmp";
    HANDLE f = CreateFileW(tmp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f == INVALID_HANDLE_VALUE) return false;
    DWORD written = 0;
    bool ok = WriteFile(f, content.data(), static_cast<DWORD>(content.size()), &written, nullptr) && written == content.size();
    CloseHandle(f);
    if (!ok) { DeleteFileW(tmp.c_str()); return false; }
    if (!MoveFileExW(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        DeleteFileW(tmp.c_str());
        return false;
    }
    return true;
}

inline std::string ReadJsonStringField(std::string const& json, char const* key) {
    std::string needle = std::string("\"") + key + "\"";
    size_t pos = json.find(needle);
    if (pos == std::string::npos) return {};
    pos = json.find(':', pos + needle.size());
    if (pos == std::string::npos) return {};
    ++pos;
    while (pos < json.size() && (json[pos] == ' ' || json[pos] == '\t' || json[pos] == '\r' || json[pos] == '\n')) ++pos;
    if (pos >= json.size() || json[pos] != '"') return {};
    ++pos;
    std::string val;
    while (pos < json.size() && json[pos] != '"') {
        if (json[pos] == '\\' && pos + 1 < json.size()) ++pos;
        val.push_back(json[pos++]);
    }
    return val;
}

inline bool WindowVisibleUncloaked(HWND hwnd) {
    if (!hwnd || !IsWindowVisible(hwnd)) return false;
    DWORD cloaked = 0;
    if (SUCCEEDED(DwmGetWindowAttribute(hwnd, DWMWA_CLOAKED, &cloaked, sizeof(cloaked))) && cloaked) return false;
    RECT rc{};
    return GetWindowRect(hwnd, &rc) && (rc.right - rc.left) > 8 && (rc.bottom - rc.top) > 8;
}

struct CmdPalWinState {
    DWORD pid = 0;
    bool mainVisible = false;
    bool settingsVisible = false;
};

inline CmdPalWinState InspectProcessWindows(DWORD targetPid, bool checkCmdPalTitles) {
    CmdPalWinState state{targetPid, false, false};
    EnumWindows([](HWND hwnd, LPARAM lp) -> BOOL {
        auto* s = reinterpret_cast<CmdPalWinState*>(lp);
        DWORD pid = 0;
        GetWindowThreadProcessId(hwnd, &pid);
        if (pid != s->pid || !WindowVisibleUncloaked(hwnd)) return TRUE;
        wchar_t title[256]{};
        GetWindowTextW(hwnd, title, ARRAYSIZE(title));
        std::wstring t = title;
        if (t.find(L"Settings") != std::wstring::npos || t.find(L"设置") != std::wstring::npos) s->settingsVisible = true;
        else s->mainVisible = true;
        return TRUE;
    }, reinterpret_cast<LPARAM>(&state));
    (void)checkCmdPalTitles;
    return state;
}

inline void RecycleIdlePowerToysUiHelpers() {
    static constexpr wchar_t const* kHelpers[] = {
        L"PowerToys.ColorPickerUI.exe",
        L"PowerToys.Peek.UI.exe",
        L"PowerToys.PowerOCR.exe",
        L"PowerToys.AdvancedPaste.exe",
        L"PowerToys.ShortcutGuide.exe",
        L"PowerToys.MeasureToolUI.exe",
        L"PowerToys.PowerAccent.exe",
    };
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return;
    PROCESSENTRY32W pe{sizeof(pe)};
    for (BOOL more = Process32FirstW(snap, &pe); more; more = Process32NextW(snap, &pe)) {
        bool match = false;
        for (auto* name : kHelpers) if (!_wcsicmp(pe.szExeFile, name)) { match = true; break; }
        if (!match) continue;
        auto ws = InspectProcessWindows(pe.th32ProcessID, false);
        if (ws.mainVisible || ws.settingsVisible) continue;  // never close a window the user has open
        if (HANDLE h = OpenProcess(PROCESS_TERMINATE | SYNCHRONIZE, FALSE, pe.th32ProcessID)) {
            TerminateProcess(h, 0);
            WaitForSingleObject(h, 1500);
            CloseHandle(h);
        }
    }
    CloseHandle(snap);
}

inline constexpr wchar_t kCmdPalFamily[] = L"Microsoft.CommandPalette_8wekyb3d8bbwe";
inline constexpr wchar_t kCmdPalExit[] = L"Local\\PowerToysCmdPal-ExitEvent-eb73f6be-3f22-4b36-aee3-62924ba40bfd";

inline std::wstring CmdPalPackage() {
    UINT32 count = 0, length = 0;
    if (GetPackagesByPackageFamily(kCmdPalFamily, &count, nullptr, &length, nullptr) != ERROR_INSUFFICIENT_BUFFER || !count) return {};
    std::vector<PWSTR> names(count);
    std::vector<wchar_t> buffer(length);
    if (GetPackagesByPackageFamily(kCmdPalFamily, &count, names.data(), &length, buffer.data()) != ERROR_SUCCESS) return {};
    for (UINT32 i = 0; i < count; ++i) {
        std::wstring name = names[i];
        if (name.find(L"__") != std::wstring::npos) return name;
    }
    return {};
}

inline std::vector<DWORD> CmdPalProcesses() {
    std::vector<DWORD> processes;
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return processes;
    DWORD session = 0;
    ProcessIdToSessionId(GetCurrentProcessId(), &session);
    PROCESSENTRY32W entry{sizeof(entry)};
    for (BOOL more = Process32FirstW(snap, &entry); more; more = Process32NextW(snap, &entry)) {
        if (_wcsicmp(entry.szExeFile, L"Microsoft.CmdPal.UI.exe") != 0) continue;
        DWORD targetSession = 0;
        if (ProcessIdToSessionId(entry.th32ProcessID, &targetSession) && targetSession == session)
            processes.push_back(entry.th32ProcessID);
    }
    CloseHandle(snap);
    return processes;
}

inline bool ExitCmdPal(std::vector<DWORD> const& processes) {
    if (processes.empty()) return true;
    std::vector<HANDLE> active;
    for (auto pid : processes) if (auto process = OpenProcess(SYNCHRONIZE, FALSE, pid)) active.push_back(process);
    auto exit = OpenEventW(EVENT_MODIFY_STATE, FALSE, kCmdPalExit);
    bool accepted = exit && SetEvent(exit);
    if (exit) CloseHandle(exit);
    for (auto process : active) {
        if (accepted && WaitForSingleObject(process, 2500) != WAIT_OBJECT_0) accepted = false;
        CloseHandle(process);
    }
    return accepted && CmdPalProcesses().empty();
}

inline bool WarmCmdPalResources() {
    if (reinterpret_cast<INT_PTR>(ShellExecuteW(nullptr, L"open", L"x-cmdpal://background", nullptr, nullptr, SW_HIDE)) <= 32) return false;
    // The Exit event is registered after application initialization. Recycling
    // after this signal lets the next window load the new WinUI resources.
    for (unsigned attempt = 0; attempt < 80; ++attempt) {
        auto ready = OpenEventW(SYNCHRONIZE, FALSE, kCmdPalExit);
        if (ready) {
            CloseHandle(ready);
            auto processes = CmdPalProcesses();
            if (!processes.empty()) return ExitCmdPal(processes);
        }
        Sleep(100);
    }
    return false;
}

}  // namespace lang_sync_detail

inline std::wstring ConfiguredUiLanguageTag() {
    wchar_t language[32]{};
    GetPrivateProfileStringW(L"ui", L"language", L"en-US", language, ARRAYSIZE(language), SettingsPath().c_str());
    return _wcsnicmp(language, L"zh", 2) == 0 ? L"zh-CN" : L"en-US";
}

inline void SyncModuleLanguages(bool restartIfChanged = true) {
    if (SettingsLab()) return;
    HANDLE mutex = CreateMutexW(nullptr, FALSE, L"Local\\YDesk.ModuleLanguageSync");
    if (!mutex) return;
    DWORD wait = WaitForSingleObject(mutex, 10000);
    if (wait != WAIT_OBJECT_0 && wait != WAIT_ABANDONED) { CloseHandle(mutex); return; }
    struct Release { HANDLE value; ~Release() { ReleaseMutex(value); CloseHandle(value); } } release{mutex};
    PWSTR known = nullptr;
    if (FAILED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &known)) || !known) return;
    std::wstring local = known;
    CoTaskMemFree(known);

    std::wstring tagW = ConfiguredUiLanguageTag();
    std::string tag = tagW == L"zh-CN" ? "zh-CN" : "en-US";

    // 1. PowerToys modules (%LOCALAPPDATA%\Microsoft\PowerToys\language.json)
    std::wstring ptLangPath = local + L"\\Microsoft\\PowerToys\\language.json";
    std::string ptExisting = lang_sync_detail::ReadFileBytes(ptLangPath);
    if (lang_sync_detail::ReadJsonStringField(ptExisting, "language") != tag) {
        std::string desired = "{\"language\":\"" + tag + "\"}";
        if (lang_sync_detail::WriteFileAtomic(ptLangPath, desired)) {
            Log(L"Language sync: updated PowerToys language.json -> %ls", tagW.c_str());
            if (restartIfChanged) lang_sync_detail::RecycleIdlePowerToysUiHelpers();
        }
    }

    // 2. Command Palette (%LOCALAPPDATA%\Packages\Microsoft.CommandPalette_8wekyb3d8bbwe\LocalState\settings.json)
    std::wstring package = lang_sync_detail::CmdPalPackage();
    if (package.empty()) return;
    std::wstring cmdPalSettings = local + L"\\Packages\\" + lang_sync_detail::kCmdPalFamily + L"\\LocalState\\settings.json";
    std::string cpJson = lang_sync_detail::ReadFileBytes(cmdPalSettings);
    if (cpJson.empty()) return;
    // Command Palette 0.13 normalizes the manifest language to its MUI
    // culture. Its Settings UI writes zh-Hans-CN for Simplified Chinese.
    std::wstring locale = tagW == L"zh-CN" ? L"zh-Hans-CN" : L"en-US";
    std::string desiredRaw = tagW == L"zh-CN" ? "\"zh-Hans-CN\"" : "\"en-US\"";
    std::string currentRaw;
    bool configured = JsonReadRootProperty(cpJson, "Language", currentRaw) && currentRaw == desiredRaw;
    auto stamp = (std::filesystem::path(SettingsPath()).parent_path() / L"cmdpal-language.ini").wstring();
    wchar_t applied[128]{};
    GetPrivateProfileStringW(L"resources", package.c_str(), L"", applied, ARRAYSIZE(applied), stamp.c_str());
    if (configured && locale == applied) return;

    auto running = lang_sync_detail::CmdPalProcesses();
    if (!restartIfChanged && !running.empty()) return;
    bool reopenSettings = false, reopenMain = false;
    for (auto pid : running) {
        auto state = lang_sync_detail::InspectProcessWindows(pid, true);
        reopenSettings |= state.settingsVisible;
        reopenMain |= state.mainVisible;
    }
    if (!lang_sync_detail::ExitCmdPal(running)) {
        Log(L"Language sync: Command Palette has not exited; leaving its settings intact");
        return;
    }
    cpJson = lang_sync_detail::ReadFileBytes(cmdPalSettings);  // include changes saved on exit
    bool saved = !cpJson.empty() && JsonPatchRootProperty(cpJson, "Language", desiredRaw) &&
        lang_sync_detail::WriteFileAtomic(cmdPalSettings, cpJson);
    bool refreshed = saved && restartIfChanged && lang_sync_detail::WarmCmdPalResources();
    if (refreshed) {
        WritePrivateProfileStringW(L"resources", package.c_str(), locale.c_str(), stamp.c_str());
        Log(L"Language sync: refreshed Command Palette resources for %ls", locale.c_str());
    } else if (saved && restartIfChanged) {
        Log(L"Language sync: saved Command Palette %ls; the resource refresh did not finish", locale.c_str());
    }
    if (!running.empty() && restartIfChanged) {
        wchar_t const* uri = reopenSettings ? L"x-cmdpal://settings" : reopenMain ? L"x-cmdpal://" : L"x-cmdpal://background";
        ShellExecuteW(nullptr, L"open", uri, nullptr, nullptr, reopenSettings || reopenMain ? SW_SHOWNORMAL : SW_HIDE);
    }
}

// Registers per-user powertoys:// protocol handler pointing to YDesk's shim when no standalone
// PowerToys installation owns it, so preview-pane and Command Palette PowerToys extension links route to YDesk Settings.
inline void EnsurePowerToysProtocolShim(std::wstring const& shimExe) {
    if (SettingsLab() || GetFileAttributesW(shimExe.c_str()) == INVALID_FILE_ATTRIBUTES) return;
    if (!ExternalPowerToysDirectory().empty()) return;  // respect an installed standalone PowerToys
    std::wstring cmd = L"\"" + shimExe + L"\" \"%1\"";
    HKEY key = nullptr;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, L"Software\\Classes\\powertoys", 0, nullptr, 0, KEY_SET_VALUE, nullptr, &key, nullptr) == ERROR_SUCCESS) {
        wchar_t const* desc = L"URL:YDesk PowerToys Settings Redirect";
        RegSetValueExW(key, nullptr, 0, REG_SZ, reinterpret_cast<BYTE const*>(desc), static_cast<DWORD>((wcslen(desc) + 1) * sizeof(wchar_t)));
        wchar_t const* empty = L"";
        RegSetValueExW(key, L"URL Protocol", 0, REG_SZ, reinterpret_cast<BYTE const*>(empty), sizeof(wchar_t));
        RegCloseKey(key);
    }
    if (RegCreateKeyExW(HKEY_CURRENT_USER, L"Software\\Classes\\powertoys\\shell\\open\\command", 0, nullptr, 0, KEY_SET_VALUE, nullptr, &key, nullptr) == ERROR_SUCCESS) {
        RegSetValueExW(key, nullptr, 0, REG_SZ, reinterpret_cast<BYTE const*>(cmd.c_str()), static_cast<DWORD>((cmd.size() + 1) * sizeof(wchar_t)));
        RegCloseKey(key);
    }
}

}  // namespace ydesk
