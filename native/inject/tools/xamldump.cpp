// Development tool: xamldump.exe <pid> <path to ydxaml-tap.dll>  attaches the XAML diagnostics tap to a process.
#include <windows.h>
#include <cstdio>
#include <initializer_list>
using Init_t = HRESULT(WINAPI*)(PCWSTR, DWORD, PCWSTR, PCWSTR, CLSID, PCWSTR);
static const CLSID CLSID_YdXamlTap = {0x9d7e1b10, 0x3c4a, 0x4e55, {0x8a, 0x61, 0x59, 0x44, 0x65, 0x73, 0x6b, 0x01}};
int wmain(int argc, wchar_t** argv) {
    if (argc < 3) { wprintf(L"usage: xamldump <pid> <tap dll>\n"); return 2; }
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    DWORD pid = wcstoul(argv[1], nullptr, 10);
    for (auto* lib : {L"Windows.UI.Xaml.dll", L"Microsoft.UI.Xaml.dll"}) {
        HMODULE m = LoadLibraryW(lib);
        auto init = m ? reinterpret_cast<Init_t>(GetProcAddress(m, "InitializeXamlDiagnosticsEx")) : nullptr;
        if (!init) { wprintf(L"%ls: no InitializeXamlDiagnosticsEx\n", lib); continue; }
        for (int i = 1; i < 60; ++i) {
            wchar_t name[64]; wsprintfW(name, L"VisualDiagConnection%d", i);
            HRESULT hr = init(name, pid, L"", argv[2], CLSID_YdXamlTap, nullptr);
            wprintf(L"%ls %ls -> %08X\n", lib, name, static_cast<unsigned>(hr));
            if (SUCCEEDED(hr)) return 0;
        }
    }
    return 1;
}
