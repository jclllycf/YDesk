// YDesk mod: Resource redirect. Icons and other resources a program loads from a system file (for example the
// icons in imageres.dll) come from an alternative file instead, for simple theming without touching system files.
// Written from the described behaviour. Rules live in a theme folder:
//   %LOCALAPPDATA%\YDesk\inject\resource-redirect.ini   [theme] path=<folder or theme.ini>
//   <theme>\theme.ini                                    [redirections]  %SystemRoot%\System32\imageres.dll=imageres.dll
// A right-hand name without a folder is relative to the theme folder. Only read-only resource loads are redirected:
//  - LoadLibraryExW with LOAD_LIBRARY_AS_DATAFILE / AS_IMAGE_RESOURCE (never an executable load),
//  - PrivateExtractIconsW, ExtractIconExW, ExtractIconW, SHDefExtractIconW (icons by file),
//  - LoadImageW with LR_LOADFROMFILE.
// The rule table is read when the mod starts; a missing or empty theme means nothing is redirected.
#include "../mod_runtime.h"
#include <shlobj.h>
#include <shellapi.h>
#include <map>
#include <string>

namespace {
std::map<std::wstring, std::wstring> g_rules;  // lower-case full path -> replacement full path

std::wstring Lower(std::wstring s) { for (auto& c : s) c = static_cast<wchar_t>(towlower(c)); return s; }
std::wstring Expand(std::wstring const& s) { wchar_t buf[MAX_PATH * 2]{}; DWORD n = ExpandEnvironmentStringsW(s.c_str(), buf, MAX_PATH * 2); return n ? buf : s; }

std::wstring DataDir() {
    PWSTR local = nullptr; std::wstring p;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &local))) p = std::wstring(local) + L"\\YDesk\\inject";
    CoTaskMemFree(local); return p;
}

void LoadRules() {
    std::wstring ini = DataDir() + L"\\resource-redirect.ini";
    wchar_t theme[MAX_PATH * 2]{}; GetPrivateProfileStringW(L"theme", L"path", L"", theme, MAX_PATH * 2, ini.c_str());
    if (!theme[0]) return;
    std::wstring themeIni = Expand(theme), folder;
    DWORD attrs = GetFileAttributesW(themeIni.c_str());
    if (attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_DIRECTORY)) { folder = themeIni; themeIni += L"\\theme.ini"; }
    else folder = themeIni.substr(0, themeIni.find_last_of(L'\\'));
    wchar_t section[16384]{};
    if (!GetPrivateProfileSectionW(L"redirections", section, 16384, themeIni.c_str())) return;
    for (wchar_t* p = section; *p; p += wcslen(p) + 1) {
        std::wstring line = p; size_t eq = line.find(L'=');
        if (eq == std::wstring::npos) continue;
        std::wstring from = Expand(line.substr(0, eq)), to = Expand(line.substr(eq + 1));
        if (to.find(L':') == std::wstring::npos && to.find(L"\\\\") != 0) to = folder + L"\\" + to;
        if (GetFileAttributesW(to.c_str()) == INVALID_FILE_ATTRIBUTES) continue;  // a rule whose replacement is missing is ignored
        g_rules[Lower(from)] = to;
    }
}

// Full path of a file name as a program would load it ("imageres.dll" means System32).
std::wstring Resolve(wchar_t const* path) {
    if (!path || !*path) return L"";
    std::wstring p = path;
    if (p.find(L'\\') == std::wstring::npos && p.find(L'/') == std::wstring::npos) {
        wchar_t sys[MAX_PATH]{}; GetSystemDirectoryW(sys, MAX_PATH); p = std::wstring(sys) + L"\\" + p;
    }
    return Lower(p);
}
wchar_t const* Redirect(wchar_t const* path, std::wstring& storage) {
    if (g_rules.empty()) return path;
    auto it = g_rules.find(Resolve(path));
    if (it == g_rules.end()) return path;
    storage = it->second; return storage.c_str();
}

