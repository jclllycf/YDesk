// ydesk-inject.exe: the YDesk Shell Adapter controller. A separate small process (never part of ydesk.exe)
// that loads YDesk's own mod DLLs (Mods\ydmod-<id>.dll) into the user's processes so that features that live
// inside other programs (folder picker, resource redirect, Explorer file sizes) work. Same idea as Windhawk,
// but narrow and under YDesk's control:
//  - only this user's processes in this session, same integrity (elevated, protected, AppContainer and 32-bit
//    processes are skipped, as are system hosts, games' folders and anti-cheat processes);
//  - each mod has its own include/exclude list in %LOCALAPPDATA%\YDesk\inject\mods.ini, re-read while running;
//  - new processes are picked up by polling the process list (250 ms);
//  - switching a mod off, quitting YDesk or the controller itself ending signals the mod's named unload event:
//    every instance removes its hooks and frees its DLL. Nothing stays behind.
// usage: ydesk-inject.exe --parent <ydesk pid>     (exits, unloading everything, when that process ends)
//        ydesk-inject.exe --unload-all            (signals every known mod to unload, then exits)
// mods.ini:  [folderpicker]  enabled=1  include=*  exclude=a.exe;b.exe
#include <windows.h>
#include <tlhelp32.h>
#include <psapi.h>
#include <dbghelp.h>
#include <shlobj.h>
#include <algorithm>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace {
constexpr wchar_t const* kKnownMods[] = {L"folderpicker", L"resredirect", L"filesizes"};

std::wstring Lower(std::wstring s) { for (auto& c : s) c = static_cast<wchar_t>(towlower(c)); return s; }

bool Match(std::wstring const& pattern, std::wstring const& text) {  // * and ? wildcards, case-insensitive
    std::wstring p = Lower(pattern), t = Lower(text);
    size_t pi = 0, ti = 0, star = std::wstring::npos, mark = 0;
    while (ti < t.size()) {
        if (pi < p.size() && (p[pi] == L'?' || p[pi] == t[ti])) { ++pi; ++ti; }
        else if (pi < p.size() && p[pi] == L'*') { star = pi++; mark = ti; }
        else if (star != std::wstring::npos) { pi = star + 1; ti = ++mark; }
        else return false;
    }
    while (pi < p.size() && p[pi] == L'*') ++pi;
    return pi == p.size();
}

std::vector<std::wstring> Split(std::wstring const& list) {
    std::vector<std::wstring> out;
    for (size_t at = 0; at < list.size();) {
        size_t end = list.find(L';', at); if (end == std::wstring::npos) end = list.size();
        std::wstring part = list.substr(at, end - at);
        while (!part.empty() && part.front() == L' ') part.erase(part.begin());
        while (!part.empty() && part.back() == L' ') part.pop_back();
        if (!part.empty()) out.push_back(part);
        at = end + 1;
    }
    return out;
}

struct ModConfig { std::map<DWORD, int> attempts; bool enabled = false; std::vector<std::wstring> include, exclude; std::wstring dll; HANDLE unload = nullptr; std::set<DWORD> done; };

std::wstring Dir() { wchar_t exe[MAX_PATH]{}; GetModuleFileNameW(nullptr, exe, MAX_PATH); std::wstring p = exe; return p.substr(0, p.find_last_of(L'\\')); }
std::wstring ConfigPath() {
    PWSTR local = nullptr; std::wstring p;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &local))) p = std::wstring(local) + L"\\YDesk\\inject\\mods.ini";
    CoTaskMemFree(local); return p;
}
std::wstring Ini(std::wstring const& path, wchar_t const* section, wchar_t const* key, wchar_t const* fallback) {
    wchar_t buf[2048]{}; GetPrivateProfileStringW(section, key, fallback, buf, 2048, path.c_str()); return buf;
}

