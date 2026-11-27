// Development tool: xamldump.exe <pid> <path to ydxaml-tap.dll>  attaches the XAML diagnostics tap to a process.
#include <windows.h>
#include <tlhelp32.h>
#include <cstdio>
#include <cwchar>
#include <initializer_list>
#include <string>
using Init_t = HRESULT(WINAPI*)(PCWSTR, DWORD, PCWSTR, PCWSTR, CLSID, PCWSTR);
static const CLSID CLSID_YdXamlTap = {0x9d7e1b10, 0x3c4a, 0x4e55, {0x8a, 0x61, 0x59, 0x44, 0x65, 0x73, 0x6b, 0x01}};
static const CLSID CLSID_YDeskShellGlass = {0xe9ae4c3a, 0x6592, 0x48d6, {0x9b,0x84,0xf1,0xc9,0x88,0x17,0xf0,0x50}};
static const CLSID CLSID_YDeskTrayGlass = {0x9afbf144, 0x3d7f, 0x423d, {0x80,0xd9,0x12,0x52,0x95,0x11,0x67,0x2b}};
static const CLSID CLSID_YDeskNotification = {0x033e41c5, 0x77ac, 0x41e1, {0x8a,0xbe,0x1a,0x52,0xdc,0x07,0x58,0x31}};
static bool ShellGlassTarget(DWORD pid, bool tray, bool notification) {
    DWORD targetSession = 0, ownSession = 0;
    if (!ProcessIdToSessionId(pid, &targetSession) || !ProcessIdToSessionId(GetCurrentProcessId(), &ownSession) ||
        targetSession != ownSession) return false;
    HANDLE target = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!target) return false;
    wchar_t image[1024]{}, windows[MAX_PATH]{};
    DWORD length = ARRAYSIZE(image);
    bool read = QueryFullProcessImageNameW(target, 0, image, &length) != FALSE;
    CloseHandle(target);
    UINT rootLength = GetWindowsDirectoryW(windows, ARRAYSIZE(windows));
    if (!read || !rootLength || rootLength >= ARRAYSIZE(windows) || length <= rootLength ||
        _wcsnicmp(image, windows, rootLength) || image[rootLength] != L'\\') return false;
    auto* relative = image + rootLength + 1;
    if (tray) return !_wcsicmp(relative, L"explorer.exe");
    return (!notification && !_wcsicmp(relative, L"System32\\ShellHost.exe")) ||
           !_wcsicmp(relative, L"SystemApps\\ShellExperienceHost_cw5n1h2txyewy\\ShellExperienceHost.exe");
}

