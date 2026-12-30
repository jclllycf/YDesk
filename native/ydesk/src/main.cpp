// YDesk: the desktop shell layer of Y Windows Desktop Customization.
// A normal per-user process (no injection, no elevation). Quit with the dock's
// right-click menu, `ydesk.exe --quit`, or Ctrl+Alt+Shift+Q.
#include <winsock2.h>
#include <windows.h>
#include <DispatcherQueue.h>
#include <dwmapi.h>

#include "corners.h"
#include "dock.h"
#include "launchpad.h"
#include "material_lab.h"
#include "menu_bar.h"
#include "native_desktop.h"
#include "desktop_icon_view.h"
#include "recovery.h"
#include "background_cleanup.h"
#include "toolkit.h"
#include "start_panel.h"
#include "status_bar.h"
#include "native_panel_skin.h"
#include "native_input_anchor.h"
#include "native_input_glass.h"
#include "system_controls.h"
#include "backdrop_beacon.h"
#include "backdrop_snapshot.h"
#include "live_backdrop_feed.h"
#include "hardware_osd_glass.h"
#include "glass_osd.h"
#include "input_glass_loader.h"
#include "notification_glass.h"
#include "pt_glass.h"
#include "shell_glass.h"
#include "control_center_loader.h"
#include "settings_app.h"
#include "settings_panel.h"
#include "module_adapters.h"
#include "provider_status.h"

#include <winrt/Windows.ApplicationModel.DataTransfer.h>
#include <winrt/Windows.System.h>

#include <algorithm>
#include <condition_variable>
#include <mutex>

namespace {

constexpr int kQuitHotkey = 0x5951;  // 'YQ'

bool HasArg(wchar_t const* name) {
    int argc = 0;
    wchar_t** argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    bool found = false;
    for (int i = 1; i < argc; i++) found |= _wcsicmp(argv[i], name) == 0;
    LocalFree(argv);
    return found;
}

// `--settings <page>` (general, appearance, dock, statusbar, tools): the page to open, handed to the running YDesk
// through a one-line file that it reads and deletes when the window opens.
std::wstring SettingsPageHintPath() {
    PWSTR local = nullptr; std::wstring p;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &local))) p = std::wstring(local) + L"\\YDesk\\settings-page.txt";
    CoTaskMemFree(local); return p;
}
void WriteSettingsPageHint() {
    int argc = 0; wchar_t** argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    for (int i = 1; i + 1 < argc; i++)
        if (_wcsicmp(argv[i], L"--settings") == 0 && argv[i + 1][0] != L'-') {
            std::wstring path = SettingsPageHintPath();
            if (HANDLE f = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr); f != INVALID_HANDLE_VALUE) {
                DWORD written; WriteFile(f, argv[i + 1], static_cast<DWORD>(wcslen(argv[i + 1]) * sizeof(wchar_t)), &written, nullptr); CloseHandle(f);
            }
        }
    LocalFree(argv);
}
std::wstring TakeSettingsPageHint() {
    std::wstring path = SettingsPageHintPath(), page;
    if (HANDLE f = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr); f != INVALID_HANDLE_VALUE) {
        wchar_t buffer[32]{}; DWORD read{}; ReadFile(f, buffer, sizeof(buffer) - sizeof(wchar_t), &read, nullptr); CloseHandle(f); page = buffer;
    }
    DeleteFileW(path.c_str());
    return page;
}

// The text after `name` on the command line (empty if absent).
std::wstring ArgText(wchar_t const* name) {
    int argc = 0;
    wchar_t** argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    std::wstring value;
    for (int i = 1; i + 1 < argc; i++) {
        if (_wcsicmp(argv[i], name) == 0) value = argv[i + 1];
    }
    LocalFree(argv);
    return value;
}

// The number after `name` on the command line (0 if absent).
unsigned ArgNumber(wchar_t const* name) {
    int argc = 0;
    wchar_t** argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    unsigned value = 0;
    for (int i = 1; i + 1 < argc; i++) {
        if (_wcsicmp(argv[i], name) == 0) value = static_cast<unsigned>(wcstoul(argv[i + 1], nullptr, 10));
    }
    LocalFree(argv);
    return value;
}

// A stuck YDesk would leave the desktop without its dock (the taskbar shows
// no apps): start a fresh one, which waits for this one to be gone, and end
// this one. At most a few times, so a hang that comes straight back stops.
constexpr unsigned kMaxRestarts = 3;
void RestartStuck(unsigned restarts) {
    wchar_t exe[MAX_PATH]{};
    GetModuleFileNameW(nullptr, exe, MAX_PATH);
    std::wstring command = L"\"" + std::wstring(exe) + L"\" --after " + std::to_wstring(GetCurrentProcessId()) + L" --restarts " +
                           std::to_wstring(restarts + 1);
    STARTUPINFOW startup{sizeof(startup)};
    PROCESS_INFORMATION process{};
    if (CreateProcessW(exe, command.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &startup, &process)) {
        CloseHandle(process.hThread);
        CloseHandle(process.hProcess);
    }
    TerminateProcess(GetCurrentProcess(), 3);
}

