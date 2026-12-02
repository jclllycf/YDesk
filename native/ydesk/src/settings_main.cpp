// ydesk-settings.exe: YDesk Settings as an app of its own. It controls everything YDesk does: it reads and writes
// settings.ini (so it works with YDesk running or not), tells a running YDesk what changed so that it applies it
// live, and starts or restarts YDesk. One instance; `ydesk-settings.exe [page]` opens (or brings forward) it.
#include <windows.h>
#include <DispatcherQueue.h>
#include <exdisp.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <shobjidl.h>
#include <tlhelp32.h>
#include <algorithm>
#include <atomic>
#include <memory>
#include <thread>
#include <vector>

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

// The folders open in File Explorer (paths only): opened again after the shell has started again.
std::vector<std::wstring> OpenFolders() {
    std::vector<std::wstring> folders;
    winrt::com_ptr<IShellWindows> windows;
    if (FAILED(CoCreateInstance(CLSID_ShellWindows, nullptr, CLSCTX_ALL, IID_IShellWindows, windows.put_void()))) return folders;
    long count = 0;
    windows->get_Count(&count);
    for (long i = 0; i < count; ++i) {
        VARIANT at; VariantInit(&at); at.vt = VT_I4; at.lVal = i;
        winrt::com_ptr<IDispatch> item;
        if (windows->Item(at, item.put()) != S_OK || !item) continue;
        winrt::com_ptr<IWebBrowserApp> browser;
        if (FAILED(item->QueryInterface(IID_IWebBrowserApp, browser.put_void()))) continue;
        BSTR url = nullptr;
        if (FAILED(browser->get_LocationURL(&url)) || !url) continue;
        wchar_t path[MAX_PATH * 2]{};
        DWORD size = ARRAYSIZE(path);
        if (SUCCEEDED(PathCreateFromUrlW(url, path, &size, 0)) && GetFileAttributesW(path) != INVALID_FILE_ATTRIBUTES) folders.push_back(path);
        SysFreeString(url);
    }
    return folders;
}

// Explorer, starting with the sound muted, shows its volume flyout once. While the material is switched it is made invisible before it
// is drawn (user, 2026-11-30): only Explorer's own flyout window, and only until YDesk is there.
struct StartupFlyout {
    std::atomic_bool done{false};
    std::vector<HWND> hidden;
    std::thread worker;
    void Start() {
        worker = std::thread([this] {
            ULONGLONG hiddenAt = 0;
            while (!done) {
                for (HWND w = nullptr; (w = FindWindowExW(nullptr, w, L"XamlExplorerHostIslandWindow", nullptr));) {
                    if (std::find(hidden.begin(), hidden.end(), w) != hidden.end()) {
                        if (IsWindowVisible(w) && GetTickCount64() - hiddenAt > 150) { hiddenAt = GetTickCount64(); ShowWindowAsync(w, SW_HIDE); }
                        continue;
                    }
                    RECT r{};
                    GetWindowRect(w, &r);
                    if (r.bottom - r.top > 400) continue;  // (the task view and other islands are large)
                    hidden.push_back(w);
                    SetWindowLongPtrW(w, GWL_EXSTYLE, GetWindowLongPtrW(w, GWL_EXSTYLE) | WS_EX_LAYERED);
                    SetLayeredWindowAttributes(w, 0, 0, LWA_ALPHA);
                    if (IsWindowVisible(w)) ShowWindowAsync(w, SW_HIDE);
                    ydesk::Log(L"Material switch: Explorer's flyout window %p [%ld,%ld %ldx%ld] kept hidden", w, r.left, r.top, r.right - r.left, r.bottom - r.top);
                }
                Sleep(16);
            }
        });
    }
    void Finish() {
        done = true;
        if (worker.joinable()) worker.join();
        for (HWND w : hidden) if (IsWindow(w)) SetWindowLongPtrW(w, GWL_EXSTYLE, GetWindowLongPtrW(w, GWL_EXSTYLE) & ~static_cast<LONG_PTR>(WS_EX_LAYERED));
        hidden.clear();
    }
    ~StartupFlyout() { Finish(); }
};

// Explorer is busy with its own start for about 17 seconds: until then Win+N answers late or not at all (measured 2026-11-30). The
// switch is over after that; nothing is asked of Explorer meanwhile.
void WaitForShellStart() {
    for (int i = 0; i < 200 && ydesk::ShellAgeMs() < 18000; ++i) Sleep(100);
}

