// YDesk PowerToys module host (built with MSVC: the original module DLLs are MSVC C++ objects with
// virtual tables, so the host must share that ABI). It replaces the PowerToys Runner for ONE module:
// it loads the original module interface DLL, calls powertoy_create(), and relays commands from YDesk.
// YDesk owns hotkeys, enablement and lifetime; the host owns nothing but the module object and a message pump.
//
// usage: ydesk-pt-host.exe <PowerToysDir> <module dll name>
// stdin  (one command per line): enable | disable | hotkey <index> | hotkeyex | config <json> | quit
// stdout (one line per event):   ready key=<key> name=<name> | hotkeys <n> then "hk <i> win ctrl shift alt vk" | ex <mods> <vk> | enabled <0|1> | error <text>
// Layout of PowertoyModuleIface follows src/modules/interface/powertoy_module_interface.h (v0.102.3101).
#include <windows.h>
#include <objbase.h>
#include <tlhelp32.h>
#include <cstdarg>
#include <cstdio>
#include <memory>
#include <optional>
#include <string>
#include <thread>
#include "tool_exclusions_monitor.h"

class Iface {
public:
    struct Hotkey { bool win = false, ctrl = false, shift = false, alt = false; unsigned char key = 0; int id = 0; bool isShown = true; };
    struct HotkeyEx { WORD modifiersMask = 0; WORD vkCode = 0; int id = 0; };
    virtual const wchar_t* get_name() = 0;
    virtual const wchar_t* get_key() = 0;
    virtual bool get_config(wchar_t* buffer, int* buffer_size) = 0;
    virtual void set_config(const wchar_t* config) = 0;
    virtual void call_custom_action(const wchar_t*) {}
    virtual void enable() = 0;
    virtual void disable() = 0;
    virtual bool is_enabled() = 0;
    virtual void destroy() = 0;
    virtual size_t get_hotkeys(Hotkey*, size_t) { return 0; }
    virtual std::optional<HotkeyEx> GetHotkeyEx() { return std::nullopt; }
    virtual void OnHotkeyEx() {}
    virtual bool on_hotkey(size_t) { return false; }
    virtual bool keep_track_of_pressed_win_key() { return false; }
    virtual UINT milliseconds_win_key_must_be_pressed() { return 0; }
    virtual void send_settings_telemetry() {}
    virtual bool is_enabled_by_default() const { return true; }
    virtual int gpo_policy_enabled_configuration() { return 0; }
};

static constexpr UINT kCommand = WM_APP + 1, kExclusionFocus = WM_APP + 2;
static void CALLBACK OnExclusionFocus(HWINEVENTHOOK, DWORD, HWND, LONG, LONG, DWORD, DWORD) {
    PostThreadMessageW(GetCurrentThreadId(), kExclusionFocus, 0, 0);
}
static void Out(char const* fmt, ...);
static void Out(char const* fmt, ...) {
    static SRWLOCK output = SRWLOCK_INIT;
    AcquireSRWLockExclusive(&output);
    va_list args; va_start(args, fmt); vprintf(fmt, args); va_end(args); printf("\n"); fflush(stdout);
    ReleaseSRWLockExclusive(&output);
}

// Shortcut Guide's 0.102.3101 overlay can fail fast when its module signals
// the WinUI shutdown path. The module already force-stops the overlay on
// timeout. Reap our own overlay first so it never enters the faulty path.
static void StopOwnedShortcutGuide(std::wstring const& runtime) {
    constexpr wchar_t relative[] = L"WinUI3Apps\\PowerToys.ShortcutGuide.exe";
    wchar_t expected[32768]{};
    auto length = GetFullPathNameW((runtime + relative).c_str(), ARRAYSIZE(expected), expected, nullptr);
    if (!length || length >= ARRAYSIZE(expected)) return;

    FILETIME observed{};
    GetSystemTimeAsFileTime(&observed);
    HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snapshot == INVALID_HANDLE_VALUE) return;
    PROCESSENTRY32W child{sizeof(child)};
    for (BOOL more = Process32FirstW(snapshot, &child); more; more = Process32NextW(snapshot, &child)) {
        if (child.th32ParentProcessID != GetCurrentProcessId() ||
            _wcsicmp(child.szExeFile, L"PowerToys.ShortcutGuide.exe") != 0) continue;
        HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | PROCESS_TERMINATE | SYNCHRONIZE,
                                     FALSE, child.th32ProcessID);
        if (!process) continue;
        FILETIME created{}, exited{}, kernel{}, user{};
        wchar_t image[32768]{};
        DWORD size = ARRAYSIZE(image);
        if (GetProcessTimes(process, &created, &exited, &kernel, &user) && CompareFileTime(&created, &observed) <= 0 &&
            QueryFullProcessImageNameW(process, 0, image, &size) && _wcsicmp(image, expected) == 0 &&
            WaitForSingleObject(process, 0) == WAIT_TIMEOUT && TerminateProcess(process, 0) &&
            WaitForSingleObject(process, 1500) == WAIT_OBJECT_0) {
            Out("stopped shortcut-guide overlay %lu", child.th32ProcessID);
        }
        CloseHandle(process);
    }
    CloseHandle(snapshot);
}