// Dark menus (the dock's right-click menu), to sit with the glass. Uses
// uxtheme's app-mode switch (exported by ordinal only); harmless if absent.
void UseDarkMenus() {
    HMODULE uxtheme = LoadLibraryExW(L"uxtheme.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!uxtheme) return;
    using SetPreferredAppMode = int(WINAPI*)(int);
    using FlushMenuThemes = void(WINAPI*)();
    if (auto set = reinterpret_cast<SetPreferredAppMode>(GetProcAddress(uxtheme, MAKEINTRESOURCEA(135)))) set(2);  // ForceDark
    if (auto flush = reinterpret_cast<FlushMenuThemes>(GetProcAddress(uxtheme, MAKEINTRESOURCEA(136)))) flush();
}

// --status-probe <file>: reads every status-bar service for 3 s with no window
// on screen (a message-only sink) and writes what it saw, as UTF-8 lines.
// A check of the services on a real machine without touching the desktop.
int StatusProbe(std::wstring const& file) {
    winrt::init_apartment(winrt::apartment_type::single_threaded);
    WNDCLASSEXW wc{sizeof(wc)};
    wc.lpfnWndProc = DefWindowProcW;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = L"YDeskStatusProbe";
    RegisterClassExW(&wc);
    HWND sink = CreateWindowExW(0, wc.lpszClassName, L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, wc.hInstance, nullptr);
    std::wstring out;
    {
        ydesk::StatusServices services(sink, WM_APP + 1);
        services.ForegroundChanged(GetForegroundWindow());
        int events = 0;
        ULONGLONG end = GetTickCount64() + 3000;
        MSG msg{};
        while (GetTickCount64() < end) {
            while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
                if (msg.message == WM_APP + 1) {
                    services.Handle(static_cast<ydesk::StatusPart>(msg.wParam));
                    events++;
                } else {
                    DispatchMessageW(&msg);
                }
            }
            Sleep(20);
        }
        auto s = services.Snapshot();
        static wchar_t const* const nets[] = {L"unknown", L"none", L"wifi", L"ethernet", L"cellular"};
        wchar_t line[512];
        swprintf_s(line, L"clock: %ls %ls %ls\nvolume: %d muted=%d\nbattery: %d charging=%d saver=%d\nnetwork: %ls bars=%d internet=%d\ninput: %ls\n",
                   s.date.c_str(), s.weekday.c_str(), s.time.c_str(), s.volume, s.muted, s.battery, s.charging, s.saver, nets[static_cast<int>(s.net)], s.bars, s.internet,
                   s.input.c_str());
        out += line;
        swprintf_s(line, L"media: %d playing=%d title_chars=%zu artist_chars=%zu\napp: %ls\nchange events: %d\n", s.media, s.playing, s.title.size(),
                   s.artist.size(), s.app.c_str(), events);
        out += line;
        // The control centre's controls (no access is requested: only read).
        ydesk::SystemControls controls(sink, WM_APP + 1);
        controls.ScanWifi();
        controls.RefreshNotices(false);
        end = GetTickCount64() + 5000;
        while (GetTickCount64() < end) {
            while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&msg);
            Sleep(20);
        }
        auto c = controls.Snapshot();
        int saved = 0, connected = 0;
        for (auto const& n : c.networks) saved += n.saved, connected += n.connected;
        swprintf_s(line, L"radios: wifi=%d bluetooth=%d\nwifi networks: %zu (saved %d, connected %d)\nbrightness: %d\nnotifications: %d\nart: %d px v%d\nssid chars: %zu\n",
                   c.wifi, c.bluetooth, c.networks.size(), saved, connected, c.brightness, c.notices, s.artSize, s.artVersion, s.ssid.size());
        out += line;
        for (auto const& k : ydesk::KeyboardChoices()) out += L"layout: " + k.name + L"\n";
        // Clipboard history (read only: how many items, not what they are).
        std::wstring clip;
        std::thread([&clip] {
            winrt::init_apartment(winrt::apartment_type::multi_threaded);
            try {
                namespace dt = winrt::Windows::ApplicationModel::DataTransfer;
                bool enabled = dt::Clipboard::IsHistoryEnabled();
                auto result = dt::Clipboard::GetHistoryItemsAsync().get();
                clip = L"clipboard history: enabled=" + std::to_wstring(enabled) + L" status=" + std::to_wstring(static_cast<int>(result.Status())) +
                       L" items=" + std::to_wstring(result.Items().Size()) + L"\n";
            } catch (winrt::hresult_error const& e) {
                wchar_t b[64];
                swprintf_s(b, L"clipboard history: error %08X\n", static_cast<unsigned>(e.code()));
                clip = b;
            }
        }).join();
        out += clip;
    }
    DestroyWindow(sink);
    std::string utf8 = ydesk::Utf8(out);
    if (FILE* f = _wfopen(file.c_str(), L"wb")) {
        fwrite(utf8.data(), 1, utf8.size(), f);
        fclose(f);
    }
    return 0;
}

}  // namespace