static int ExistingAdapter(DWORD pid, std::wstring const& dll, wchar_t const* adapterName) {
    HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE, pid);
    if (snapshot == INVALID_HANDLE_VALUE) return 0;
    int found = 0;
    MODULEENTRY32W module{sizeof(module)};
    for (BOOL more = Module32FirstW(snapshot, &module); more; more = Module32NextW(snapshot, &module)) {
        if (_wcsicmp(module.szModule, adapterName)) continue;
        if (_wcsicmp(module.szExePath, dll.c_str())) { found = 3; break; }
        found = 1;
    }
    CloseHandle(snapshot);
    return found;
}
// A shell host has one XAML core (UI thread) per view, and each core has its own diagnostic connection
// (VisualDiagConnection1, 2, ...). The Notification Center lives on a later one than the first, which is why the
// first-connection-only attach never saw its cards. Every run attaches the connections it has not attached before
// (the caller keeps the count and passes it as the third argument) and the host raises new ones as views are created, so the
// caller runs it again while a panel is open.
static int AttachAllViews(DWORD pid, std::wstring const& dll, wchar_t const* adapterName, CLSID clsid, int already) {
    HMODULE m = LoadLibraryExW(L"Windows.UI.Xaml.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    auto init = m ? reinterpret_cast<Init_t>(GetProcAddress(m, "InitializeXamlDiagnosticsEx")) : nullptr;
    if (!init) { wprintf(L"no InitializeXamlDiagnosticsEx\n"); return 1; }
    int attached = already, firstNew = already + 1;
    for (int i = firstNew; i < 64; ++i) {
        wchar_t name[64]; wsprintfW(name, L"VisualDiagConnection%d", i);
        HRESULT hr = init(name, pid, L"", dll.c_str(), clsid, nullptr);
        wprintf(L"%ls -> %08X\n", name, static_cast<unsigned>(hr));
        if (FAILED(hr)) break;  // (ERROR_NOT_FOUND: no further view yet)
        attached = i;
    }
    if (attached == 0) return 1;
    if (attached >= firstNew) {  // something was attached now: the adapter must be mapped before this reports success
        bool mapped = false;
        for (int probe = 0; probe < 30 && !mapped; ++probe) {
            mapped = ExistingAdapter(pid, dll, adapterName) == 1;
            if (!mapped) Sleep(40);
        }
        if (!mapped) { wprintf(L"The diagnostic connection did not load the adapter.\n"); return 1; }
    }
    return 100 + attached;  // 100 + the number of views attached so far: the caller passes it back next time
}
// --control-center: makes a shell host load YDesk's Control Center DLL (ydesk-control-center.dll beside this exe). XAML
// diagnostics loads the DLL named in the request into the host; the request itself is made with a class the DLL does not
// serve, so nothing is created from it, and the DLL (which pins itself on load) starts its mod from DllMain.
static int LoadControlCenter(DWORD pid) {
    if (!ShellGlassTarget(pid, false, false)) { wprintf(L"Rejected unsupported shell target.\n"); return 2; }
    wchar_t executable[MAX_PATH]{};
    DWORD length = GetModuleFileNameW(nullptr, executable, ARRAYSIZE(executable));
    auto* file = length && length < ARRAYSIZE(executable) ? wcsrchr(executable, L'\\') : nullptr;
    if (!file) return 2;
    std::wstring dll(executable, file + 1);
    dll += L"ydesk-control-center.dll";
    if (GetFileAttributesW(dll.c_str()) == INVALID_FILE_ATTRIBUTES) return 2;
    static const CLSID kNone = {0x4e0c3b0a, 0x6b1d, 0x4c55, {0x9a, 0x2e, 0x7d, 0x51, 0x0f, 0xb3, 0x42, 0x01}};
    wchar_t const* name = L"ydesk-control-center.dll";
    if (ExistingAdapter(pid, dll, name) == 1) return 0;
    if (ExistingAdapter(pid, dll, name) == 3) { wprintf(L"Another copy is resident.\n"); return 3; }
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    HMODULE m = LoadLibraryExW(L"Windows.UI.Xaml.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    auto init = m ? reinterpret_cast<Init_t>(GetProcAddress(m, "InitializeXamlDiagnosticsEx")) : nullptr;
    if (!init) return 1;
    for (int i = 1; i < 16; ++i) {
        wchar_t connection[64]; wsprintfW(connection, L"VisualDiagConnection%d", i);
        HRESULT hr = init(connection, pid, L"", dll.c_str(), kNone, nullptr);
        wprintf(L"%ls -> %08X\n", connection, static_cast<unsigned>(hr));
        for (int probe = 0; probe < 25; ++probe) {
            if (ExistingAdapter(pid, dll, name) == 1) return 0;
            Sleep(40);
        }
        if (hr == HRESULT_FROM_WIN32(ERROR_NOT_FOUND)) break;
    }
    return 1;
}
// --inject-control-center: loads the same DLL into a shell host as soon as the host exists, before it has made any window (the
// user chose this over a pre-warm, 2026-11-21): the host's LoadLibraryW runs on a thread YDesk starts in it. The DLL's mod then
// sees the panels' windows being created (its CreateWindowInBand hook) and styles them from their first frame, the first opening
// after a restart or sign-in included. Only ShellHost.exe and ShellExperienceHost.exe of Windows' own folders are accepted.
static int InjectControlCenter(DWORD pid) {
    if (!ShellGlassTarget(pid, false, false)) { wprintf(L"Rejected unsupported shell target.\n"); return 2; }
    wchar_t executable[MAX_PATH]{};
    DWORD length = GetModuleFileNameW(nullptr, executable, ARRAYSIZE(executable));
    auto* file = length && length < ARRAYSIZE(executable) ? wcsrchr(executable, L'\\') : nullptr;
    if (!file) return 2;
    std::wstring dll(executable, file + 1);
    dll += L"ydesk-control-center.dll";
    if (GetFileAttributesW(dll.c_str()) == INVALID_FILE_ATTRIBUTES) return 2;
    wchar_t const* name = L"ydesk-control-center.dll";
    int existing = ExistingAdapter(pid, dll, name);
    if (existing == 1) return 0;
    if (existing == 3) { wprintf(L"Another copy is resident.\n"); return 3; }
    HANDLE process = OpenProcess(PROCESS_CREATE_THREAD | PROCESS_QUERY_INFORMATION | PROCESS_VM_OPERATION | PROCESS_VM_WRITE | PROCESS_VM_READ,
                                 FALSE, pid);
    if (!process) { wprintf(L"OpenProcess %lu\n", GetLastError()); return 1; }
    size_t bytes = (dll.size() + 1) * sizeof(wchar_t);
    void* remote = VirtualAllocEx(process, nullptr, bytes, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    int result = 1;
    if (remote && WriteProcessMemory(process, remote, dll.c_str(), bytes, nullptr)) {
        auto load = reinterpret_cast<LPTHREAD_START_ROUTINE>(GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "LoadLibraryW"));
        if (HANDLE thread = CreateRemoteThread(process, nullptr, 0, load, remote, 0, nullptr)) {
            WaitForSingleObject(thread, 5000);
            DWORD loaded = 0;
            GetExitCodeThread(thread, &loaded);
            CloseHandle(thread);
            result = loaded ? 0 : 1;
            if (!loaded) wprintf(L"LoadLibraryW failed in the host\n");
        } else wprintf(L"CreateRemoteThread %lu\n", GetLastError());
    }
    if (remote) VirtualFreeEx(process, remote, 0, MEM_RELEASE);
    CloseHandle(process);
    return result;
}
int wmain(int argc, wchar_t** argv) {
    if (argc != 3 && argc != 4) { wprintf(L"usage: xamldump <pid> <tap dll | --shell-glass | --notification-glass | --tray-glass | --tray-glass-rescan | --tray-glass-preview> [view count or index]\n"); return 2; }
    DWORD pid = wcstoul(argv[1], nullptr, 10);
    if (!wcscmp(argv[2], L"--control-center")) return LoadControlCenter(pid);
    if (!wcscmp(argv[2], L"--inject-control-center")) return InjectControlCenter(pid);
    bool trayRescan = !wcscmp(argv[2], L"--tray-glass-rescan");
    bool liveHardware = !wcscmp(argv[2], L"--hardware-osd");
    bool trayPreview = liveHardware || !wcscmp(argv[2], L"--tray-glass-preview");
    bool tray = trayRescan || trayPreview || !wcscmp(argv[2], L"--tray-glass");
    bool notification = !wcscmp(argv[2], L"--notification-glass");
    bool shellGlass = tray || notification || !wcscmp(argv[2], L"--shell-glass");
    if (shellGlass && !ShellGlassTarget(pid, tray, notification)) { wprintf(L"Rejected unsupported shell target.\n"); return 2; }
    if (trayRescan || trayPreview) {
        // The installed tray adapter already owns the first view. Watch later
        // views, which can be created only when the hardware indicator opens.
        wchar_t* end = nullptr;
        auto view = argc == 4 ? wcstol(argv[3], &end, 10) : 0;
        if (!end || *end || view < (trayPreview ? 2 : 1) || view > 63) return 2;
        wchar_t local[MAX_PATH]{};
        auto length = GetEnvironmentVariableW(L"LOCALAPPDATA", local, ARRAYSIZE(local));
        if (!length || length >= ARRAYSIZE(local)) return 2;
        auto* name = L"ydesk-shell-glass-tap.dll";
        std::wstring dll = std::wstring(local) + L"\\Programs\\YDesk\\ShellGlass\\" + name;
        if (!liveHardware && ExistingAdapter(pid, dll, name) != 1) { wprintf(L"The installed tray adapter is not active.\n"); return 3; }
        auto apartment = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        if (FAILED(apartment)) return 1;
        int result = 1;
        if (trayPreview) {
            // Preview the separate hardware view. Never replace the tray's
            // first diagnostic connection or the installed DLL on disk.
            wchar_t executable[MAX_PATH]{};
            auto size = GetModuleFileNameW(nullptr, executable, ARRAYSIZE(executable));
            auto* separator = size && size < ARRAYSIZE(executable) ? wcsrchr(executable, L'\\') : nullptr;
            if (separator) {
                std::wstring candidate(executable, separator + 1);
                auto legacy = candidate + L"ydesk-shell-panels-tap.dll";
                auto previousHardware = candidate + L"ydesk-hardware-osd.dll";
                auto olderHardware = candidate + L"ydesk-hardware-indicators.dll";
                candidate += L"ydesk-hardware-osd-glass.dll";
                if (GetFileAttributesW(candidate.c_str()) == INVALID_FILE_ATTRIBUTES) candidate = previousHardware;
                if (GetFileAttributesW(candidate.c_str()) == INVALID_FILE_ATTRIBUTES) candidate = olderHardware;
                if ((!liveHardware && GetFileAttributesW(legacy.c_str()) != INVALID_FILE_ATTRIBUTES) ||
                    GetFileAttributesW(candidate.c_str()) == INVALID_FILE_ATTRIBUTES) candidate = legacy;
                HMODULE xaml = LoadLibraryExW(L"Windows.UI.Xaml.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
                auto initialize = xaml ? reinterpret_cast<Init_t>(GetProcAddress(xaml, "InitializeXamlDiagnosticsEx")) : nullptr;
                if (initialize && GetFileAttributesW(candidate.c_str()) != INVALID_FILE_ATTRIBUTES) {
                    wchar_t endpoint[48]{};
                    swprintf(endpoint, ARRAYSIZE(endpoint), L"VisualDiagConnection%ld", view);
                    auto data = liveHardware ? L"YDeskHardwareOsd" : L"YDeskHardwareOsdPreview";
                    auto hr = initialize(endpoint, pid, L"", candidate.c_str(), CLSID_YDeskTrayGlass, data);
                    wprintf(L"%ls -> %08X\n", endpoint, static_cast<unsigned>(hr));
                    result = FAILED(hr) ? 1 : 0;
                }
                if (xaml) FreeLibrary(xaml);
            }
        } else {
            result = AttachAllViews(pid, dll, name, CLSID_YDeskTrayGlass, static_cast<int>(view));
        }
        CoUninitialize();
        return result;
    }
    auto adapterName = notification ? L"ydesk-notification-panels-tap.dll" : L"ydesk-shell-panels-tap.dll";
    auto clsid = notification ? CLSID_YDeskNotification : shellGlass ? CLSID_YDeskShellGlass : CLSID_YdXamlTap;
    std::wstring dll = argv[2];
    if (shellGlass) {
        wchar_t executable[MAX_PATH]{};
        DWORD length = GetModuleFileNameW(nullptr, executable, ARRAYSIZE(executable));
        if (!length || length >= ARRAYSIZE(executable)) return 2;
        auto* file = wcsrchr(executable, L'\\');
        if (!file) return 2;
        dll.assign(executable, file + 1);
        dll += adapterName;
        if (GetFileAttributesW(dll.c_str()) == INVALID_FILE_ATTRIBUTES) return 2;
        int existing = ExistingAdapter(pid, dll, adapterName);
        if (tray && existing == 1) return 0;  // (Explorer: one connection, as before)
        if (existing == 3) { wprintf(L"Another preview adapter is resident. Wait for the shell's next normal start.\n"); return 3; }
    }
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    if (shellGlass && !tray) return AttachAllViews(pid, dll, adapterName, clsid, argc == 4 ? _wtoi(argv[3]) : 0);
    for (auto* lib : {L"Windows.UI.Xaml.dll", L"Microsoft.UI.Xaml.dll"}) {
        if (shellGlass && wcscmp(lib, L"Windows.UI.Xaml.dll")) continue;
        HMODULE m = shellGlass ? LoadLibraryExW(lib, nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32) : LoadLibraryW(lib);
        auto init = m ? reinterpret_cast<Init_t>(GetProcAddress(m, "InitializeXamlDiagnosticsEx")) : nullptr;
        if (!init) { wprintf(L"%ls: no InitializeXamlDiagnosticsEx\n", lib); continue; }
        for (int i = 1; i < 60; ++i) {
            wchar_t name[64]; wsprintfW(name, L"VisualDiagConnection%d", i);
            HRESULT hr = init(name, pid, L"", dll.c_str(), clsid, nullptr);
            wprintf(L"%ls %ls -> %08X\n", lib, name, static_cast<unsigned>(hr));
            if (SUCCEEDED(hr)) {
                if (!shellGlass) return 0;
                // XAML diagnostics can accept the request before loading the DLL.
                for (int probe = 0; probe < 30; ++probe) {
                    if (ExistingAdapter(pid, dll, adapterName) == 1) return 0;
                    Sleep(40);
                }
                wprintf(L"The diagnostic connection did not load the adapter.\n");
                return 1;
            }
        }
    }
    return 1;
}
