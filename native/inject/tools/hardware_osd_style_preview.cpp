#include <windows.h>
#include <tlhelp32.h>
#include <cstdio>
#include <string_view>

#include "hardware_osd_style.h"

namespace {
namespace osd = ydesk::hardware_osd;
constexpr CLSID kClass{0xc736c087,0x4910,0x4c4e,{0x91,0xf0,0xeb,0x92,0x04,0x56,0x9c,0xb2}};

bool IsSystemExplorer(HANDLE process) {
    wchar_t image[MAX_PATH]{}, windows[MAX_PATH]{};
    DWORD length = ARRAYSIZE(image);
    auto root = GetWindowsDirectoryW(windows, ARRAYSIZE(windows));
    return root && root < ARRAYSIZE(windows) && QueryFullProcessImageNameW(process, 0, image, &length) &&
        length > root && !_wcsnicmp(windows, image, root) && !_wcsicmp(image + root, L"\\explorer.exe");
}

bool XamlAvailable(DWORD pid) {
    auto snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE, pid);
    if (snapshot == INVALID_HANDLE_VALUE) return false;
    bool available = false;
    bool conflict = false;
    MODULEENTRY32W entry{sizeof(entry)};
    for (BOOL more = Module32FirstW(snapshot, &entry); more; more = Module32NextW(snapshot, &entry)) {
        auto name = std::wstring_view{entry.szModule};
        available |= !_wcsicmp(entry.szModule, L"Windows.UI.Xaml.dll");
        if (name.starts_with(L"windows-11-taskbar-styler_") ||
            !_wcsicmp(entry.szModule, L"ydesk-shell-glass-tap.dll") ||
            !_wcsicmp(entry.szModule, L"ydesk-shell-panels-tap.dll") ||
            !_wcsicmp(entry.szModule, L"ydesk-hardware-indicators.dll") ||
            !_wcsicmp(entry.szModule, L"ydesk-hardware-osd.dll") ||
            !_wcsicmp(entry.szModule, L"ydesk-hardware-osd-glass.dll") ||
            !_wcsicmp(entry.szModule, L"ydxaml-tap.dll")) {
            wprintf(L"Explorer already has a XAML diagnostics consumer: %ls\n", entry.szModule);
            conflict = true;
        }
    }
    CloseHandle(snapshot);
    return available && !conflict;
}
}

