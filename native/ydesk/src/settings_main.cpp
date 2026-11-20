// ydesk-settings.exe: YDesk Settings as an app of its own. It controls everything YDesk does: it reads and writes
// settings.ini (so it works with YDesk running or not), tells a running YDesk what changed so that it applies it
// live, and starts or restarts YDesk. One instance; `ydesk-settings.exe [page]` opens (or brings forward) it.
#include <windows.h>
#include <DispatcherQueue.h>
#include <shobjidl.h>

#include "settings_app.h"
#include "settings_panel.h"
#include "productivity_tools.h"

#include <winrt/Windows.System.h>

namespace {

HWND RunningDock() { return FindWindowW(ydesk::kDockWindowClass, nullptr); }

// A saved setting, to the running YDesk (its Dock window), which applies it live.
void TellYDesk(std::wstring const& key) {
    HWND dock = RunningDock();
    if (!dock) return;
    COPYDATASTRUCT data{ydesk::kSettingsKeyCopyData, static_cast<DWORD>(key.size() * sizeof(wchar_t)), const_cast<wchar_t*>(key.c_str())};
    SendMessageTimeoutW(dock, WM_COPYDATA, 0, reinterpret_cast<LPARAM>(&data), SMTO_ABORTIFHUNG, 3000, nullptr);
}

std::wstring YDeskPath() {
    std::wstring settings = ydesk::SettingsAppPath();
    settings.resize(settings.find_last_of(L'\\'));
    return settings + L"\\ydesk.exe";
}

void RestartYDesk() {
    std::wstring exe = YDeskPath();
    HWND dock = RunningDock();
    if (!dock) { ydesk::StartToolProcess(exe); return; }
    DWORD pid = 0; GetWindowThreadProcessId(dock, &pid);
    if (ydesk::StartToolProcess(exe, L"--after " + std::to_wstring(pid))) PostMessageW(dock, WM_CLOSE, 0, 0);
}

// Restart YDesk and Explorer together: the new YDesk waits for the old one, Explorer is relaunched by Windows.
void RestartYDeskAndExplorer() {
    RestartYDesk();
    Sleep(1200);
    wchar_t sys[MAX_PATH]{}; GetSystemDirectoryW(sys, MAX_PATH);
    ydesk::StartToolProcess(std::wstring(sys) + L"/taskkill.exe", L"/f /im explorer.exe");
}

}  // namespace

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int) {
    int argc = 0;
    wchar_t** argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    std::wstring page = argc > 1 && argv[1][0] != L'-' ? argv[1] : L"";
    LocalFree(argv);

    HANDLE single = CreateMutexW(nullptr, TRUE, L"Local\\YDesk.Settings");
    if (GetLastError() == ERROR_ALREADY_EXISTS) {  // already open: bring it forward (to the page)
        ydesk::FocusSettingsApp(page);
        return 0;
    }
    SetCurrentProcessExplicitAppUserModelID(L"YDesk.Settings");  // its own entry in the Dock and Apps

    winrt::init_apartment(winrt::apartment_type::single_threaded);
    DispatcherQueueOptions options{sizeof(options), DQTYPE_THREAD_CURRENT, DQTAT_COM_STA};
    winrt::Windows::System::DispatcherQueueController queue{nullptr};
    winrt::check_hresult(CreateDispatcherQueueController(options, reinterpret_cast<PDISPATCHERQUEUECONTROLLER*>(winrt::put_abi(queue))));
    int result = 0;
    try {
        winrt::Windows::UI::Composition::Compositor compositor;
        ydesk::Gpu gpu(compositor);
        ydesk::WallpaperSource wallpaper(gpu);
        wallpaper.Start();
        {
            ydesk::SettingsPanel panel(gpu, wallpaper, instance);
            panel.onChanged = [](std::wstring const& key) { TellYDesk(key); };
            panel.onRestart = [] { RestartYDesk(); };
            panel.onRestartAll = [] { RestartYDeskAndExplorer(); };
            panel.onEditApps = [] { if (HWND dock = RunningDock()) PostMessageW(dock, ydesk::kDockEditAppsMessage, 0, 0); };
            panel.onArrangeTray = [] { if (HWND dock = RunningDock()) PostMessageW(dock, ydesk::kDockArrangeTrayMessage, 0, 0); };
            panel.onHidden = [] { PostQuitMessage(0); };  // closing the window ends the app
            panel.Show(page);
            MSG msg;
            while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
                TranslateMessage(&msg);
                DispatchMessageW(&msg);
            }
        }
    } catch (winrt::hresult_error const& error) {
        ydesk::Log(L"YDesk Settings stopped: %08X", static_cast<unsigned>(error.code()));
        result = 1;
    }
    CloseHandle(single);
    return result;
}