int wmain(int argc, wchar_t** argv) {
    // No crash pop-ups from this host or from the processes its module starts (they inherit the error mode).
    // Quick Accent's own exit path (Application.Exit in PowerAccent.UI) throws when it is told to stop, which
    // Windows otherwise reports with an "Exception Processing Message 0xc0000005" box on every YDesk restart.
    // The fault is still recorded in the Application event log.
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX);
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);  // the Runner is an MTA process; some modules (Find My Mouse) create a DispatcherQueue and need COM initialised
    if (argc != 3 && argc != 4) { Out("error usage"); return 2; }
    bool keep = argc == 4 && std::wstring(argv[3]) == L"keep";  // leave what enable()/config applied in place when the host exits (shell registrations)
    std::wstring dir = argv[1];
    if (!dir.empty() && dir.back() != L'\\') dir += L'\\';
    SetCurrentDirectoryW(dir.c_str());
    SetDllDirectoryW(dir.c_str());
    HMODULE module = LoadLibraryExW((dir + argv[2]).c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
    if (!module) { Out("error load %lu", GetLastError()); return 3; }
    using Create = Iface* (__cdecl*)();
    auto create = reinterpret_cast<Create>(GetProcAddress(module, "powertoy_create"));
    if (!create) { Out("error no powertoy_create"); return 4; }
    Iface* toy = create();
    if (!toy) { Out("error powertoy_create returned null"); return 5; }
    ydesk::ToolExclusionsMonitor exclusions(argv[2]);
    UINT_PTR exclusionsTimer = 0;
    HWINEVENTHOOK exclusionsFocus = nullptr;
    auto refreshExclusions = [&](bool initial) {
        exclusions.Refresh(GetForegroundWindow(), initial);
        exclusions.ApplyFindMyMouse([&](wchar_t const* json) { toy->set_config(json); });
    };
    const bool shortcutGuide = !_wcsicmp(argv[2], L"WinUI3Apps\\PowerToys.ShortcutGuideModuleInterface.dll");
    auto disable = [&] {
        if (exclusionsTimer) { KillTimer(nullptr, exclusionsTimer); exclusionsTimer = 0; }
        if (exclusionsFocus) { UnhookWinEvent(exclusionsFocus); exclusionsFocus = nullptr; }
        if (shortcutGuide) StopOwnedShortcutGuide(dir);
        toy->disable();
        exclusions.Stop();
    };
    // The parent can send enable as soon as it reads ready. Create the receiving queue first.
    MSG msg{};
    PeekMessageW(&msg, nullptr, WM_USER, WM_USER, PM_NOREMOVE);
    Out("ready key=%ls name=%ls", toy->get_key(), toy->get_name());
    {
        Iface::Hotkey keys[16]{};
        size_t n = toy->get_hotkeys(keys, 16);
        Out("hotkeys %zu", n);
        for (size_t i = 0; i < n && i < 16; ++i) Out("hk %zu %d %d %d %d %u", i, keys[i].win, keys[i].ctrl, keys[i].shift, keys[i].alt, keys[i].key);
        if (auto ex = toy->GetHotkeyEx()) Out("ex %u %u", ex->modifiersMask, ex->vkCode);
    }
    DWORD mainThread = GetCurrentThreadId();
    std::thread reader([mainThread] {
        static char line[65536];
        for (;;) {
            auto text = std::make_unique<std::string>(fgets(line, sizeof(line), stdin) ? line : "quit");
            while (!text->empty() && (text->back() == '\n' || text->back() == '\r')) text->pop_back();
            bool quits = *text == "quit";
            auto* command = text.release();
            if (!PostThreadMessageW(mainThread, kCommand, 0, reinterpret_cast<LPARAM>(command))) {
                DWORD error = GetLastError();
                delete command;
                Out("error command queue %lu", error);
            }
            if (quits) return;
        }
    });
    // Exit if YDesk (the parent) dies without saying goodbye is handled by stdin EOF above.
    bool running = true;
    while (running && GetMessageW(&msg, nullptr, 0, 0) > 0) {
        if (msg.message == kCommand) {
            std::unique_ptr<std::string> cmd(reinterpret_cast<std::string*>(msg.lParam));
            if (*cmd == "enable") {
                if (exclusions.NeedsMonitoring()) refreshExclusions(true);
                toy->enable();
                if (toy->is_enabled() && exclusions.NeedsMonitoring() && !exclusionsTimer) {
                    exclusionsFocus = SetWinEventHook(EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_FOREGROUND, nullptr,
                        OnExclusionFocus, 0, 0, WINEVENT_OUTOFCONTEXT);
                    exclusionsTimer = SetTimer(nullptr, 0, exclusionsFocus ? 500 : 200, nullptr);
                }
                Out("enabled %d", toy->is_enabled() ? 1 : 0);
            }
            else if (*cmd == "disable") { disable(); Out("enabled %d", toy->is_enabled() ? 1 : 0); }
            else if (cmd->rfind("hotkey ", 0) == 0) {
                bool swallow = !exclusions.SkipAlwaysOnTop(GetForegroundWindow()) && toy->on_hotkey(static_cast<size_t>(atoi(cmd->c_str() + 7)));
                Out("hotkey-done %d", swallow ? 1 : 0);
            }
            else if (cmd->rfind("config ", 0) == 0) { int n = MultiByteToWideChar(CP_UTF8, 0, cmd->c_str() + 7, -1, nullptr, 0); std::wstring w(n, 0); MultiByteToWideChar(CP_UTF8, 0, cmd->c_str() + 7, -1, w.data(), n); toy->set_config(w.c_str()); Out("config-done"); }
            else if (*cmd == "hotkeyex") { toy->OnHotkeyEx(); Out("hotkey-done 0"); }
            else if (*cmd == "quit") running = false;
            continue;
        }
        if ((msg.message == kExclusionFocus && exclusionsFocus) ||
            (msg.message == WM_TIMER && !msg.hwnd && exclusionsTimer && msg.wParam == exclusionsTimer)) {
            refreshExclusions(false);
            continue;
        }
        TranslateMessage(&msg); DispatchMessageW(&msg);
    }
    if (toy->is_enabled() && !keep) disable();
    if (!keep) toy->destroy();
    if (reader.joinable()) reader.detach();
    return 0;
}
