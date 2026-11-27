// ydesk-settings.exe: YDesk Settings as an app of its own. It controls everything YDesk does: it reads and writes
// settings.ini (so it works with YDesk running or not), tells a running YDesk what changed so that it applies it
// live, and starts or restarts YDesk. One instance; `ydesk-settings.exe [page]` opens (or brings forward) it.
#include <windows.h>
#include <DispatcherQueue.h>
#include <shobjidl.h>
#include <tlhelp32.h>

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

bool ExplorerRunning() {
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return true;
    PROCESSENTRY32W e{sizeof(e)}; bool found = false;
    for (BOOL ok = Process32FirstW(snap, &e); ok && !found; ok = Process32NextW(snap, &e)) found = !_wcsicmp(e.szExeFile, L"explorer.exe");
    CloseHandle(snap);
    return found;
}

// Restart Explorer, then YDesk. Windows does not always start the shell again after it is ended (it did not here, which
// left a black desktop), so Explorer is started explicitly; YDesk restarts only once the new shell is up.
void RestartYDeskAndExplorer() {
    wchar_t sys[MAX_PATH]{}, win[MAX_PATH]{};
    GetSystemDirectoryW(sys, MAX_PATH); GetWindowsDirectoryW(win, MAX_PATH);
    std::wstring command = L"\"" + std::wstring(sys) + L"\\taskkill.exe\" /f /im explorer.exe";
    STARTUPINFOW si{sizeof(si)}; PROCESS_INFORMATION pi{};
    if (CreateProcessW(nullptr, command.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) {
        WaitForSingleObject(pi.hProcess, 10000);
        CloseHandle(pi.hThread); CloseHandle(pi.hProcess);
    }
    for (int i = 0; i < 50 && ExplorerRunning(); ++i) Sleep(100);
    Sleep(2000);  // Windows may start it again by itself
    if (!ExplorerRunning()) ydesk::StartToolProcess(std::wstring(win) + L"\\explorer.exe");
    for (int i = 0; i < 100 && !GetShellWindow(); ++i) Sleep(100);
    Sleep(1500);
    RestartYDesk();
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
        auto startWallpaper = winrt::Windows::System::DispatcherQueue::GetForCurrentThread();
        {
            ydesk::SettingsPanel panel(gpu, wallpaper, instance);
            panel.onChanged = [](std::wstring const& key) { TellYDesk(key); };
            panel.onRestart = [] { RestartYDesk(); };
            panel.onRestartAll = [] { RestartYDeskAndExplorer(); };
            panel.onEditApps = [] { if (HWND dock = RunningDock()) PostMessageW(dock, ydesk::kDockEditAppsMessage, 0, 0); };
            panel.onArrangeTray = [] { if (HWND dock = RunningDock()) PostMessageW(dock, ydesk::kDockArrangeTrayMessage, 0, 0); };
            panel.onHidden = [] { PostQuitMessage(0); };  // closing the window ends the app
            panel.Show(page);
            startWallpaper.TryEnqueue([&wallpaper] { wallpaper.Start(); });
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
