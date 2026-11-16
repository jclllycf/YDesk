// Read-only probe: which chords can this session register right now (RegisterHotKey)?
// Registers and immediately releases each chord. Usage: hotkey_probe [mods+key ...] e.g. WS+C CA+F9
// mods: W=Win C=Ctrl A=Alt S=Shift
#include <windows.h>
#include <cstdio>
#include <string>
#include <vector>

int wmain(int argc, wchar_t** argv) {
    std::vector<std::wstring> chords;
    for (int i = 1; i < argc; ++i) chords.push_back(argv[i]);
    if (chords.empty()) chords = {L"WS+C", L"CAS+C", L"WS+A", L"WS+T", L"WS+M", L"WS+R", L"WS+V", L"CAS+X", L"W+C", L"WS+P"};
    for (auto const& chord : chords) {
        auto plus = chord.find(L'+');
        if (plus == std::wstring::npos || plus + 2 != chord.size()) { wprintf(L"%ls  bad format\n", chord.c_str()); continue; }
        UINT mods = MOD_NOREPEAT;
        for (wchar_t m : chord.substr(0, plus)) mods |= m == L'W' ? MOD_WIN : m == L'C' ? MOD_CONTROL : m == L'A' ? MOD_ALT : m == L'S' ? MOD_SHIFT : 0;
        UINT key = chord.back();
        if (RegisterHotKey(nullptr, 1, mods, key)) { UnregisterHotKey(nullptr, 1); wprintf(L"%-8ls free (RegisterHotKey ok)\n", chord.c_str()); }
        else wprintf(L"%-8ls NOT registrable, error %lu%ls\n", chord.c_str(), GetLastError(), GetLastError() == ERROR_HOTKEY_ALREADY_REGISTERED ? L" (held by another process or Windows)" : L"");
    }
    return 0;
}