// Whether Explorer's taskbar is complete: it registers Win+N as its last step (1.2 s after its start). Now and then a restarted
// Explorer makes the taskbar's window and nothing in it: no Win+N, no Win+B, no tray icons of Windows' own, for as long as it runs
// (caught 2026-11-30; the "N" was typed into the window in front).
bool ShellComplete() {
    HWND tray = FindWindowW(L"Shell_TrayWnd", nullptr);
    if (!tray || !FindWindowExW(tray, nullptr, L"TrayNotifyWnd", nullptr)) return false;
    if (RegisterHotKey(nullptr, 0x594E, MOD_WIN, 'N')) { UnregisterHotKey(nullptr, 0x594E); return false; }  // (free: nobody answers it)
    return true;
}

// A new material everywhere: YDesk closes, Explorer is ended and started, YDesk starts again (as it was done by hand when every
// surface was checked; user, 2026-11-30). On a thread of its own: the window goes on drawing.
void SwitchMaterial() {
    std::wstring exe = YDeskPath();
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    auto folders = OpenFolders();
    if (HWND dock = RunningDock()) {
        DWORD pid = 0; GetWindowThreadProcessId(dock, &pid);
        HANDLE process = OpenProcess(SYNCHRONIZE, FALSE, pid);
        PostMessageW(dock, WM_CLOSE, 0, 0);
        if (process) { WaitForSingleObject(process, 12000); CloseHandle(process); }
    }
    wchar_t sys[MAX_PATH]{}, win[MAX_PATH]{};
    GetSystemDirectoryW(sys, MAX_PATH); GetWindowsDirectoryW(win, MAX_PATH);
    StartupFlyout flyout;
    for (int round = 0; round < 3; ++round) {
        std::wstring command = L"\"" + std::wstring(sys) + L"\\taskkill.exe\" /f /im explorer.exe";
        STARTUPINFOW si{sizeof(si)}; PROCESS_INFORMATION pi{};
        if (CreateProcessW(nullptr, command.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) {
            WaitForSingleObject(pi.hProcess, 10000);
            CloseHandle(pi.hThread); CloseHandle(pi.hProcess);
        }
        for (int i = 0; i < 20 && !ExplorerRunning(); ++i) Sleep(100);  // (Windows may start it again by itself)
        for (int tries = 0; tries < 3; ++tries) {
            if (!ExplorerRunning()) ydesk::StartToolProcess(std::wstring(win) + L"\\explorer.exe");
            for (int i = 0; i < 100 && !GetShellWindow(); ++i) Sleep(100);
            if (GetShellWindow()) break;
        }
        if (!flyout.worker.joinable()) flyout.Start();
        ULONGLONG began = GetTickCount64();
        while (!ShellComplete() && GetTickCount64() - began < 10000) Sleep(100);
        if (ShellComplete()) { ydesk::Log(L"Material switch: Explorer's taskbar complete after %llu ms (start %d)", GetTickCount64() - began, round + 1); break; }
        ydesk::Log(L"Material switch: Explorer's taskbar did not come up, started again");
    }
    // The shell goes on starting for a while after its window exists (its tray, its panels): YDesk taking over before that left
    // Win+N unable to open and the tray without Windows' own icons (4 of 6 switches, 2026-11-30).
    for (int i = 0; i < 100 && !FindWindowW(L"Shell_TrayWnd", nullptr); ++i) Sleep(100);
    Sleep(6000);
    for (int tries = 0; tries < 2 && !RunningDock(); ++tries) {
        ydesk::StartToolProcess(exe);
        for (int i = 0; i < 80 && !RunningDock(); ++i) Sleep(100);
    }
    for (auto const& folder : folders) ShellExecuteW(nullptr, L"open", folder.c_str(), nullptr, nullptr, SW_SHOWNOACTIVATE);
    Sleep(1500);
    WaitForShellStart();
    flyout.Finish();
    CoUninitialize();
}

}  // namespace

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int) {
    int argc = 0;
    wchar_t** argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    std::wstring page, lab;
    for (int i = 1; i < argc; ++i) {
        if (!wcscmp(argv[i], L"--lab") && i + 1 < argc) lab = argv[++i];
        else if (argv[i][0] != L'-' && page.empty()) page = argv[i];
    }
    LocalFree(argv);
    if (!lab.empty()) {  // a test instance: its own settings file and log, and nothing reaches the running YDesk
        wchar_t full[MAX_PATH]{};  // (the profile API reads a relative path from the Windows folder)
        if (GetFullPathNameW(lab.c_str(), MAX_PATH, full, nullptr)) lab = full;
        CreateDirectoryW(lab.c_str(), nullptr);
        ydesk::LabSettingsPath() = lab + L"\\settings.ini";
        ydesk::LabLogPath() = lab + L"\\lab.log";
        ydesk::SettingsLab() = true;
    }
    auto labLog = [lab](std::wstring const& what) {
        std::wstring line = what + L"\r\n";
        HANDLE f = CreateFileW((lab + L"\\lab-actions.log").c_str(), FILE_APPEND_DATA, FILE_SHARE_READ, nullptr, OPEN_ALWAYS, 0, nullptr);
        if (f == INVALID_HANDLE_VALUE) return;
        DWORD put = 0; WriteFile(f, line.data(), static_cast<DWORD>(line.size() * sizeof(wchar_t)), &put, nullptr); CloseHandle(f);
    };

    winrt::handle single{CreateMutexW(nullptr, TRUE, lab.empty() ? L"Local\\YDesk.Settings" : L"Local\\YDesk.Settings.Lab")};
    if (!single) return GetLastError();
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        if (!lab.empty()) return 0;
        // The first launch can own the mutex before it has created its HWND.
        auto deadline = GetTickCount64() + 2000;
        for (;;) {
            if (ydesk::FocusSettingsApp(page)) return 0;
            auto result = WaitForSingleObject(single.get(), 25);
            if (result == WAIT_OBJECT_0 || result == WAIT_ABANDONED) break;
            if (result == WAIT_FAILED) return GetLastError();
            if (GetTickCount64() >= deadline) return ERROR_TIMEOUT;
        }
    }
    SetCurrentProcessExplicitAppUserModelID(ydesk::kSettingsAppId);  // its own entry in the Dock and Apps

    winrt::init_apartment(winrt::apartment_type::single_threaded);
    DispatcherQueueOptions options{sizeof(options), DQTYPE_THREAD_CURRENT, DQTAT_COM_STA};
    winrt::Windows::System::DispatcherQueueController queue{nullptr};
    winrt::check_hresult(CreateDispatcherQueueController(options, reinterpret_cast<PDISPATCHERQUEUECONTROLLER*>(winrt::put_abi(queue))));
    int result = 0;
    try {
        winrt::Windows::UI::Composition::Compositor compositor;
        ydesk::Gpu gpu(compositor);
        // Settings samples the Direct2D bitmap through LiquidGlass.
        ydesk::WallpaperSource wallpaper(gpu, false);
        auto startWallpaper = winrt::Windows::System::DispatcherQueue::GetForCurrentThread();
        {
            ydesk::SettingsPanel panel(gpu, wallpaper, instance);
            if (lab.empty()) {
                panel.onChanged = [](std::wstring const& key) {
                    if (key == L"ui.language") std::thread([] { ydesk::SyncModuleLanguages(true); }).detach();
                    TellYDesk(key);
                };
                panel.onRestart = [] { RestartYDesk(); };
                panel.onSwitch = [](std::function<void()> done) { std::thread([done = std::move(done)] { SwitchMaterial(); done(); }).detach(); };
                panel.onRestartAll = [] { RestartYDeskAndExplorer(); };
                panel.onEditApps = [] { if (HWND dock = RunningDock()) PostMessageW(dock, ydesk::kDockEditAppsMessage, 0, 0); };
                panel.onArrangeTray = [] { if (HWND dock = RunningDock()) PostMessageW(dock, ydesk::kDockArrangeTrayMessage, 0, 0); };
            } else {
                panel.onChanged = [labLog](std::wstring const& key) { labLog(L"changed " + key); };
                panel.onRestart = [labLog] { labLog(L"restart ydesk"); };
                panel.onSwitch = [labLog](std::function<void()> done) { labLog(L"switch"); done(); };
                panel.onRestartAll = [labLog] { labLog(L"restart ydesk+explorer"); };
                panel.onEditApps = [labLog] { labLog(L"edit apps"); };
                panel.onArrangeTray = [labLog] { labLog(L"arrange tray"); };
            }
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
    return result;
}