int wmain(int argc, wchar_t** argv) {
    std::wstring_view mode = argc == 2 ? argv[1] : L"";
    bool shared = mode == L"--shared-observe" || mode == L"--shared-apply";
    bool apply = mode == L"--apply" || mode == L"--shared-apply";
    bool check = mode == L"--check";
    if (!shared && !apply && !check && mode != L"--observe") {
        wprintf(L"Usage: hardware-osd-style-preview --check | --observe | --apply | --shared-observe | --shared-apply\n");
        return 2;
    }

    DWORD pid = 0, ownSession = 0, targetSession = 0;
    // A restarted Explorer process can exist before it registers its shell
    // window. Start the trial clock only once that window has an owner.
    auto shellReadyDeadline = GetTickCount64() + (shared ? 15000 : 0);
    do {
        GetWindowThreadProcessId(GetShellWindow(), &pid);
        if (pid || GetTickCount64() >= shellReadyDeadline) break;
        Sleep(100);
    } while (true);
    if (!pid || !ProcessIdToSessionId(GetCurrentProcessId(), &ownSession) ||
        !ProcessIdToSessionId(pid, &targetSession) || ownSession != targetSession) {
        fwprintf(stderr, L"The current Windows session has no ready Explorer shell.\n");
        return 2;
    }
    auto process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | SYNCHRONIZE, FALSE, pid);
    if (!process) return 2;
    struct Close { HANDLE handle; ~Close() { CloseHandle(handle); } } close{process};
    if (!IsSystemExplorer(process)) return 2;
    if (!shared && !XamlAvailable(pid)) return 3;
    if (check) {
        wprintf(L"Explorer %lu: available for an exclusive XAML preview.\n", pid);
        return 0;
    }

    auto singleton = CreateMutexW(nullptr, FALSE, L"Local\\YDesk.HardwareOsdStyle.Trial");
    auto alreadyOpen = GetLastError() == ERROR_ALREADY_EXISTS;
    if (!singleton) return 1;
    Close closeSingleton{singleton};
    if (alreadyOpen) return 1;
    auto instance = GetModuleHandleW(nullptr);
    WNDCLASSW cls{};
    cls.lpfnWndProc = DefWindowProcW;
    cls.hInstance = instance;
    cls.lpszClassName = osd::kTrialWindow;
    if (!RegisterClassW(&cls)) return 1;
    auto window = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, cls.lpszClassName, nullptr, WS_POPUP,
                                   0, 0, 1, 1, nullptr, nullptr, instance, nullptr);
    if (!window) return 1;
    if (shared) {
        if (!SetPropW(window, osd::kTrialMode, reinterpret_cast<HANDLE>(apply ? 2 : 1))) return 1;
        const auto deadline = GetTickCount64() + 170000;
        bool acknowledged = false;
        while (WaitForSingleObject(process, 0) == WAIT_TIMEOUT && GetTickCount64() < deadline) {
            MSG message{};
            while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&message);
            if (!IsWindow(window)) break;
            if (!acknowledged && reinterpret_cast<UINT_PTR>(GetPropW(window, osd::kTrialSeen)) == pid) {
                wprintf(L"Explorer %lu: shared observer found the native hardware indicator root.\n", pid);
                fflush(stdout);
                acknowledged = true;
            }
            MsgWaitForMultipleObjectsEx(1, &process, 60, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
        }
        DestroyWindow(window);
        if (!acknowledged) wprintf(L"No hardware root acknowledgement from the shared observer.\n");
        return acknowledged ? 0 : 4;
    }
    wchar_t dll[MAX_PATH * 2]{};
    auto length = GetModuleFileNameW(nullptr, dll, ARRAYSIZE(dll));
    auto* base = length && length < ARRAYSIZE(dll) ? wcsrchr(dll, L'\\') : nullptr;
    if (!base || wcscpy_s(base + 1, ARRAYSIZE(dll) - (base + 1 - dll), L"hardware-osd-style-tap.dll") ||
        GetFileAttributesW(dll) == INVALID_FILE_ATTRIBUTES) return 2;

    if (FAILED(CoInitializeEx(nullptr, COINIT_MULTITHREADED))) return 1;
    auto xaml = LoadLibraryExW(L"Windows.UI.Xaml.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    using Initialize = HRESULT (WINAPI*)(PCWSTR,DWORD,PCWSTR,PCWSTR,CLSID,PCWSTR);
    auto initialize = xaml ? reinterpret_cast<Initialize>(GetProcAddress(xaml, "InitializeXamlDiagnosticsEx")) : nullptr;
    if (!initialize) return 1;
    auto deadline = GetTickCount64() + 170000;
    wchar_t data[96]{};
    swprintf(data, ARRAYSIZE(data), L"%llx %llu %u",
        static_cast<unsigned long long>(reinterpret_cast<UINT_PTR>(window)), deadline, apply ? 1u : 0u);
    bool subscribed = false;
    for (unsigned index = 1; index <= 12; ++index) {
        wchar_t endpoint[48]{};
        swprintf(endpoint, ARRAYSIZE(endpoint), L"VisualDiagConnection%u", index);
        auto hr = initialize(endpoint, pid, L"", dll, kClass, data);
        wprintf(L"%ls: %08X\n", endpoint, static_cast<unsigned>(hr));
        if (FAILED(hr)) break;
        subscribed = true;
    }
    fflush(stdout);
    if (!subscribed) return 1;
    while (WaitForSingleObject(process, 0) == WAIT_TIMEOUT && GetTickCount64() < deadline) {
        MSG message;
        while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&message);
        if (!IsWindow(window)) break;
        MsgWaitForMultipleObjectsEx(1, &process, 60, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
    }
    DestroyWindow(window);
    CoUninitialize();
    return 0;
}