using LoadLibraryExW_t = HMODULE(WINAPI*)(LPCWSTR, HANDLE, DWORD);
using PrivateExtractIconsW_t = UINT(WINAPI*)(LPCWSTR, int, int, int, HICON*, UINT*, UINT, UINT);
using ExtractIconExW_t = UINT(WINAPI*)(LPCWSTR, int, HICON*, HICON*, UINT);
using ExtractIconW_t = HICON(WINAPI*)(HINSTANCE, LPCWSTR, UINT);
using SHDefExtractIconW_t = HRESULT(WINAPI*)(LPCWSTR, int, UINT, HICON*, HICON*, UINT);
using LoadImageW_t = HANDLE(WINAPI*)(HINSTANCE, LPCWSTR, UINT, int, int, UINT);
LoadLibraryExW_t g_loadLibraryEx = nullptr; PrivateExtractIconsW_t g_privateExtract = nullptr; ExtractIconExW_t g_extractEx = nullptr;
ExtractIconW_t g_extract = nullptr; SHDefExtractIconW_t g_defExtract = nullptr; LoadImageW_t g_loadImage = nullptr;

HMODULE WINAPI HookLoadLibraryExW(LPCWSTR name, HANDLE file, DWORD flags) {
    std::wstring s;
    if (name && (flags & (LOAD_LIBRARY_AS_DATAFILE | LOAD_LIBRARY_AS_IMAGE_RESOURCE | LOAD_LIBRARY_AS_DATAFILE_EXCLUSIVE))) name = Redirect(name, s);
    return g_loadLibraryEx(name, file, flags);
}
UINT WINAPI HookPrivateExtractIconsW(LPCWSTR f, int i, int cx, int cy, HICON* icons, UINT* ids, UINT n, UINT flags) { std::wstring s; return g_privateExtract(Redirect(f, s), i, cx, cy, icons, ids, n, flags); }
UINT WINAPI HookExtractIconExW(LPCWSTR f, int i, HICON* large, HICON* small, UINT n) { std::wstring s; return g_extractEx(Redirect(f, s), i, large, small, n); }
HICON WINAPI HookExtractIconW(HINSTANCE h, LPCWSTR f, UINT i) { std::wstring s; return g_extract(h, Redirect(f, s), i); }
HRESULT WINAPI HookSHDefExtractIconW(LPCWSTR f, int i, UINT flags, HICON* large, HICON* small, UINT size) { std::wstring s; return g_defExtract(Redirect(f, s), i, flags, large, small, size); }
HANDLE WINAPI HookLoadImageW(HINSTANCE h, LPCWSTR name, UINT type, int cx, int cy, UINT flags) {
    std::wstring s;
    if ((flags & LR_LOADFROMFILE) && name) name = Redirect(name, s);
    return g_loadImage(h, name, type, cx, cy, flags);
}

bool Hook(wchar_t const* module, char const* function, void* detour, void** original) {
    HMODULE m = GetModuleHandleW(module); if (!m) m = LoadLibraryW(module);
    void* target = m ? reinterpret_cast<void*>(GetProcAddress(m, function)) : nullptr;
    return target && MH_CreateHook(target, detour, original) == MH_OK;
}

bool Init() {
    LoadRules();
    if (g_rules.empty()) return false;  // nothing to redirect: do not hook anything in this process
    bool ok = Hook(L"kernelbase.dll", "LoadLibraryExW", reinterpret_cast<void*>(&HookLoadLibraryExW), reinterpret_cast<void**>(&g_loadLibraryEx));
    Hook(L"user32.dll", "PrivateExtractIconsW", reinterpret_cast<void*>(&HookPrivateExtractIconsW), reinterpret_cast<void**>(&g_privateExtract));
    Hook(L"shell32.dll", "ExtractIconExW", reinterpret_cast<void*>(&HookExtractIconExW), reinterpret_cast<void**>(&g_extractEx));
    Hook(L"shell32.dll", "ExtractIconW", reinterpret_cast<void*>(&HookExtractIconW), reinterpret_cast<void**>(&g_extract));
    Hook(L"shell32.dll", "SHDefExtractIconW", reinterpret_cast<void*>(&HookSHDefExtractIconW), reinterpret_cast<void**>(&g_defExtract));
    Hook(L"user32.dll", "LoadImageW", reinterpret_cast<void*>(&HookLoadImageW), reinterpret_cast<void**>(&g_loadImage));
    return ok;
}
void Shutdown() {}
}  // namespace

YD_DEFINE_MOD(L"resredirect", Init, Shutdown)