// Processes that are never touched, whatever a mod's include list says.
bool NeverTouch(std::wstring const& name, std::wstring const& path) {
    static wchar_t const* names[] = {L"csrss.exe", L"wininit.exe", L"winlogon.exe", L"services.exe", L"lsass.exe", L"smss.exe", L"dwm.exe", L"fontdrvhost.exe",
        L"svchost.exe", L"sihost.exe", L"ctfmon.exe", L"conhost.exe", L"searchhost.exe", L"startmenuexperiencehost.exe", L"shellexperiencehost.exe", L"lockapp.exe",
        L"textinputhost.exe", L"runtimebroker.exe", L"taskhostw.exe", L"audiodg.exe", L"msedgewebview2.exe", L"windhawk.exe", L"ydesk.exe", L"ydesk-inject.exe",
        L"ydesk-pt-host.exe", L"easyanticheat.exe", L"easyanticheat_eos.exe", L"beservice.exe", L"battleye.exe", L"vgc.exe", L"vgtray.exe", L"faceit.exe", L"eac_launcher.exe", L"xigncode.exe"};
    std::wstring n = Lower(name);
    for (auto* x : names) if (n == x) return true;
    std::wstring p = Lower(path);
    for (auto* frag : {L"\\steamapps\\common\\", L"\\epic games\\", L"\\riot games\\", L"\\battle.net\\", L"\\ubisoft game launcher\\games\\", L"\\easyanticheat", L"\\battleye"})
        if (p.find(frag) != std::wstring::npos) return true;
    return false;
}

bool SameSessionAndMine(HANDLE process) {
    DWORD session = 0, mine = 0; ProcessIdToSessionId(GetCurrentProcessId(), &mine);
    if (!ProcessIdToSessionId(GetProcessId(process), &session) || session != mine) return false;
    HANDLE token = nullptr; if (!OpenProcessToken(process, TOKEN_QUERY, &token)) return false;
    DWORD appContainer = 0, size = 0;
    bool ok = GetTokenInformation(token, TokenIsAppContainer, &appContainer, sizeof(appContainer), &size) && !appContainer;
    CloseHandle(token); return ok;
}

bool Injected(DWORD pid, std::wstring const& dllName) {
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE | TH32CS_SNAPMODULE32, pid); if (snap == INVALID_HANDLE_VALUE) return false;
    MODULEENTRY32W me{sizeof(me)}; bool found = false;
    for (BOOL ok = Module32FirstW(snap, &me); ok; ok = Module32NextW(snap, &me)) if (!_wcsicmp(me.szModule, dllName.c_str())) { found = true; break; }
    CloseHandle(snap); return found;
}

bool Inject(DWORD pid, std::wstring const& dll) {
    HANDLE process = OpenProcess(PROCESS_CREATE_THREAD | PROCESS_QUERY_INFORMATION | PROCESS_VM_OPERATION | PROCESS_VM_WRITE | PROCESS_VM_READ, FALSE, pid);
    if (!process) return false;
    bool ok = false;
    BOOL wow = FALSE; IsWow64Process(process, &wow);
    if (!wow && SameSessionAndMine(process)) {
        size_t bytes = (dll.size() + 1) * sizeof(wchar_t);
        void* remote = VirtualAllocEx(process, nullptr, bytes, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
        if (remote && WriteProcessMemory(process, remote, dll.c_str(), bytes, nullptr)) {
            auto load = reinterpret_cast<LPTHREAD_START_ROUTINE>(GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "LoadLibraryW"));
            HANDLE thread = CreateRemoteThread(process, nullptr, 0, load, remote, 0, nullptr);
            if (thread) {
                if (WaitForSingleObject(thread, 5000) == WAIT_OBJECT_0) { DWORD code = 0; GetExitCodeThread(thread, &code); ok = code != 0; }
                CloseHandle(thread);
            }
        }
        if (remote) VirtualFreeEx(process, remote, 0, MEM_RELEASE);
    }
    CloseHandle(process);
    return ok;
}

// ---- Explorer file sizes: private-symbol resolution ----------------------------------------------------------------
// The filesizes mod hooks CFSFolder::_GetSize inside windows.storage.dll, a function with no export. Its address is
// found here, once per build of that DLL, from Microsoft's public symbols (a local copy of the PDB under
// %LOCALAPPDATA%\YDesk\inject\symbols; this program downloads nothing) and written to inject\symbols.ini together
// with the DLL's identity and the first bytes of the function. The mod refuses to hook if any of it does not match.
void PrepareFileSizeSymbols();

