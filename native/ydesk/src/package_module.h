// Shell-extension tools (File Locksmith, Image Resizer, PowerRename, New+): the original signed sparse
// package is registered per user by ydesk-pkg.exe with YDesk's install directory as its external
// location, and removed when the user switches the tool off or uninstalls YDesk. Closing or restarting
// YDesk leaves it registered (Explorer is never touched by a restart). Every change is journaled in
// %LOCALAPPDATA%\YDesk\package-journal.jsonl.
#pragma once
#include "log.h"
#include "module_manager.h"
#include <appmodel.h>
#include <dwmapi.h>
#include <shellapi.h>
#include <string>

namespace ydesk {
// full: a complete package (no external location) with a launch URI that YDesk's chord opens (Command Palette).
struct PackageSpec { wchar_t const* id; wchar_t const* msix; wchar_t const* packageName; wchar_t const* launchUri = L""; };
inline constexpr PackageSpec kPackages[] = {
    {L"filelocksmith", L"FileLocksmithContextMenuPackage.msix", L"Microsoft.PowerToys.FileLocksmithContextMenu"},
    {L"imageresizer", L"ImageResizerContextMenuPackage.msix", L"Microsoft.PowerToys.ImageResizerContextMenu"},
    {L"powerrename", L"PowerRenameContextMenuPackage.msix", L"Microsoft.PowerToys.PowerRenameContextMenu"},
    {L"newplus", L"NewPlusPackage.msix", L"Microsoft.PowerToys.NewPlusContextMenu"},
    {L"cmdpal", L"CmdPal\\Microsoft.CmdPal.UI_0.13.13096.0_x64.msix", L"Microsoft.CommandPalette", L"x-cmdpal://"},
};

inline DWORD RunPkgTool(std::wstring const& tool, std::wstring const& args, std::wstring& output) {
    SECURITY_ATTRIBUTES sa{sizeof(sa), nullptr, TRUE};
    HANDLE r{}, w{};
    if (!CreatePipe(&r, &w, &sa, 0)) return 99;
    SetHandleInformation(r, HANDLE_FLAG_INHERIT, 0);
    STARTUPINFOW si{sizeof(si)}; si.dwFlags = STARTF_USESTDHANDLES; si.hStdOutput = w; si.hStdError = w;
    PROCESS_INFORMATION pi{};
    std::wstring command = L"\"" + tool + L"\" " + args;
    BOOL ok = CreateProcessW(nullptr, command.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi);
    CloseHandle(w);
    if (!ok) { CloseHandle(r); return 98; }
    char buf[512]; DWORD got; std::string text;
    while (ReadFile(r, buf, sizeof(buf) - 1, &got, nullptr) && got) text.append(buf, got);
    CloseHandle(r);
    WaitForSingleObject(pi.hProcess, 60000);
    DWORD code = 99; GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hThread); CloseHandle(pi.hProcess);
    output.assign(text.begin(), text.end());
    while (!output.empty() && (output.back() == L'\n' || output.back() == L'\r')) output.pop_back();
    return code;
}

