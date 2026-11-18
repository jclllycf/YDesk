// YDesk's entry points to the installed productivity providers. No copied provider
// implementation, synthetic shortcuts, clipboard inspection or resident polling.
#pragma once
#include <windows.h>
#include <tlhelp32.h>
#include <shellapi.h>
#include <shlobj.h>
#include <string>
#include <iterator>
#include "strings.h"
#include "integrated_runtime.h"
#include "provider_status.h"

namespace ydesk {
inline wchar_t const* ToolText(wchar_t const* en, wchar_t const* zh) {
    wchar_t language[32]{};
    GetPrivateProfileStringW(L"ui", L"language", L"en-US", language, 32, SettingsPath().c_str());
    return _wcsnicmp(language, L"zh", 2) == 0 ? zh : en;
}
struct ProductivityTool {
    wchar_t const *id, *en, *zh, *page, *event;
    int group; // 1 text, 2 windows/mouse, 3 files, 4 system
};
inline constexpr ProductivityTool kProductivityTools[] = {
    {L"advanced-paste", L"Advanced Paste", L"高级粘贴", L"AdvancedPaste", L"Local\\PowerToys_AdvancedPaste_ShowUI", 1},
    {L"text-extractor", L"Text Extractor", L"文本提取器", L"PowerOcr", L"Local\\PowerOCREvent-dc864e06-e1af-4ecc-9078-f98bee745e3a", 1},
    {L"color-picker", L"Color Picker", L"颜色选取器", L"ColorPicker", L"Local\\ShowColorPickerEvent-8c46be2a-3e05-4186-b56b-4ae986ef2525", 1},
    {L"quick-accent", L"Quick Accent", L"快速重音", L"PowerAccent", nullptr, 1},
    {L"always-on-top", L"Always On Top", L"置顶窗口", L"AlwaysOnTop", L"Local\\AlwaysOnTopPinEvent-892e0aa2-cfa8-4cc4-b196-ddeb32314ce8", 2},
    {L"crop-thumbnail", L"Crop And Lock: thumbnail", L"裁剪并锁定：缩略图", L"CropAndLock", L"Local\\PowerToysCropAndLockThumbnailEvent-1637be50-da72-46b2-9220-b32b206b2434", 2},
    {L"crop-reparent", L"Crop And Lock: reparent", L"裁剪并锁定：交互窗口", L"CropAndLock", L"Local\\PowerToysCropAndLockReparentEvent-6060860a-76a1-44e8-8d0e-6355785e9c36", 2},
    {L"crop-screenshot", L"Crop And Lock: screenshot", L"裁剪并锁定：截图", L"CropAndLock", L"Local\\PowerToysCropAndLockScreenshotEvent-ff077ab2-8360-4bd1-864a-637389d35593", 2},
    {L"grab-and-move", L"Grab And Move", L"抓取并移动", L"GrabAndMove", nullptr, 2},
    {L"find-mouse", L"Find My Mouse", L"查找鼠标", L"MouseUtils", L"Local\\FindMyMouseTriggerEvent-5a9dc5f4-1c74-4f2f-a66f-1b9b6a2f9b23", 2},
    {L"mouse-highlighter", L"Mouse Highlighter", L"鼠标突出显示", L"MouseUtils", L"Local\\MouseHighlighterTriggerEvent-1e3c9c3d-3fdf-4f9a-9a52-31c9b3c3a8f4", 2},
    {L"screen-ruler", L"Screen Ruler", L"屏幕标尺", L"MeasureTool", L"Local\\MeasureToolEvent-3d46745f-09b3-4671-a577-236be7abd199", 2},
    {L"peek", L"Peek (selected file)", L"速览（选中的文件）", L"Peek", L"Local\\ShowPeekEvent", 3},
    {L"explorer-addons", L"File Explorer add-ons", L"文件资源管理器加载项", L"PowerPreview", nullptr, 3},
    {L"file-locksmith", L"File Locksmith", L"文件解锁器", L"FileLocksmith", nullptr, 3},
    {L"image-resizer", L"Image Resizer", L"图像大小调整器", L"ImageResizer", nullptr, 3},
    {L"new-plus", L"New+", L"新建+", L"NewPlus", nullptr, 3},
    {L"power-rename", L"PowerRename", L"批量重命名", L"PowerRename", nullptr, 3},
    {L"awake", L"Awake", L"保持唤醒", L"Awake", nullptr, 4},
    {L"command-palette", L"Command Palette", L"命令面板", L"CmdPal", L"Local\\PowerToysCmdPal-ShowEvent-62336fcd-8611-4023-9b30-091a6af4cc5a", 4},
    {L"shortcut-guide", L"Shortcut Guide", L"快捷键指南", L"ShortcutGuide", L"Local\\ShortcutGuide-TriggerEvent-d4275ad3-2531-4d19-9252-c0becbd9b496", 4},
    {L"environment", L"Environment Variables", L"环境变量", L"EnvironmentVariables", L"Local\\PowerToysEnvironmentVariables-ShowEnvironmentVariablesEvent-1021f616-e951-4d64-b231-a8f972159978", 4},
    {L"registry-preview", L"Registry Preview", L"注册表预览", L"RegistryPreview", L"Local\\RegistryPreviewEvent-4C559468-F75A-4E7F-BC4F-9C9688316687", 4},
    {L"command-not-found", L"Command Not Found", L"找不到命令", L"CmdNotFound", nullptr, 4},
};
// Per YDesk tool: is its PowerToys module on, does its activation event exist right now (it does
// while the module's process is up), and what that means for pressing the tool. Read-only.
inline std::wstring ToolHealthJson(ProviderInfo const& info);  // (below, after the helpers it needs)
inline ProductivityTool const* FindProductivityTool(std::wstring const& id) {
    for (auto const& tool : kProductivityTools) if (id == tool.id) return &tool;
    return nullptr;
}
inline int ToolHealthState(ProductivityTool const& tool, ProviderInfo const& info, bool* eventPresent) {
    // 0 ready, 1 off in PowerToys, 2 PowerToys not running, 3 on, but no activation event (open its page)
    bool present = false;
    if (tool.event) {
        if (HANDLE e = OpenEventW(SYNCHRONIZE, FALSE, tool.event)) { present = true; CloseHandle(e); }
    }
    if (eventPresent) *eventPresent = present;
    if (info.ptDir.empty()) return 2;
    auto key = PowerToysModuleKey(tool.id);
    auto it = key ? info.ptEnabled.find(key) : info.ptEnabled.end();
    if (it != info.ptEnabled.end() && !it->second) return 1;
    if (!info.ptRunner) return 2;
    if (tool.event && !present) return 3;
    return 0;
}
inline std::wstring ToolHealthJson(ProviderInfo const& info) {
    static wchar_t const* const names[] = {L"ready", L"off in PowerToys", L"PowerToys not running", L"on, but its event is not up (module process not running)"};
    std::wstring json = L"  \"ydeskTools\": [";
    bool first = true;
    for (auto const& tool : kProductivityTools) {
        bool present = false;
        int state = ToolHealthState(tool, info, &present);
        auto key = PowerToysModuleKey(tool.id);
        json += (first ? L"\n    " : L",\n    ");
        json += L"{\"id\": \"" + std::wstring(tool.id) + L"\", \"module\": \"" + (key ? key : L"") + L"\", \"eventPresent\": " + (present ? L"true" : L"false") +
                L", \"health\": \"" + names[state] + L"\"}";
        first = false;
    }
    return json + L"\n  ],\n";
}
inline bool ProductivityEnabled() {
    return false;  // retired: Win+V stays Windows' own clipboard history; Advanced Paste is a YDesk module with its own shortcuts
}
inline std::wstring ToolRegistryString(HKEY key, wchar_t const* name) {
    wchar_t value[32768]{}; DWORD size = sizeof(value);
    return RegGetValueW(key, nullptr, name, RRF_RT_REG_SZ, nullptr, value, &size) == ERROR_SUCCESS ? value : L"";
}
inline bool ToolFileExists(std::wstring const& path) {
    DWORD attrs = GetFileAttributesW(path.c_str());
    return attrs != INVALID_FILE_ATTRIBUTES && !(attrs & FILE_ATTRIBUTE_DIRECTORY);
}
inline std::wstring ExternalPowerToysDirectory() {
    // Enumerate installer registration, including per-user and machine installs.
    for (HKEY root : {HKEY_CURRENT_USER, HKEY_LOCAL_MACHINE}) {
        HKEY uninstall{};
        if (RegOpenKeyExW(root, L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall", 0,
                          KEY_READ | KEY_WOW64_64KEY, &uninstall) != ERROR_SUCCESS) continue;
        for (DWORD i = 0;; ++i) {
            wchar_t name[256]{}; DWORD len = 256;
            if (RegEnumKeyExW(uninstall, i, name, &len, nullptr, nullptr, nullptr, nullptr) != ERROR_SUCCESS) break;
            HKEY entry{};
            if (RegOpenKeyExW(uninstall, name, 0, KEY_READ, &entry) != ERROR_SUCCESS) continue;
            auto display = ToolRegistryString(entry, L"DisplayName");
            auto path = ToolRegistryString(entry, L"InstallLocation");
            RegCloseKey(entry);
            if (display.starts_with(L"PowerToys") && !path.empty()) {
                if (path.back() != L'\\') path += L'\\';
                if (ToolFileExists(path + L"PowerToys.exe")) { RegCloseKey(uninstall); return path; }
            }
        }
        RegCloseKey(uninstall);
    }
    return {};
}
inline std::wstring PowerToysDirectory() {
    auto bundled = BundledPowerToysDirectory();
    if (!bundled.empty()) return bundled;
    return ExternalPowerToysDirectory();
}
inline bool ToolProcessRunning(std::wstring const& path) {
    HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snapshot == INVALID_HANDLE_VALUE) return false;
    PROCESSENTRY32W entry{sizeof(entry)}; bool found = false;
    if (Process32FirstW(snapshot, &entry)) do {
        if (_wcsicmp(entry.szExeFile, L"PowerToys.exe") != 0) continue;
        HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, entry.th32ProcessID);
        if (!process) continue;
        wchar_t full[32768]{}; DWORD len = 32768;
        found = QueryFullProcessImageNameW(process, 0, full, &len) && _wcsicmp(full, path.c_str()) == 0;
        CloseHandle(process);
        if (found) break;
    } while (Process32NextW(snapshot, &entry));
    CloseHandle(snapshot);
    return found;
}
inline bool StartToolProcess(std::wstring const& exe, std::wstring const& args = L"") {
    std::wstring command = L"\"" + exe + L"\" " + args;
    STARTUPINFOW startup{sizeof(startup)}; PROCESS_INFORMATION process{};
    startup.dwFlags = STARTF_USESHOWWINDOW; startup.wShowWindow = SW_SHOWNORMAL;
    if (!CreateProcessW(exe.c_str(), command.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW,
                        nullptr, nullptr, &startup, &process)) return false;
    AllowSetForegroundWindow(process.dwProcessId);
    CloseHandle(process.hThread); CloseHandle(process.hProcess);
    return true;
}
inline bool SignalProductivityEvent(wchar_t const* name) {
    HANDLE event = OpenEventW(EVENT_MODIFY_STATE, FALSE, name);
    if (!event) return false;
    AllowSetForegroundWindow(ASFW_ANY);
    bool ok = SetEvent(event) != FALSE;
    CloseHandle(event); return ok;
}
inline void ProductivityError(wchar_t const* en, wchar_t const* zh) {
    MessageBoxW(nullptr, ToolText(en, zh), L"YDesk", MB_OK | MB_ICONINFORMATION | MB_SETFOREGROUND);
}
// This runs in a short-lived helper, never the shell UI or hook thread. Starting
// the provider is serialized; normal activations only open an existing event.
inline int RunProductivityTool(std::wstring const& id, bool settings = false, bool quiet = false) {
    auto* tool = FindProductivityTool(id);
    if (!tool && id != L"startup" && id != L"settings") return ERROR_INVALID_PARAMETER;
    if (id == L"startup") quiet = true;
    // PowerToys itself has the module off: say so and open its settings page, instead of waiting
    // seconds for an event that will never exist (and possibly starting the runner for nothing).
    if (tool && !settings && ToolEnabledInPowerToys(id) == 0) {
        auto dir = PowerToysDirectory();
        if (!quiet) ProductivityError(L"This tool is turned off in PowerToys. YDesk opens its PowerToys settings page; switch it on there.",
                                      L"此工具在 PowerToys 中已关闭。YDesk 将打开其 PowerToys 设置页，请在那里启用。");
        if (!dir.empty()) StartToolProcess(dir + L"PowerToys.exe", L"--open-settings=" + std::wstring(tool->page));
        return ERROR_NOT_READY;
    }
    auto bundled = BundledPowerToysDirectory();
    bool bundledRunning = !bundled.empty() && ToolProcessRunning(bundled + L"PowerToys.exe");
    if (tool && tool->event && !settings && (bundled.empty() || bundledRunning) && SignalProductivityEvent(tool->event)) return 0;
    auto directory = PowerToysDirectory();
    if (directory.empty()) {
        if (!quiet) ProductivityError(L"PowerToys is not installed. Install it to use these tools.", L"未找到 PowerToys，请安装后使用这些工具。");
        return ERROR_FILE_NOT_FOUND;
    }
    auto exe = directory + L"PowerToys.exe";
    if (!bundled.empty() && !bundledRunning) {
        DWORD code = RunIntegratedRuntime(L"start-power", ExternalPowerToysDirectory());
        if (code) {
            if (!quiet) ProductivityError(code == ERROR_ALREADY_EXISTS ?
                L"The separately installed PowerToys is still running. Use Take over in YDesk Settings before starting the integrated runtime." : L"YDesk's productivity runtime could not start.",
                code == ERROR_ALREADY_EXISTS ? L"独立安装的 PowerToys 仍在运行。请在 YDesk 设置中接管后使用内置运行组件。" : L"YDesk 效率运行组件启动失败。");
            return code;
        }
    }
    if (settings || id == L"settings" || (tool && !tool->event)) {
        return StartToolProcess(exe, L"--open-settings=" + std::wstring(tool ? tool->page : L"Dashboard")) ? 0 : GetLastError();
    }
    if (tool && SignalProductivityEvent(tool->event)) return 0;
    HANDLE gate = CreateMutexW(nullptr, FALSE, L"Local\\YDesk.Productivity.Start");
    if (!gate) return GetLastError();
    DWORD wait = WaitForSingleObject(gate, 12000);
    if (wait != WAIT_OBJECT_0 && wait != WAIT_ABANDONED) { CloseHandle(gate); return ERROR_TIMEOUT; }
    bool started = ToolProcessRunning(exe) || StartToolProcess(exe);
    if (started && tool) {
        for (int i = 0; i < 80; ++i) {
            if (SignalProductivityEvent(tool->event)) { ReleaseMutex(gate); CloseHandle(gate); return 0; }
            Sleep(100);
        }
    }
    ReleaseMutex(gate); CloseHandle(gate);
    if (id == L"startup") return started ? 0 : ERROR_PROCESS_ABORTED;
    if (!quiet) {
        ProductivityError(L"This tool did not become available. Check that it is enabled in its settings; YDesk will open that page.",
                          L"此工具暂时不可用。请检查是否已启用，YDesk 将打开对应设置页。");
        StartToolProcess(exe, L"--open-settings=" + std::wstring(tool->page));
    }
    return ERROR_NOT_READY;
}
inline void LaunchProductivityTool(wchar_t const* id, bool settings = false) {
    wchar_t self[32768]{}; GetModuleFileNameW(nullptr, self, 32768);
    // IDs come only from our fixed catalog, never from a file or a command string.
    std::wstring args = settings ? L"--tool-settings " : L"--tool "; args += id;
    if (!StartToolProcess(self, args)) ProductivityError(L"Could not open the tool.", L"无法打开工具。");
}
inline void LaunchIntegratedAction(wchar_t const* action, bool quiet = false) {
    wchar_t self[32768]{}; GetModuleFileNameW(nullptr, self, 32768);
    if (!StartToolProcess(self, L"--runtime " + std::wstring(action) + (quiet ? L" --quiet" : L"")))
        ProductivityError(L"Could not start the runtime action.", L"无法执行运行组件操作。");
}
inline constexpr wchar_t kWheelModKey[] = L"Software\\Windhawk\\Engine\\Mods\\chrome-wheel-scroll-tabs";
inline int BrowserWheelState() { // -1 unavailable, 0 disabled, 1 enabled
    if (!BundledAdapterDirectory().empty()) return IntegratedAdapterState(L"chrome-wheel-scroll-tabs");
    DWORD disabled{}, size = sizeof(disabled);
    return RegGetValueW(HKEY_LOCAL_MACHINE, kWheelModKey, L"Disabled", RRF_RT_REG_DWORD | RRF_SUBKEY_WOW6464KEY,
                       nullptr, &disabled, &size) == ERROR_SUCCESS ? !disabled : -1;
}
inline bool SetBrowserWheelEnabled(bool enabled) {
    if (!BundledAdapterDirectory().empty()) return SetIntegratedAdapter(L"chrome-wheel-scroll-tabs", enabled) == 0;
    HKEY key{};
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, kWheelModKey, 0, KEY_QUERY_VALUE | KEY_SET_VALUE | KEY_WOW64_64KEY, &key) != ERROR_SUCCESS) return false;
    DWORD old{}, size = sizeof(old);
    if (RegQueryValueExW(key, L"Disabled", nullptr, nullptr, reinterpret_cast<BYTE*>(&old), &size) != ERROR_SUCCESS) { RegCloseKey(key); return false; }
    DWORD disabled = !enabled;
    FILETIME now{}; GetSystemTimeAsFileTime(&now);
    ULARGE_INTEGER time{}; time.LowPart = now.dwLowDateTime; time.HighPart = now.dwHighDateTime;
    DWORD stamp = static_cast<DWORD>(time.QuadPart / 10000000ULL - 11644473600ULL);
    bool ok = RegSetValueExW(key, L"Disabled", 0, REG_DWORD, reinterpret_cast<BYTE*>(&disabled), sizeof(disabled)) == ERROR_SUCCESS;
    if (ok && RegSetValueExW(key, L"SettingsChangeTime", 0, REG_DWORD, reinterpret_cast<BYTE*>(&stamp), sizeof(stamp)) != ERROR_SUCCESS) {
        RegSetValueExW(key, L"Disabled", 0, REG_DWORD, reinterpret_cast<BYTE*>(&old), sizeof(old)); ok = false;
    }
    RegCloseKey(key); return ok;
}
inline void RequestBrowserWheelEnabled(bool enabled) {
    if (!BundledAdapterDirectory().empty()) {
        auto action = std::wstring(enabled ? L"enable:" : L"disable:") + L"chrome-wheel-scroll-tabs";
        LaunchIntegratedAction(action.c_str()); return;
    }
    if (SetBrowserWheelEnabled(enabled)) return;
    if (BrowserWheelState() < 0) {
        ProductivityError(L"The browser tab wheel module is not installed.", L"未安装浏览器标签栏滚轮模块。");
        return;
    }
    // Installed Windhawk modules are machine settings. The only elevated command
    // is this fixed module's on/off value; UAC remains under the user's control.
    wchar_t self[32768]{}; GetModuleFileNameW(nullptr, self, 32768);
    SHELLEXECUTEINFOW request{sizeof(request)};
    request.lpVerb = L"runas"; request.lpFile = self;
    request.lpParameters = enabled ? L"--browser-wheel on" : L"--browser-wheel off";
    request.nShow = SW_HIDE;
    if (!ShellExecuteExW(&request) && GetLastError() != ERROR_CANCELLED)
        ProductivityError(L"Unable to change the browser wheel setting.", L"无法更改标签栏滚轮设置。");
}
} // namespace ydesk