void Loadconfig(std::map<std::wstring, ModConfig>& mods, std::wstring const& ini) {
    for (auto* id : kKnownMods) {
        auto& m = mods[id];
        bool wasEnabled = m.enabled;
        m.enabled = Ini(ini, id, L"enabled", L"0") == L"1";
        m.include = Split(Ini(ini, id, L"include", L"*"));
        m.exclude = Split(Ini(ini, id, L"exclude", L""));
        m.dll = Dir() + L"\\Mods\\ydmod-" + id + L".dll";
        if (m.enabled && GetFileAttributesW(m.dll.c_str()) == INVALID_FILE_ATTRIBUTES) m.enabled = false;
        if (m.enabled && !m.unload) {
            std::wstring name = std::wstring(L"Local\\YDeskMod.") + id + L".Unload";
            m.unload = CreateEventW(nullptr, TRUE, FALSE, name.c_str());  // manual reset: every instance sees it
        }
        if (m.enabled && !wasEnabled && m.unload) ResetEvent(m.unload);
        if (m.enabled && !wasEnabled && !wcscmp(id, L"filesizes")) PrepareFileSizeSymbols();
        if (!m.enabled && wasEnabled && m.unload) { SetEvent(m.unload); m.done.clear(); }  // unload every instance
    }
}

void PrepareFileSizeSymbols() {
    std::wstring cache = ConfigPath(); cache = cache.substr(0, cache.find_last_of(L'\\'));
    std::wstring dir = cache; cache += L"\\symbols.ini";
    HMODULE module = LoadLibraryW(L"windows.storage.dll"); if (!module) return;
    auto* dos = reinterpret_cast<IMAGE_DOS_HEADER*>(module);
    auto* nt = reinterpret_cast<IMAGE_NT_HEADERS*>(reinterpret_cast<BYTE*>(module) + dos->e_lfanew);
    wchar_t stamp[32], size[32];
    wsprintfW(stamp, L"%08X", nt->FileHeader.TimeDateStamp); wsprintfW(size, L"%08X", nt->OptionalHeader.SizeOfImage);
    if (Ini(cache, L"windows.storage", L"stamp", L"") == stamp && Ini(cache, L"windows.storage", L"size", L"") == size && !Ini(cache, L"windows.storage", L"getsize", L"").empty()) return;  // already resolved for this build
    WritePrivateProfileStringW(L"windows.storage", L"getsize", L"", cache.c_str());
    WritePrivateProfileStringW(L"windows.storage", L"status", L"no symbols for this build of windows.storage.dll", cache.c_str());
    HANDLE process = GetCurrentProcess();
    SymSetOptions(SYMOPT_UNDNAME | SYMOPT_EXACT_SYMBOLS | SYMOPT_FAIL_CRITICAL_ERRORS);
    char path[MAX_PATH * 2]{}; WideCharToMultiByte(CP_UTF8, 0, (dir + L"\\symbols").c_str(), -1, path, sizeof(path), nullptr, nullptr);
    if (!SymInitialize(process, path, FALSE)) return;
    wchar_t file[MAX_PATH]{}; GetModuleFileNameW(module, file, MAX_PATH);
    char file8[MAX_PATH * 2]{}; WideCharToMultiByte(CP_UTF8, 0, file, -1, file8, sizeof(file8), nullptr, nullptr);
    DWORD64 base = SymLoadModuleEx(process, nullptr, file8, nullptr, reinterpret_cast<DWORD64>(module), nt->OptionalHeader.SizeOfImage, nullptr, 0);
    if (base) {
        struct Found { DWORD64 address = 0; int count = 0; } found;
        SymEnumSymbols(process, base, "CFSFolder::_GetSize", [](PSYMBOL_INFO info, ULONG, PVOID context) -> BOOL { auto* f = static_cast<Found*>(context); f->address = info->Address; ++f->count; return TRUE; }, &found);
        if (found.count == 1) {
            DWORD rva = static_cast<DWORD>(found.address - base);
            BYTE* code = reinterpret_cast<BYTE*>(module) + rva;
            wchar_t bytes[40]{}, rvaText[16];
            for (int i = 0; i < 12; ++i) wsprintfW(bytes + i * 2, L"%02X", code[i]);
            wsprintfW(rvaText, L"%08X", rva);
            WritePrivateProfileStringW(L"windows.storage", L"stamp", stamp, cache.c_str());
            WritePrivateProfileStringW(L"windows.storage", L"size", size, cache.c_str());
            WritePrivateProfileStringW(L"windows.storage", L"bytes", bytes, cache.c_str());
            WritePrivateProfileStringW(L"windows.storage", L"getsize", rvaText, cache.c_str());
            WritePrivateProfileStringW(L"windows.storage", L"status", L"ok", cache.c_str());
        }
        SymUnloadModule64(process, base);
    }
    SymCleanup(process);
}