class PackageModule : public Module {
public:
    PackageModule(PackageSpec spec, std::wstring title, std::wstring tool, std::wstring location) : m_spec(spec), m_title(std::move(title)), m_tool(std::move(tool)), m_location(std::move(location)) {}
    std::wstring Id() const override { return m_spec.id; }
    std::wstring Title() const override { return m_title; }
    bool Enable(std::wstring& error) override {
        std::wstring out;
        if (RunPkgTool(m_tool, L"status " + std::wstring(m_spec.packageName), out) == 0 && out.rfind(L"registered", 0) == 0) { m_registered = true; StartInBackground(); return true; }  // already registered: keep it
        std::wstring msix = m_location + L"\\" + m_spec.msix;
        if (GetFileAttributesW(msix.c_str()) == INVALID_FILE_ATTRIBUTES) { error = L"package file not installed"; return false; }
        std::wstring verb = *m_spec.launchUri ? L"install \"" + msix + L"\"" : L"register \"" + msix + L"\" \"" + m_location + L"\"";
        if (RunPkgTool(m_tool, verb, out) != 0) { error = L"registration failed: " + out; return false; }
        m_registered = true; StartInBackground(); return true;
    }
    void Disable() override {  // the user switched it off
        std::wstring out;
        RunPkgTool(m_tool, L"remove " + std::wstring(m_spec.packageName), out);
        m_registered = false;
    }
    void Shutdown() override {}  // YDesk exit/restart: stay registered
    std::wstring DefaultChord() const override { return *m_spec.launchUri ? L"Win+Alt+Space" : L""; }
    // Reopen the running Command Palette through its show event. The first use
    // without preloading activates the same package through its existing URI.
    void OnChord() override {
        if (!*m_spec.launchUri) return;
        AllowSetForegroundWindow(ASFW_ANY);
        if (HANDLE show = OpenEventW(EVENT_MODIFY_STATE, FALSE, kCmdPalShowEvent)) {
            RepairPaletteWindows();
            const bool sent = SetEvent(show) != FALSE;
            CloseHandle(show);
            if (sent) {
                Sleep(125);  // check once more after the resident window's layout
                RepairPaletteWindows();
                return;
            }
        }
        if (reinterpret_cast<INT_PTR>(ShellExecuteW(nullptr, L"open", m_spec.launchUri, nullptr, nullptr, SW_SHOWNORMAL)) <= 32) return;
        for (DWORD delay : {200u, 350u, 550u, 900u}) {
            Sleep(delay);
            if (RepairPaletteWindows(true)) break;
        }
    }
    static constexpr wchar_t kCmdPalShowEvent[] = L"Local\\PowerToysCmdPal-ShowEvent-62336fcd-8611-4023-9b30-091a6af4cc5a";
    // Start hidden only when the user opts into preloading.
    void StartInBackground() {
        if (!*m_spec.launchUri) return;
        wchar_t base[MAX_PATH]{}; GetEnvironmentVariableW(L"LOCALAPPDATA", base, MAX_PATH);
        std::wstring ini = std::wstring(base) + L"/YDesk/settings.ini";
        wchar_t value[8]{}; GetPrivateProfileStringW(m_spec.id, L"autostart", L"0", value, 8, ini.c_str());
        if (value[0] != L'1') return;
        if (HANDLE show = OpenEventW(SYNCHRONIZE, FALSE, kCmdPalShowEvent)) { CloseHandle(show); return; }  // already running
        std::wstring uri = std::wstring(m_spec.launchUri) + L"background";
        ShellExecuteW(nullptr, L"open", uri.c_str(), nullptr, nullptr, SW_HIDE);
    }
    ModuleState State() const override { return m_registered ? ModuleState::Running : ModuleState::Off; }
    std::wstring Detail() const override { return m_registered ? L"registered with Explorer" : L""; }

private:
    static bool RepairPaletteWindows(bool visibleOnly = false) {
        struct Search { bool visibleOnly; bool found = false; } search{visibleOnly};
        EnumWindows([](HWND window, LPARAM data) -> BOOL {
            HWND owner = GetWindow(window, GW_OWNER);
            auto ex = GetWindowLongPtrW(window, GWL_EXSTYLE);
            if (!owner || (ex & (WS_EX_TOOLWINDOW | WS_EX_TOPMOST)) != (WS_EX_TOOLWINDOW | WS_EX_TOPMOST)) return TRUE;
            wchar_t cls[48]{};
            if (!GetClassNameW(window, cls, ARRAYSIZE(cls)) || wcscmp(cls, L"WinUIDesktopWin32WindowClass")) return TRUE;
            DWORD pid = 0, ownerPid = 0;
            GetWindowThreadProcessId(window, &pid);
            GetWindowThreadProcessId(owner, &ownerPid);
            if (!pid || pid != ownerPid) return TRUE;
            HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
            if (!process) return TRUE;
            wchar_t family[96]{};
            UINT32 length = ARRAYSIZE(family);
            LONG status = GetPackageFamilyName(process, &length, family);
            CloseHandle(process);
            if (status != ERROR_SUCCESS || wcscmp(family, L"Microsoft.CommandPalette_8wekyb3d8bbwe")) return TRUE;

            auto& ctx = *reinterpret_cast<Search*>(data);
            if (ctx.visibleOnly) {
                DWORD cloaked = 0;
                if (!IsWindowVisible(window) || IsIconic(window) ||
                    (SUCCEEDED(DwmGetWindowAttribute(window, DWMWA_CLOAKED, &cloaked, sizeof(cloaked))) && cloaked)) return TRUE;
            }
            ctx.found = true;
            RECT full{}, clip{};
            if (!GetWindowRect(window, &full) || GetWindowRgnBox(window, &clip) != SIMPLEREGION) return TRUE;
            const LONG width = full.right - full.left, height = full.bottom - full.top;
            // The normal full and compact layouts span the window width.
            // Recover a stale rectangular sliver at the HWND's top-left.
            if (width >= 300 && height >= 120 && clip.left >= 0 && clip.top >= 0 &&
                clip.left <= width / 10 && clip.top <= height / 10 &&
                clip.right - clip.left <= width / 2 && clip.bottom - clip.top <= height / 8 &&
                !IsHungAppWindow(window) && SetWindowRgn(window, nullptr, IsWindowVisible(window)))
                Log(L"Command Palette: restored drawing after a stale window clip");
            return TRUE;
        }, reinterpret_cast<LPARAM>(&search));
        return search.found;
    }
    PackageSpec m_spec; std::wstring m_title, m_tool, m_location;
    bool m_registered{};
};
} // namespace ydesk