int RunShell(HINSTANCE instance);

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int) {
    ydesk::g_watchThread = GetCurrentThreadId();
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    if (unsigned parent = ArgNumber(L"--tray-host")) return ydesk::tray_windows::Host::Run(parent);
    if (HasArg(L"--safe-mode")) ydesk::SafeModeFlag() = true;  // safe_mode.h: nothing optional starts
    if (HasArg(L"--toolkit")) return ydesk::RunToolkit(instance, HasArg(L"--toolkit-plain"));  // toolkit.h: separate small process
    if (HasArg(L"--runtime")) {
        ydesk::Log(L"Integrated runtime is not part of the mainline build; no provider was changed");
        return ERROR_CALL_NOT_IMPLEMENTED;
    }
    if (HasArg(L"--settings")) {
        WriteSettingsPageHint();
        if (ydesk::LaunchSettingsApp(TakeSettingsPageHint())) return 0;  // YDesk Settings is an app of its own: it needs no running YDesk
        if (HWND dock = FindWindowW(ydesk::Dock::kClassName, nullptr)) {
            DWORD pid{}; GetWindowThreadProcessId(dock, &pid);
            AllowSetForegroundWindow(pid);
            PostMessageW(dock, ydesk::Dock::kSettingsMessage, 0, 0);
            return 0;
        }
        // If YDesk was stopped, start normally and open its settings once ready.
    }
    if (HasArg(L"--preset")) {
        // Look presets for the Dock shelf, live and remembered: jelly (the original clear jelly,
        // the field engine) or glass (Liquid Glass Studio's optics). Settings are written first, so
        // a stopped YDesk starts with the chosen look.
        auto name = ArgText(L"--preset");
        ydesk::GlassEngine engine;
        if (name == L"jelly") engine = ydesk::GlassEngine::Field;
        else if (name == L"glass") engine = ydesk::GlassEngine::Studio;
        else return ERROR_INVALID_PARAMETER;
        WritePrivateProfileStringW(L"glass", L"dock", ydesk::EngineName(engine), ydesk::SettingsPath().c_str());
        if (HWND dock = FindWindowW(ydesk::Dock::kClassName, nullptr)) PostMessageW(dock, ydesk::Dock::kPresetMessage, static_cast<WPARAM>(engine), 0);
        return 0;
    }
    if (HasArg(L"--providers")) {
        // Read-only report of PowerToys and Windhawk (provider_status.h), written as UTF-8 JSON.
        auto file = ArgText(L"--providers");
        if (file.empty()) return ERROR_INVALID_PARAMETER;
        std::string utf8 = ydesk::Utf8([&] { auto info = ydesk::ReadProviders(); return ydesk::ProviderStatusReport(info, ydesk::ToolHealthJson(info)); }());
        HANDLE f = CreateFileW(file.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (f == INVALID_HANDLE_VALUE) return GetLastError();
        DWORD written = 0;
        WriteFile(f, utf8.data(), static_cast<DWORD>(utf8.size()), &written, nullptr);
        CloseHandle(f);
        return 0;
    }
    if (HasArg(L"--browser-wheel")) {
        auto mode = ArgText(L"--browser-wheel");
        if (mode != L"on" && mode != L"off") return ERROR_INVALID_PARAMETER;
        return ydesk::SetBrowserWheelEnabled(mode == L"on") ? 0 : ERROR_ACCESS_DENIED;
    }
    if (HasArg(L"--tool")) return ydesk::RunProductivityTool(ArgText(L"--tool"), false, HasArg(L"--quiet"));
    if (HasArg(L"--tool-settings")) return ydesk::RunProductivityTool(ArgText(L"--tool-settings"), true, HasArg(L"--quiet"));
    if (HasArg(L"--material-lab")) {
        // The isolated material lab: before the single-instance mutex, hooks,
        // dock, capture or the product's settings and log (material_lab.h).
        try {
            if (HasArg(L"--glass-shot")) {
                ydesk::lab::GlassShotRequest shot{ArgText(L"--glass-shot"), ArgText(L"--rect"), ArgText(L"--scale"), ArgText(L"--preset")};
                return ydesk::lab::RunMaterialLab(instance, ArgText(L"--export"), &shot);
            }
            return ydesk::lab::RunMaterialLab(instance, ArgText(L"--export"));
        } catch (winrt::hresult_error const& e) {
            ydesk::Log(L"Material lab stopped by error %08X %ls", static_cast<unsigned>(e.code()), e.message().c_str());
            return 1;
        }
    }
    if (unsigned watched = ArgNumber(L"--guardian")) return ydesk::guardian::Run(watched);  // recovery.h: no window, no GPU
    if (unsigned bar = ArgNumber(L"--strip")) return ydesk::RunStripHelper(bar, ydesk::StatusBar::kClassName, ydesk::StatusBar::kStripNoticeMessage);  // strip_reserver.h
    if (HasArg(L"--status-probe")) return StatusProbe(ArgText(L"--status-probe"));
    if (HasArg(L"--show-panel")) {  // development checks: the running status bar opens a panel
        std::wstring which = ArgText(L"--show-panel");
        WPARAM page = which == L"controls" ? 1 : which == L"wifi" ? 2 : which == L"media" ? 3 : which == L"calendar" ? 4 : which == L"clipboard" ? 5 : which == L"voice" ? 6 : which == L"input" ? 7 : which == L"toolkit" ? 8 : which == L"emoji" ? 9 : 0;
        if (HWND bar = FindWindowW(ydesk::StatusBar::kClassName, nullptr)) PostMessageW(bar, ydesk::StatusBar::kShowPanelMessage, page, 0);
        return 0;
    }
    if (HasArg(L"--restore-native")) {  // the Windows taskbar as it was before YDesk (after a crash; uninstall)
        ydesk::NativeDesktopIcons::Restore();
        ydesk::NativeCover::RestoreFromLease();
        return 0;
    }
    if (HasArg(L"--quit")) {
        ydesk::StandDownGuardian();  // on purpose: the guardian must not ask or restart
        if (HWND running = FindWindowW(ydesk::Dock::kClassName, nullptr)) PostMessageW(running, WM_CLOSE, 0, 0);
        return 0;
    }
    if (HasArg(L"--dump-taskbar")) {
        // Diagnostics: what the taskbar's buttons say about themselves, into the log.
        winrt::init_apartment(winrt::apartment_type::multi_threaded);
        for (auto const& b : ydesk::ReadTaskbarButtons()) ydesk::Log(L"taskbar button: %ls | %ls", b.appId.c_str(), b.uiaName.c_str());
        return 0;
    }
    if (unsigned stuck = ArgNumber(L"--after")) {
        // Restarted by a stuck YDesk: let it finish ending first.
        if (HANDLE old = OpenProcess(SYNCHRONIZE, FALSE, stuck)) {
            DWORD stopped = WaitForSingleObject(old, 120000);
            CloseHandle(old);
            if (stopped != WAIT_OBJECT_0) return ERROR_TIMEOUT;
        }
    }
    HANDLE single = CreateMutexW(nullptr, TRUE, L"Local\\YDesk.Instance");
    if (GetLastError() == ERROR_ALREADY_EXISTS) return 0;
    if (HasArg(L"--login")) {
        // The dedicated logon trigger can precede Explorer. Wait for its desktop
        // rather than starting capture/reservations against absent Shell windows.
        ULONGLONG waiting = GetTickCount64();
        while (!FindWindowW(L"Progman", nullptr) || !FindWindowW(L"Shell_TrayWnd", nullptr)) {
            if (GetTickCount64() - waiting >= 30000) break;
            Sleep(100);
        }
        ydesk::Log(L"Startup: desktop readiness wait %llu ms", GetTickCount64()-waiting);
    }
    ydesk::Log(L"YDesk starting");
    ydesk::StartGuardian();
    UseDarkMenus();
    int result = 0;
    try {
        result = RunShell(instance);
    } catch (winrt::hresult_error const& e) {
        ydesk::Log(L"YDesk stopped by error %08X %ls", static_cast<unsigned>(e.code()), e.message().c_str());
        result = 1;
    } catch (std::exception const& e) {
        ydesk::Log(L"YDesk stopped by error %hs", e.what());
        result = 1;
    }
    ydesk::Log(L"YDesk exiting (%d)", result);
    ReleaseMutex(single);
    CloseHandle(single);
    return result;
}

int RunShell(HINSTANCE instance) {
    ULONGLONG startupAt = GetTickCount64();
    auto startupStage = [&](wchar_t const* stage) { ydesk::Log(L"Startup: %ls at %llu ms", stage, GetTickCount64() - startupAt); };
    winrt::init_apartment(winrt::apartment_type::single_threaded);
    auto initialCatalog = ydesk::InitialMenuCatalog(true);
    struct OleApartment {
        HRESULT status = OleInitialize(nullptr);
        ~OleApartment() { if (SUCCEEDED(status)) OleUninitialize(); }
    } ole;
    DispatcherQueueOptions options{sizeof(options), DQTYPE_THREAD_CURRENT, DQTAT_COM_STA};
    winrt::Windows::System::DispatcherQueueController queue{nullptr};
    winrt::check_hresult(CreateDispatcherQueueController(options, reinterpret_cast<PDISPATCHERQUEUECONTROLLER*>(winrt::put_abi(queue))));

    winrt::Windows::UI::Composition::Compositor compositor;
    ydesk::Gpu gpu(compositor);
    startupStage(L"graphics ready");
    ydesk::WallpaperSource wallpaper(gpu);
    wallpaper.Start();
    {
        // Created first, so they sit below the Apps collection and the dock.
        ydesk::ScreenCorners corners(gpu, wallpaper, instance, ydesk::LiquidStyle{}.radius);
        ydesk::Dock dock(gpu, wallpaper, instance);
        startupStage(L"Dock shown");
        // YDesk's own status bar across the top ([statusbar] enabled=1, the default),
        // or else the old overlay on the Windows taskbar moved to the top. Never both.
        ydesk::NativeDesktopIcons desktopIcons;
        ydesk::DesktopIconView desktopIconView(gpu);
        std::unique_ptr<ydesk::StatusBar> statusBar;
        std::unique_ptr<ydesk::MenuBarLeft> menuBar;
        if (ydesk::StatusBarEnabled()) statusBar = std::make_unique<ydesk::StatusBar>(gpu, wallpaper, instance, !IsWindowVisible(dock.Hwnd()));
        // With the status bar off, nothing stays at the top (user, 2026-11-19: its little left menu goes with it);
        // Settings is in Apps (the YDesk Settings shortcut).
        (void)wallpaper;
        if (statusBar) {
            statusBar->onTrayIcons = [&](std::vector<ydesk::TrayIcon> const& icons) { dock.UpdateTrayIcons(icons); };
            statusBar->onTrayActivate = [&](ydesk::TrayIcon const& icon) { return dock.RestoreNativeTray(icon); };
            dock.UpdateTrayIcons(statusBar->TrayIcons());
        }
        startupStage(L"status bar shown");
        ydesk::Launchpad apps(gpu, wallpaper, instance, initialCatalog);
        dock.onAppIconChanged = [&] { apps.ReloadIconPreferences(); };
        apps.onAppIconChanged = [&] { dock.ReloadAppIcons(); };
        startupStage(L"Apps created");
        // YDesk's glass under Windows' own Quick Settings (Windows keeps every function).
        // The Control Center DLL (Windows' own panels with YDesk's glass inside the shell hosts, no Windhawk) is the default;
        // the separate-window preview below is used only when it is switched off ([skin] controlcenter=0).
        bool controlCenter = !ydesk::SafeModeActive() &&
            GetPrivateProfileIntW(L"skin", L"controlcenter", 1, ydesk::SettingsPath().c_str()) != 0;
        std::unique_ptr<ydesk::ControlCenterLoader> controlCenterLoader;
        if (controlCenter) controlCenterLoader = std::make_unique<ydesk::ControlCenterLoader>();
        bool shellGlassPreview = !controlCenter && !ydesk::SafeModeActive() &&
            GetPrivateProfileIntW(L"skin", L"shellglasspreview", 0, ydesk::SettingsPath().c_str()) != 0;
        bool trayGlassPreview = !ydesk::SafeModeActive() &&
            GetPrivateProfileIntW(L"skin", L"trayglasspreview", 0, ydesk::SettingsPath().c_str()) != 0;
        std::unique_ptr<ydesk::NativePanelSkin> panelSkin;
        if (!shellGlassPreview && ydesk::SkinQuickSettings())
            panelSkin = std::make_unique<ydesk::NativePanelSkin>(gpu, wallpaper, instance);
        startupStage(L"Quick Settings skin created");
        // How light the screen is where Win+N opens, for the control-centre mod in its sandbox.
        ydesk::BackdropBeacon backdropBeacon;
        // With the Control Center DLL, Win+N's glass is drawn inside its own panel from a picture YDesk keeps for it
        // (backdrop_snapshot.h); [skin] notificationinprocess=0 goes back to the glass window below.
        bool notificationInProcess = controlCenter &&
            GetPrivateProfileIntW(L"skin", L"notificationinprocess", 1, ydesk::SettingsPath().c_str()) != 0;
        auto backdropSnapshot = std::make_shared<ydesk::BackdropSnapshot>(notificationInProcess,
            [&](HDC dc, RECT strip) { backdropBeacon.Publish(dc, strip); });
        dock.onPreparePanel = [weak = std::weak_ptr(backdropSnapshot)] {
            if (auto snapshot = weak.lock()) snapshot->Request();
        };
        if (statusBar) statusBar->onPreparePanel = dock.onPreparePanel;
        // ...and, while Win+N is open, a live picture of what is under it ([skin] notificationlive=0: the still alone).
        std::unique_ptr<ydesk::LiveBackdropFeed> liveBackdrop;
        // The input panels' live picture (the candidate bar: its glass is drawn inside TextInputHost, which cannot capture the screen).
        // The glass in Windows' own input panels (candidate bar, voice typing): kept loaded in TextInputHost, restarted with it ([skin] inputglassnative=0: off).
        std::unique_ptr<ydesk::InputGlassLoader> inputGlassLoader;
        if (!ydesk::SafeModeActive() && GetPrivateProfileIntW(L"skin", L"inputglassnative", 1, ydesk::SettingsPath().c_str()))
            inputGlassLoader = std::make_unique<ydesk::InputGlassLoader>();
        std::unique_ptr<ydesk::LiveFile> inputLiveFile;
        std::unique_ptr<ydesk::LiveBackdropFeed> inputBackdrop;
        std::unique_ptr<ydesk::LiveFile> candidateLiveFile;
        std::unique_ptr<ydesk::LiveBackdropFeed> candidateBackdrop;
        std::unique_ptr<ydesk::TypingRecorder> typingRecorder = std::make_unique<ydesk::TypingRecorder>();  // (only with panel-frames.on)
        if (GetPrivateProfileIntW(L"skin", L"inputlive", 1, ydesk::SettingsPath().c_str())) {
            using InputBackdrop = ydesk::LiveBackdropFeed;
            inputLiveFile = std::make_unique<ydesk::LiveFile>(ydesk::LiveFile::InputHostPath(L"ydesk-input-live.raw"),
                InputBackdrop::kInputMaxWidth, InputBackdrop::kInputMaxHeight);
            if (inputLiveFile->Head())
                inputBackdrop = std::make_unique<InputBackdrop>(gpu, wallpaper, inputLiveFile->Head(),
                    InputBackdrop::kInputMaxWidth, InputBackdrop::kInputMaxHeight, &InputBackdrop::InputPanelSource, false, L"input");
            candidateLiveFile = std::make_unique<ydesk::LiveFile>(ydesk::LiveFile::InputHostPath(L"ydesk-candidate-live.raw"),
                InputBackdrop::kInputMaxWidth, InputBackdrop::kInputMaxHeight);
            if (candidateLiveFile->Head())
                candidateBackdrop = std::make_unique<InputBackdrop>(gpu, wallpaper, candidateLiveFile->Head(),
                    InputBackdrop::kInputMaxWidth, InputBackdrop::kInputMaxHeight, &InputBackdrop::CandidatePanelSource, false, L"candidate",
                    false);  // Candidate lists can open and close on every phrase.
        }
        std::optional<ydesk::HardwareOsdGlass> hardwareOsd;
        std::unique_ptr<ydesk::GlassOsd> dockVolumeOsd;
        if (!ydesk::SafeModeActive() && GetPrivateProfileIntW(L"skin", L"hardwareosd", 1, ydesk::SettingsPath().c_str()))
            hardwareOsd.emplace(gpu, wallpaper, instance);
        if (notificationInProcess && GetPrivateProfileIntW(L"skin", L"notificationlive", 1, ydesk::SettingsPath().c_str()))
            liveBackdrop = std::make_unique<ydesk::LiveBackdropFeed>(gpu, wallpaper, backdropSnapshot->Live());
        // YDesk's glass under Win+N's cards (its sandbox cannot draw glass).
        std::optional<ydesk::NotificationGlass> notificationGlass;
        std::optional<ydesk::ShellGlass> shellGlass;
        if (shellGlassPreview || trayGlassPreview)
            shellGlass.emplace(gpu, wallpaper, instance, shellGlassPreview, trayGlassPreview);
        if (!shellGlassPreview && !notificationInProcess) notificationGlass.emplace(gpu, wallpaper, instance);
        std::optional<ydesk::NativeInputGlass> inputGlass;
        if (GetPrivateProfileIntW(L"skin", L"inputglass", 0, ydesk::SettingsPath().c_str()))
            inputGlass.emplace(gpu, wallpaper, instance);
        std::optional<ydesk::PtGlassHost> ptGlass;
        if (!ydesk::SafeModeActive() && ydesk::PtGlassEnabled())
            ptGlass.emplace(gpu, wallpaper, instance);
        startupStage(L"Win+N glass created");
        // YDesk's own Start, in place of Windows Start ([start] own=0 turns it off).
        ydesk::StartPanel start(gpu, wallpaper, instance, std::move(initialCatalog));
        startupStage(L"Start created");
        // Runtime Manager (module_manager.h): one owner for tool modules, their chords and resources.
        auto readModule = [](std::wstring const& id, std::wstring const& key, std::wstring const& fallback) -> std::wstring {
            auto path = ydesk::SettingsPath();
            auto get = [&](wchar_t const* k, wchar_t const* fb) { wchar_t b[64]{}; GetPrivateProfileStringW(id.c_str(), k, fb, b, 64, path.c_str()); return std::wstring(b); };
            if (id == L"awake" && key == L"enabled") return get(L"mode", L"passive") != L"passive" ? L"1" : L"0";  // Awake is on when its mode is not Passive
            auto value = get(key.c_str(), fallback.c_str());
            return value.empty() && key.starts_with(L"hotkey.") ? fallback : value;
        };
        {   // First run: bring the user's existing PowerToys Color Picker options into YDesk's own settings (never overwrites a YDesk value).
            auto ini = ydesk::SettingsPath();
            if (GetPrivateProfileIntW(L"colorpicker", L"migrated", 0, ini.c_str()) == 0) {
                std::string json;
                HANDLE in = CreateFileW(ydesk::ColorPickerModule::SettingsPath().c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
                if (in != INVALID_HANDLE_VALUE) { char buf[8192]; DWORD got = 0; while (ReadFile(in, buf, sizeof(buf), &got, nullptr) && got) json.append(buf, got); CloseHandle(in); }
                ydesk::ImportColorPickerOptions(json, [&ini](std::wstring const& key, std::wstring const& value) {
                    wchar_t existing[8]{}; GetPrivateProfileStringW(L"colorpicker", key.c_str(), L"\x1", existing, 8, ini.c_str());
                    if (existing[0] == 1) WritePrivateProfileStringW(L"colorpicker", key.c_str(), value.c_str(), ini.c_str());
                });
                WritePrivateProfileStringW(L"colorpicker", L"migrated", L"1", ini.c_str());
                ydesk::Log(L"Color Picker: imported existing PowerToys options (%zu bytes)", json.size());
            }
        }
        auto modules = std::make_unique<ydesk::ModuleManager>(readModule, [](std::wstring const& text) { ydesk::Log(L"Module: %ls", text.c_str()); });
        {
            wchar_t self[32768]{}; GetModuleFileNameW(nullptr, self, 32768);
            std::wstring folder = self; folder.resize(folder.find_last_of(L'\\') + 1);
            modules->Add(std::make_unique<ydesk::AwakeAdapter>(readModule));
            for (auto const& entry : ydesk::kCatalog) {   // the original module DLLs, run by ydesk-pt-host.exe
                auto module = std::make_unique<ydesk::PtHostModule>(ydesk::PtHostSpec{entry.id, entry.en, entry.dll}, folder + L"Modules\\PowerToys\\ydesk-pt-host.exe", folder + L"Modules\\PowerToys");  // beside the runtime: side-by-side WinAppSDK activation resolves DLLs next to the exe
                if (std::wstring(entry.id) == L"fileexplorer") {
                    // all 13 original handler toggles on while the tool is on (see PLANS/EXPLORER_EXTENSIONS_PLAN)
                    std::string props; for (auto const* name : {"svg-previewer-toggle-setting","svg-thumbnail-toggle-setting","md-previewer-toggle-setting","monaco-previewer-toggle-setting","pdf-previewer-toggle-setting","pdf-thumbnail-toggle-setting","gcode-previewer-toggle-setting","gcode-thumbnail-toggle-setting","bgcode-previewer-toggle-setting","bgcode-thumbnail-toggle-setting","stl-thumbnail-toggle-setting","qoi-previewer-toggle-setting","qoi-thumbnail-toggle-setting"}) props += std::string(props.empty() ? "" : ",") + "\"" + name + "\":{\"value\":true}";
                    module->SetPersistent("{\"name\":\"File Explorer\",\"version\":\"1.0\",\"properties\":{" + props + "}}");
                }
                if (entry.lazy) {
                    std::map<std::wstring, std::wstring> defaults;
                    for (auto const& slot : entry.slots) if (slot.slot) {
                        auto chord = ydesk::CatalogShortcutDefault(entry, slot.slot);
                        if (!chord.empty()) defaults.emplace(slot.slot, std::move(chord));
                    }
                    module->SetLazy(std::move(defaults), 10ull * 60 * 1000);
                }
                modules->Add(std::move(module));
            }
            {   // Explorer extensions: package registration by ydesk-pkg.exe (journaled; stays registered across YDesk restarts)
                wchar_t const* titles[] = {L"File Locksmith", L"Image Resizer", L"PowerRename", L"New+", L"Command Palette"};
                for (size_t i = 0; i < std::size(ydesk::kPackages); ++i)
                    modules->Add(std::make_unique<ydesk::PackageModule>(ydesk::kPackages[i], titles[i], folder + L"Modules\\ydesk-pkg.exe", folder + L"Modules\\PowerToys\\WinUI3Apps"));
            }
            modules->Add(std::make_unique<ydesk::ClassicMenuModule>());
            { auto inject = folder + L"Modules\\Inject\\ydesk-inject.exe"; modules->Add(std::make_unique<ydesk::ShellAdapterMod>(L"folderpicker", L"Modern folder picker", inject)); modules->Add(std::make_unique<ydesk::ShellAdapterMod>(L"resredirect", L"Resource redirect", inject, L"explorer.exe")); modules->Add(std::make_unique<ydesk::ShellAdapterMod>(L"filesizes", L"Folder sizes in Explorer", inject, L"explorer.exe")); }
            modules->Add(std::make_unique<ydesk::WindowArrangeModule>(readModule));
            modules->Add(std::make_unique<ydesk::PeekAdapter>(folder + L"Modules\\PowerToys\\WinUI3Apps\\PowerToys.Peek.UI.exe", readModule));
            modules->Add(std::make_unique<ydesk::ColorPickerAdapter>(folder + L"Modules\\ColorPicker\\ColorPickerUI\\PowerToys.ColorPickerUI.exe", readModule));
            if (!ydesk::SafeModeActive()) {
                ydesk::EnsurePowerToysProtocolShim(folder + L"Modules\\PowerToys\\PowerToys.exe");
            }
        }
        auto applyModules = [&modules](std::wstring const& id = L"") {
            if (ydesk::SafeModeActive()) return;  // safe mode: no module starts
            if (id.empty()) ydesk::SyncModuleLanguages(true);
            if (id.empty()) modules->Apply(); else modules->Apply(id);
            auto json = modules->ReportJson();
            auto path = ydesk::SettingsPath(); path.resize(path.find_last_of(L'\\') + 1); path += L"modules-state.json";
            HANDLE f = CreateFileW(path.c_str(), GENERIC_WRITE, FILE_SHARE_READ, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
            if (f != INVALID_HANDLE_VALUE) { DWORD w; WriteFile(f, json.data(), static_cast<DWORD>(json.size()), &w, nullptr); CloseHandle(f); }
        };
        // Tool hosts and package operations can wait for child processes. Keep
        // startup and live updates on the same worker, off the desktop UI thread.
        auto const moduleIds = modules->Ids();
        std::mutex pendingModulesMutex;
        std::condition_variable_any pendingModulesChanged;
        std::vector<std::wstring> pendingModules;
        std::jthread moduleWorker([&](std::stop_token stop) {
            applyModules();
            std::unique_lock lock(pendingModulesMutex);
            while (pendingModulesChanged.wait(lock, stop, [&] { return !pendingModules.empty(); })) {
                std::vector<std::wstring> pending;
                pending.swap(pendingModules);
                lock.unlock();
                for (auto const& id : pending) applyModules(id);
                lock.lock();
            }
        });
        auto updateDesktopIcons = [&] {
            bool hasStack = statusBar && ydesk::StatusBarEnabled() && !ydesk::SafeModeActive() &&
                (GetPrivateProfileIntW(L"statusbar", L"desktop", 1, ydesk::SettingsPath().c_str()) != 0 ||
                 GetPrivateProfileIntW(L"statusbar", L"menu", 1, ydesk::SettingsPath().c_str()) != 0);
            bool appsVisible = ydesk::ShowAppsOnWindowsDesktop(), filesVisible = ydesk::ShowFilesOnWindowsDesktop();
            bool custom = hasStack && desktopIconView.Apply(ydesk::NativeDesktopIcons::DesktopView(), appsVisible, filesVisible);
            if (!hasStack) desktopIconView.Close();
            desktopIcons.Apply(hasStack, !custom && (appsVisible || filesVisible));
            desktopIconView.Show(custom && !ydesk::NativeDesktopIcons::IconsVisible());
        };
        auto updateDesktopFiles = [&] {
            updateDesktopIcons();
            if (statusBar) statusBar->RefreshDesktopFiles();
        };
        auto applySetting = [&](std::wstring const& key) {
            if (key == L"ui.language") { std::thread([] { ydesk::SyncModuleLanguages(true); }).detach(); return; }
            if (key.starts_with(L"statusbar.")) {
                if (statusBar) statusBar->RefreshWidgets();
                if (key == L"statusbar.enabled" || key == L"statusbar.desktop") updateDesktopFiles();
                return;
            }
            if (key == L"desktop.files_on_desktop" || key == L"desktop.apps_on_desktop") { updateDesktopFiles(); return; }
            if (key == L"icons.source" || key == L"dock.icon_plate" || key == L"apps.icon_plate") {
                if (key != L"apps.icon_plate") dock.ReloadAppIcons();
                if (key != L"dock.icon_plate") apps.ReloadIconPreferences();
                return;
            }
            if (key == L"dock.maximized") { dock.ReloadPreferences(); return; }
            if (auto dot = key.find(L'.'); dot != std::wstring::npos && !ydesk::SafeModeActive()) {
                auto id = key.substr(0, dot);
                if (std::find(moduleIds.begin(), moduleIds.end(), id) == moduleIds.end()) return;
                {
                    std::lock_guard lock(pendingModulesMutex);
                    if (std::find(pendingModules.begin(), pendingModules.end(), id) != pendingModules.end()) return;
                    pendingModules.push_back(std::move(id));
                }
                pendingModulesChanged.notify_one();
            }
        };
        if (statusBar) statusBar->onDesktopTick = [&] {
            if (ydesk::ShowAppsOnWindowsDesktop() || ydesk::ShowFilesOnWindowsDesktop()) updateDesktopIcons();
            else desktopIcons.CheckShell();
        };
        // Settings allocate their window and graphics only on first use.
        std::unique_ptr<ydesk::SettingsPanel> settings;
        auto showSettings = [&] {
            if (ydesk::LaunchSettingsApp(TakeSettingsPageHint())) return;  // YDesk Settings (ydesk-settings.exe) is its own app
            try {
                apps.DismissForAppSwitch();
                start.DismissForAppSwitch();
                if (!settings) {
                    settings = std::make_unique<ydesk::SettingsPanel>(gpu, wallpaper, instance);
                    settings->onChanged = applySetting;
                    settings->onEditApps = [&] { settings->Hide(); apps.ShowForEditing(dock.Hwnd()); };
                    settings->onArrangeTray = [&] {
                        if (statusBar && ydesk::TrayBridgeEnabled()) { settings->Hide(); statusBar->OpenTray(); }
                        else ydesk::ProductivityError(L"Enable the status bar and tray, then restart YDesk before arranging tray icons.",
                            L"请先启用状态栏和托盘，并重启 YDesk，再整理托盘图标。");
                    };
                    settings->onRestart = [&] {
                        wchar_t self[32768]{}; GetModuleFileNameW(nullptr, self, 32768);
                        if (ydesk::StartToolProcess(self, L"--after " + std::to_wstring(GetCurrentProcessId())))
                            PostMessageW(dock.Hwnd(), WM_CLOSE, 0, 0);
                        else ydesk::ProductivityError(L"YDesk could not restart. Your saved settings are kept.",
                                                     L"YDesk 无法重新启动，已保存的设置仍然保留。");
                    };
                }
                settings->Show(TakeSettingsPageHint());
            } catch (winrt::hresult_error const& error) {
                ydesk::Log(L"Settings could not open: %08X", static_cast<unsigned>(error.code()));
                ydesk::ProductivityError(L"YDesk settings could not open. The desktop is still running.",
                                         L"无法打开 YDesk 设置，桌面仍正常运行。");
            }
        };
        dock.onSettings = showSettings;
        dock.onSettingsChanged = applySetting;
        dock.onEditApps = [&] { start.DismissForAppSwitch(); apps.ShowForEditing(dock.Hwnd()); };
        dock.onSyncApps = [&] { apps.SyncNow(); start.Rescan(true); };  // Apps and Desktop catch up with the installed apps
        dock.onArrangeTray = [&] {
            if (statusBar && ydesk::TrayBridgeEnabled()) statusBar->OpenTray();
            else ydesk::ProductivityError(L"Enable the status bar and tray, then restart YDesk before arranging tray icons.", L"请先启用状态栏和托盘，并重启 YDesk，再整理托盘图标。");
        };
        if (statusBar) statusBar->onSettings = [&] {
            // The menu callback restores the original application explicitly;
            // queue Settings after that callback so it remembers this target.
            PostMessageW(dock.Hwnd(), ydesk::Dock::kSettingsMessage, 0, 0);
        };
        start.onVisibility = [&](bool open) { dock.SetStartOpen(open); };
        start.keepDockStartClick = [&](POINT at) { return dock.StartButtonContains(at); };
        if (ydesk::OwnStartEnabled()) {
            dock.onStart = [&](bool fromWindowsKey) {
                apps.DismissForAppSwitch();
                start.Toggle(fromWindowsKey);
            };
            // Only YDesk's Start is ever shown: Windows' own, if it comes up
            // anyway, gives way to it (and closes as it loses the front).
            dock.onWindowsStart = [&] {
                apps.DismissForAppSwitch();
                start.ShowOrFocus(true);
            };
        }
        dock.onApps = [&] { start.DismissForAppSwitch(); apps.Toggle(dock.Hwnd()); };
        dock.onBeforeActivate = [&] { apps.DismissForAppSwitch(); start.DismissForAppSwitch(); };
        apps.onVisibility = [&](bool open) {
            dock.SetLauncherOpen(open);
            corners.SetLauncherOpen(open);
            if (statusBar) statusBar->SetLauncherOpen(open);
        };
        dock.onHidden = [&](bool hidden) {
            corners.SetFullscreen(hidden);
            if (menuBar) menuBar->SetFullscreen(hidden);
            if (statusBar) statusBar->SetFullscreen(hidden);
        };
        dock.onWindowArrangementChanged = [&] { corners.WindowArrangementChanged(); };
        corners.UseWindowEvents(dock.HasWindowEvents());
        dock.onHidden(!IsWindowVisible(dock.Hwnd()));
        corners.onShown = [&] { dock.Raise(); };
        if (statusBar) statusBar->onApps = [&] { start.DismissForAppSwitch(); apps.Toggle(statusBar->Hwnd()); };
        std::unique_ptr<ydesk::NativeInputAnchor> inputAnchor;
        if (statusBar) inputAnchor = std::make_unique<ydesk::NativeInputAnchor>(statusBar->Hwnd());
        // Win+S/C use YDesk's searchable Start. Other native panels keep their current routes.
        dock.onVolumeStep = [&](int steps) {
            // Opening the native indicator before its adapter is ready would show
            // Windows' original panel. Keep a scrolling burst on the same route.
            if (hardwareOsd && (!hardwareOsd->Ready() || (dockVolumeOsd && dockVolumeOsd->Showing()))) {
                if (auto level = ydesk::StatusServices::StepDefaultVolume(steps)) {
                    try {
                        if (!dockVolumeOsd) dockVolumeOsd = std::make_unique<ydesk::GlassOsd>(gpu, wallpaper, instance);
                        dockVolumeOsd->Show(dock.Hwnd(), level->percent, level->muted);
                    } catch (...) {
                        ydesk::Log(L"Dock volume feedback failed: %08X", static_cast<unsigned>(winrt::to_hresult()));
                        dockVolumeOsd.reset();
                    }
                }
                return;
            }
            int remaining = hardwareOsd ? hardwareOsd->StepVolume(steps) : steps;
            if (remaining && statusBar) statusBar->StepVolume(remaining);
        };
        dock.onWinKey = [&](unsigned key) {
            unsigned shift = key & 0x10000u; key &= 0xFFFFu;
            if (statusBar && key == 'B') statusBar->OpenTray();
            else if (statusBar && key == VK_SPACE) statusBar->WinSpace(shift != 0);
            else if (key == 'V' && ydesk::ProductivityEnabled()) ydesk::LaunchProductivityTool(L"advanced-paste");
            else if (ydesk::OwnStartEnabled() && (key == 'S' || key == 'C')) {
                ydesk::Log(L"Launcher route: Win+%lc -> YDesk", static_cast<wchar_t>(key));
                apps.DismissForAppSwitch();
                start.ShowOrFocus();
            }
        };
        // All YDesk while it runs: the Windows taskbar hidden (and back as it was when YDesk quits).
        ydesk::NativeCover cover;
        startupStage(L"handlers wired");
        if (ydesk::CoverNativeDesktop()) cover.Apply();
        updateDesktopFiles();
        startupStage(L"Windows taskbar covered");
        std::optional<ydesk::BrowserTabWheel> browserTabWheel;
        if (!ydesk::SafeModeActive()) browserTabWheel.emplace(instance);
        if (ydesk::ProductivityEnabled()) ydesk::LaunchProductivityTool(L"startup");
        RegisterHotKey(nullptr, kQuitHotkey, MOD_CONTROL | MOD_ALT | MOD_SHIFT | MOD_NOREPEAT, 'Q');

        // Watchdog: if the UI thread stops answering, log what it was doing.
        std::atomic<bool> stopWatchdog{false};
        HANDLE wakeWatchdog = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        std::thread watchdog([&stopWatchdog, wakeWatchdog, hwnd = dock.Hwnd(), restarts = ArgNumber(L"--restarts")] {
            ydesk::BackgroundMaintenance maintenance;
            int stalled = 0;
            while (!stopWatchdog) {
                WaitForSingleObject(wakeWatchdog, 1000);  // a second, or until YDesk quits
                if (stopWatchdog) break;
                DWORD_PTR result = 0;
                if (SendMessageTimeoutW(hwnd, WM_NULL, 0, 0, SMTO_NORMAL, 2000, &result) || stopWatchdog) {
                    if (stalled) ydesk::Log(L"UI thread answering again");
                    stalled = 0;
                    if (!stopWatchdog) maintenance.Tick();
                    continue;
                }
                if (++stalled == 1 || stalled % 20 == 0) ydesk::Log(L"UI thread not answering (%d s) while: %ls", stalled * 3, ydesk::g_busyWith.load());
                if (stalled == 10 && restarts < kMaxRestarts) {  // about 30 s
                    ydesk::Log(L"restarting YDesk (restart %u of %u)", restarts + 1, kMaxRestarts);
                    RestartStuck(restarts);
                }
            }
        });

        MSG msg{};
        bool running = true;
        startupStage(L"message loop ready");
        if (HasArg(L"--settings")) PostMessageW(dock.Hwnd(), ydesk::Dock::kSettingsMessage, 0, 0);
        while (running) {
            if (dock.Animating() || apps.Animating() || start.Animating() || ydesk::FrameClock::Active()) {
                while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
                    if (msg.message == WM_QUIT || (msg.message == WM_HOTKEY && msg.wParam == kQuitHotkey)) running = false;
                    TranslateMessage(&msg);
                    DispatchMessageW(&msg);
                }
                if (!running) break;
                if (dock.Animating()) { ydesk::PerfScope perf(L"frame: Dock::Tick"); dock.Tick(); }
                if (apps.Animating()) { ydesk::PerfScope perf(L"frame: Apps::Tick"); apps.Tick(); }
                if (start.Animating()) { ydesk::PerfScope perf(L"frame: Start::Tick"); start.Tick(); }
                if (ydesk::FrameClock::Active()) { ydesk::PerfScope perf(L"frame: FrameClock"); ydesk::FrameClock::Step(); }  // menus and the Desktop box opening (glass_opening.h)
                {
                    ydesk::Busy busy(L"DwmFlush");
                    DwmFlush();  // one step per composition frame
                }
            } else {
                if (GetMessageW(&msg, nullptr, 0, 0) <= 0) break;
                if (msg.message == WM_HOTKEY && msg.wParam == kQuitHotkey) break;
                TranslateMessage(&msg);
                DispatchMessageW(&msg);
            }
        }
        stopWatchdog = true;
        SetEvent(wakeWatchdog);
        watchdog.join();
        CloseHandle(wakeWatchdog);
        UnregisterHotKey(nullptr, kQuitHotkey);
        wallpaper.Stop();  // no more frames for the dock's glass to draw
        // The separately installed PowerToys/Windhawk providers keep their
        // own lifecycle; YDesk does not stop them on exit.
    }
    return 0;
}