void UnloadAll(std::map<std::wstring, ModConfig>& mods) {
    for (auto& [id, m] : mods) if (m.unload) SetEvent(m.unload);
    Sleep(1500);  // instances remove their hooks and free their DLL (mod_runtime.h)
}
}  // namespace

int wmain(int argc, wchar_t** argv) {
    DWORD parent = 0; bool unloadAll = false;
    for (int i = 1; i < argc; ++i) { if (!wcscmp(argv[i], L"--parent") && i + 1 < argc) parent = wcstoul(argv[++i], nullptr, 10); else if (!wcscmp(argv[i], L"--unload-all")) unloadAll = true; }
    if (unloadAll) {  // a manual kill switch: create-or-open each event and set it
        for (auto* id : kKnownMods) { std::wstring name = std::wstring(L"Local\\YDeskMod.") + id + L".Unload"; if (HANDLE e = OpenEventW(EVENT_MODIFY_STATE, FALSE, name.c_str())) { SetEvent(e); CloseHandle(e); } }
        return 0;
    }
    HANDLE single = CreateMutexW(nullptr, TRUE, L"Local\\YDesk.Inject");
    if (GetLastError() == ERROR_ALREADY_EXISTS) return 0;
    HANDLE parentProcess = parent ? OpenProcess(SYNCHRONIZE, FALSE, parent) : nullptr;
    std::wstring ini = ConfigPath();
    std::map<std::wstring, ModConfig> mods;
    FILETIME lastWrite{};
    DWORD self = GetCurrentProcessId();
    for (;;) {
        if (parentProcess && WaitForSingleObject(parentProcess, 0) == WAIT_OBJECT_0) break;
        WIN32_FILE_ATTRIBUTE_DATA info{};
        if (GetFileAttributesExW(ini.c_str(), GetFileExInfoStandard, &info) && CompareFileTime(&info.ftLastWriteTime, &lastWrite) != 0) { lastWrite = info.ftLastWriteTime; Loadconfig(mods, ini); }
        bool any = false; for (auto& [id, m] : mods) any |= m.enabled;
        if (!any && !mods.empty() && lastWrite.dwHighDateTime) { bool anyEvent = false; for (auto& [id, m] : mods) anyEvent |= m.unload != nullptr; if (anyEvent) { Sleep(1200); break; } }  // everything switched off: leave
        if (any) {
            HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
            if (snap != INVALID_HANDLE_VALUE) {
                PROCESSENTRY32W entry{sizeof(entry)}; std::set<DWORD> alive;
                for (BOOL ok = Process32FirstW(snap, &entry); ok; ok = Process32NextW(snap, &entry)) {
                    DWORD pid = entry.th32ProcessID; alive.insert(pid);
                    if (pid == self || pid <= 4) continue;
                    for (auto& [id, m] : mods) {
                        if (!m.enabled || m.done.count(pid)) continue;
                        m.done.insert(pid);  // decide once per process
                        std::wstring name = entry.szExeFile, path;
                        if (HANDLE p = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid)) { wchar_t buf[MAX_PATH * 2]{}; DWORD n = MAX_PATH * 2; if (QueryFullProcessImageNameW(p, 0, buf, &n)) path = buf; CloseHandle(p); }
                        if (path.empty() || NeverTouch(name, path)) continue;
                        bool included = false; for (auto const& pat : m.include) if (Match(pat, name)) { included = true; break; }
                        for (auto const& pat : m.exclude) if (Match(pat, name)) { included = false; break; }
                        if (!included) continue;
                        std::wstring dllName = m.dll.substr(m.dll.find_last_of(L'\\') + 1);
                        if (Injected(pid, dllName)) continue;
                        if (!Inject(pid, m.dll) && ++m.attempts[pid] < 6) m.done.erase(pid);  // a process that is still starting up: try again a few times
                    }
                }
                CloseHandle(snap);
                for (auto& [id, m] : mods) for (auto it = m.done.begin(); it != m.done.end();) it = alive.count(*it) ? std::next(it) : m.done.erase(it);
            }
        }
        Sleep(250);
    }
    UnloadAll(mods);
    return 0;
}
