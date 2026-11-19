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
#include <cstdio>
#include <optional>
#include <string>
#include <thread>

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

static constexpr UINT kCommand = WM_APP + 1;
static void Out(char const* fmt, ...);
static void Out(char const* fmt, ...) {
    va_list args; va_start(args, fmt); vprintf(fmt, args); va_end(args); printf("\n"); fflush(stdout);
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
        while (fgets(line, sizeof(line), stdin)) {
            std::string* text = new std::string(line);
            while (!text->empty() && (text->back() == '\n' || text->back() == '\r')) text->pop_back();
            PostThreadMessageW(mainThread, kCommand, 0, reinterpret_cast<LPARAM>(text));
            if (*text == "quit") return;
        }
        PostThreadMessageW(mainThread, kCommand, 0, reinterpret_cast<LPARAM>(new std::string("quit")));  // YDesk went away
    });
    // Exit if YDesk (the parent) dies without saying goodbye is handled by stdin EOF above.
    MSG msg;
    bool running = true;
    while (running && GetMessageW(&msg, nullptr, 0, 0) > 0) {
        if (msg.message == kCommand) {
            std::unique_ptr<std::string> cmd(reinterpret_cast<std::string*>(msg.lParam));
            if (*cmd == "enable") { toy->enable(); Out("enabled %d", toy->is_enabled() ? 1 : 0); }
            else if (*cmd == "disable") { toy->disable(); Out("enabled %d", toy->is_enabled() ? 1 : 0); }
            else if (cmd->rfind("hotkey ", 0) == 0) { bool swallow = toy->on_hotkey(static_cast<size_t>(atoi(cmd->c_str() + 7))); Out("hotkey-done %d", swallow ? 1 : 0); }
            else if (cmd->rfind("config ", 0) == 0) { int n = MultiByteToWideChar(CP_UTF8, 0, cmd->c_str() + 7, -1, nullptr, 0); std::wstring w(n, 0); MultiByteToWideChar(CP_UTF8, 0, cmd->c_str() + 7, -1, w.data(), n); toy->set_config(w.c_str()); Out("config-done"); }
            else if (*cmd == "hotkeyex") { toy->OnHotkeyEx(); Out("hotkey-done 0"); }
            else if (*cmd == "quit") running = false;
            continue;
        }
        TranslateMessage(&msg); DispatchMessageW(&msg);
    }
    if (toy->is_enabled() && !keep) toy->disable();
    if (!keep) toy->destroy();
    if (reader.joinable()) reader.detach();
    return 0;
}
