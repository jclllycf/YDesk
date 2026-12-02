// PowerToys.exe settings-redirect shim for YDesk's hosted PowerToys modules.
// Upstream modules invoke `<Parent>\PowerToys.exe --open-settings=<Module>` (via Common.UI.SettingsDeepLink,
// PowerOCR SettingsDeepLink, PowerRename MainWindow::OpenSettingsApp, or powertoys:// protocol).
// This tiny windowless redirector resolves the target module to its corresponding YDesk Settings page,
// dismisses any topmost tool overlay that would obscure Settings, and opens/focuses ydesk-settings.exe.
#include <windows.h>
#include <dwmapi.h>
#include <shellapi.h>
#include <shlobj.h>
#include <tlhelp32.h>

#include <string>

#include "../src/module_language_sync.h"

namespace {

std::wstring ExtractTargetModule() {
    int argc = 0;
    wchar_t** argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (!argv) return {};
    std::wstring target;
    for (int i = 1; i < argc; ++i) {
        std::wstring arg = argv[i];
        constexpr wchar_t kFlag[] = L"--open-settings=";
        if (_wcsnicmp(arg.c_str(), kFlag, ARRAYSIZE(kFlag) - 1) == 0) {
            target = arg.substr(ARRAYSIZE(kFlag) - 1);
            break;
        }
        if (_wcsicmp(arg.c_str(), L"--open-settings") == 0 && i + 1 < argc) {
            target = argv[++i];
            break;
        }
        if (_wcsnicmp(arg.c_str(), L"powertoys://", 12) == 0) {
            std::wstring rest = arg.substr(12);
            while (!rest.empty() && rest.back() == L'/') rest.pop_back();
            auto eq = rest.rfind(L'=');
            auto sl = rest.rfind(L'/');
            if (eq != std::wstring::npos) target = rest.substr(eq + 1);
            else if (sl != std::wstring::npos) target = rest.substr(sl + 1);
            else target = rest;
            break;
        }
    }
    LocalFree(argv);
    return target;
}

// Topmost overlays (Color Picker's AlwaysOnTop editor, Shortcut Guide's full-screen overlay, Screen Ruler)
// do not all close themselves when their gear button is pressed; send WM_CLOSE so YDesk Settings is unobstructed.
void DismissObstructingTopmostTool(int page) {
    wchar_t const* exeName = nullptr;
    if (page == 101) exeName = L"PowerToys.ColorPickerUI.exe";
    else if (page == 111) exeName = L"PowerToys.ShortcutGuide.exe";
    else if (page == 112) exeName = L"PowerToys.MeasureToolUI.exe";
    if (!exeName) return;

    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return;
    PROCESSENTRY32W pe{sizeof(pe)};
    for (BOOL more = Process32FirstW(snap, &pe); more; more = Process32NextW(snap, &pe)) {
        if (_wcsicmp(pe.szExeFile, exeName) != 0) continue;
        DWORD pid = pe.th32ProcessID;
        EnumWindows([](HWND hwnd, LPARAM lp) -> BOOL {
            DWORD wpid = 0;
            GetWindowThreadProcessId(hwnd, &wpid);
            if (wpid != static_cast<DWORD>(lp) || !IsWindowVisible(hwnd)) return TRUE;
            DWORD cloaked = 0;
            if (SUCCEEDED(DwmGetWindowAttribute(hwnd, DWMWA_CLOAKED, &cloaked, sizeof(cloaked))) && cloaked) return TRUE;
            if (GetWindowLongPtrW(hwnd, GWL_EXSTYLE) & WS_EX_TOPMOST) PostMessageW(hwnd, WM_CLOSE, 0, 0);
            return TRUE;
        }, static_cast<LPARAM>(pid));
    }
    CloseHandle(snap);
}

std::wstring LocateYDeskSettingsExe() {
    wchar_t self[MAX_PATH]{};
    GetModuleFileNameW(nullptr, self, MAX_PATH);
    std::wstring dir = self;
    // Expected at <YDeskRoot>\Modules\PowerToys\PowerToys.exe or <YDeskRoot>\Modules\ColorPicker\PowerToys.exe
    for (int up = 0; up < 4; ++up) {
        auto pos = dir.find_last_of(L'\\');
        if (pos == std::wstring::npos) break;
        dir.resize(pos);
        std::wstring candidate = dir + L"\\ydesk-settings.exe";
        if (GetFileAttributesW(candidate.c_str()) != INVALID_FILE_ATTRIBUTES) return candidate;
    }
    PWSTR local = nullptr;
    std::wstring fallback;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &local)) && local) {
        fallback = std::wstring(local) + L"\\Programs\\YDesk\\ydesk-settings.exe";
    }
    CoTaskMemFree(local);
    return fallback;
}

}  // namespace

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    std::wstring raw = ExtractTargetModule();
    int pageNum = ydesk::ResolveToolSettingsPage(raw);
    if (pageNum < 0) pageNum = 4;  // default to Tools pane
    std::wstring page = std::to_wstring(pageNum);

    DismissObstructingTopmostTool(pageNum);
    AllowSetForegroundWindow(ASFW_ANY);

    if (ydesk::FocusSettingsApp(page)) return 0;

    std::wstring exe = LocateYDeskSettingsExe();
    if (exe.empty() || GetFileAttributesW(exe.c_str()) == INVALID_FILE_ATTRIBUTES) return 1;
    std::wstring cmd = L"\"" + exe + L"\" " + page;
    STARTUPINFOW si{sizeof(si)};
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(exe.c_str(), cmd.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) return 1;
    AllowSetForegroundWindow(pi.dwProcessId);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return 0;
}
