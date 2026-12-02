// Helper executable: attaches ydesk-pt-tap.dll to a running WinUI 3 PowerToys or Command Palette process
// through its own Microsoft.Internal.FrameworkUdk.dll!InitializeXamlDiagnosticsEx(WinUIVisualDiagConnection%d).
#include <windows.h>
#include <tlhelp32.h>
#include <cstdio>
#include <string>

namespace {

using Init_t = HRESULT(WINAPI*)(PCWSTR, DWORD, PCWSTR, PCWSTR, CLSID, PCWSTR);
constexpr CLSID CLSID_YDeskPtTap = {0x6c2f41b8, 0x92a4, 0x4d7e, {0xa3, 0x19, 0x59, 0x44, 0x65, 0x73, 0x6b, 0x77}};

bool IsAllowedTarget(DWORD pid, std::wstring& udkPath) {
    DWORD targetSession = 0, ownSession = 0;
    if (!ProcessIdToSessionId(pid, &targetSession) || !ProcessIdToSessionId(GetCurrentProcessId(), &ownSession) ||
        targetSession != ownSession) return false;

    HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!h) return false;
    wchar_t img[1024]{};
    DWORD len = ARRAYSIZE(img);
    bool ok = QueryFullProcessImageNameW(h, 0, img, &len) != FALSE;
    CloseHandle(h);
    if (!ok) return false;

    wchar_t const* base = wcsrchr(img, L'\\');
    base = base ? base + 1 : img;
    bool allowed = !_wcsicmp(base, L"Microsoft.CmdPal.UI.exe") ||
                   (!_wcsnicmp(base, L"PowerToys.", 10) && _wcsicmp(base, L"PowerToys.exe") != 0);
    if (!allowed) return false;

    std::wstring folder(img, base - img);
    std::wstring candidate = folder + L"Microsoft.Internal.FrameworkUdk.dll";
    if (GetFileAttributesW(candidate.c_str()) != INVALID_FILE_ATTRIBUTES) {
        udkPath = std::move(candidate);
        return true;
    }

    // Fallback: locate loaded Microsoft.Internal.FrameworkUdk.dll inside target process modules.
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE, pid);
    if (snap != INVALID_HANDLE_VALUE) {
        MODULEENTRY32W me{sizeof(me)};
        for (BOOL more = Module32FirstW(snap, &me); more; more = Module32NextW(snap, &me)) {
            if (!_wcsicmp(me.szModule, L"Microsoft.Internal.FrameworkUdk.dll")) {
                udkPath = me.szExePath;
                break;
            }
        }
        CloseHandle(snap);
    }
    return !udkPath.empty();
}

bool AlreadyMapped(DWORD pid, wchar_t const* dllName) {
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE, pid);
    if (snap == INVALID_HANDLE_VALUE) return false;
    MODULEENTRY32W me{sizeof(me)};
    bool found = false;
    for (BOOL more = Module32FirstW(snap, &me); more; more = Module32NextW(snap, &me)) {
        if (!_wcsicmp(me.szModule, dllName)) { found = true; break; }
    }
    CloseHandle(snap);
    return found;
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
    if (argc < 2) return 2;
    DWORD pid = wcstoul(argv[1], nullptr, 10);
    int startConn = argc >= 3 ? _wtoi(argv[2]) + 1 : 1;
    if (startConn < 1) startConn = 1;

    std::wstring udkPath;
    if (!IsAllowedTarget(pid, udkPath)) return 2;

    wchar_t self[MAX_PATH]{};
    DWORD slen = GetModuleFileNameW(nullptr, self, ARRAYSIZE(self));
    wchar_t* slash = slen ? wcsrchr(self, L'\\') : nullptr;
    if (!slash) return 2;
    std::wstring tapDll(self, slash + 1);
    tapDll += L"ydesk-pt-tap.dll";
    if (GetFileAttributesW(tapDll.c_str()) == INVALID_FILE_ATTRIBUTES) return 2;

    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    HMODULE udk = LoadLibraryExW(udkPath.c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
    if (!udk) { CoUninitialize(); return 1; }
    auto init = reinterpret_cast<Init_t>(GetProcAddress(udk, "InitializeXamlDiagnosticsEx"));
    if (!init) { FreeLibrary(udk); CoUninitialize(); return 1; }

    int attached = startConn - 1;
    for (int i = startConn; i <= 16; ++i) {
        wchar_t conn[64];
        wsprintfW(conn, L"WinUIVisualDiagConnection%d", i);
        HRESULT hr = init(conn, pid, L"", tapDll.c_str(), CLSID_YDeskPtTap, nullptr);
        if (FAILED(hr)) break;
        attached = i;
    }

    if (attached >= startConn) {
        for (int wait = 0; wait < 25; ++wait) {
            if (AlreadyMapped(pid, L"ydesk-pt-tap.dll")) break;
            Sleep(30);
        }
    }

    FreeLibrary(udk);
    CoUninitialize();
    return attached > 0 ? (100 + attached) : 1;
}
