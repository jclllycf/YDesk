// YDesk mod: Explorer folder sizes. The Size column of a Details view stays empty for folders; with this mod it shows
// the total size of each folder's contents. Written from the described behaviour.
//  - hooks CFSFolder::_GetSize in windows.storage.dll (address from inject\symbols.ini, resolved by ydesk-inject
//    from Microsoft's symbols; refuses to hook when the DLL's identity or the function's first bytes differ);
//  - a folder's size is computed on two background threads (never on Explorer's UI thread); until it is known the cell
//    stays empty, then Explorer is told the item changed (SHChangeNotify) and the next query returns the number;
//  - results are cached for two minutes; reparse-point folders (junctions, symlinks) are not entered; network
//    locations are skipped; a folder that takes more than two minutes stays empty;
//  - sizes are shown in the fitting unit (bytes, KB, MB, GB, TB) instead of always KB: the Size property's own
//    FormatForDisplay (IPropertyDescription vtable, from propsys) is hooked for System.Size only;
//  - crash guard: three starts in a row that did not stay alive for 30 s switch the mod off until YDesk re-enables it.
#include "../mod_runtime.h"
#include <shlobj.h>
#include <shlwapi.h>
#include <propsys.h>
#include <cstring>
#include <atomic>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>

namespace {
struct Entry { int state = 0; unsigned long long size = 0; ULONGLONG at = 0; };  // 0 queued, 1 known, 2 unavailable
std::mutex g_mutex; std::condition_variable g_wake;
std::unordered_map<std::wstring, Entry> g_cache; std::deque<std::wstring> g_queue;
std::atomic<bool> g_stop{false}; std::thread g_workers[2];
constexpr ULONGLONG kFresh = 120000, kBudget = 120000;

std::wstring DataDir() {
    PWSTR local = nullptr; std::wstring p;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &local))) p = std::wstring(local) + L"\\YDesk\\inject";
    CoTaskMemFree(local); return p;
}
std::wstring Lower(std::wstring s) { for (auto& c : s) c = static_cast<wchar_t>(towlower(c)); return s; }
std::wstring ReadIni(std::wstring const& file, wchar_t const* section, wchar_t const* key) { wchar_t buf[256]{}; GetPrivateProfileStringW(section, key, L"", buf, 256, file.c_str()); return buf; }

bool IsNetwork(std::wstring const& p) {
    if (p.rfind(L"\\\\", 0) == 0) return true;
    if (p.size() >= 2 && p[1] == L':') { wchar_t root[4] = {p[0], L':', L'\\', 0}; return GetDriveTypeW(root) == DRIVE_REMOTE; }
    return false;
}

// Total bytes of everything under 'path' (an absolute path), or false when it should not be shown.
bool Measure(std::wstring const& path, unsigned long long& total) {
    if (IsNetwork(path)) return false;
    ULONGLONG start = GetTickCount64();
    std::deque<std::wstring> pending; pending.push_back(path); total = 0;
    while (!pending.empty()) {
        if (g_stop || GetTickCount64() - start > kBudget) return false;
        std::wstring dir = std::move(pending.back()); pending.pop_back();
        std::wstring pattern = (dir.rfind(L"\\\\?\\", 0) == 0 ? L"" : L"\\\\?\\") + dir + L"\\*";
        WIN32_FIND_DATAW data;
        HANDLE find = FindFirstFileExW(pattern.c_str(), FindExInfoBasic, &data, FindExSearchNameMatch, nullptr, FIND_FIRST_EX_LARGE_FETCH);
        if (find == INVALID_HANDLE_VALUE) { if (dir == path) return false; continue; }  // an unreadable subfolder counts as empty
        do {
            if (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
                if (!wcscmp(data.cFileName, L".") || !wcscmp(data.cFileName, L"..")) continue;
                if (data.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) continue;  // never follow junctions or symbolic links
                pending.push_back(dir + L"\\" + data.cFileName);
            } else total += (static_cast<unsigned long long>(data.nFileSizeHigh) << 32) | data.nFileSizeLow;
            if (g_stop) { FindClose(find); return false; }
        } while (FindNextFileW(find, &data));
        FindClose(find);
    }
    return true;
}

void Worker() {
    for (;;) {
        std::wstring path;
        {
            std::unique_lock lock(g_mutex);
            g_wake.wait(lock, [] { return g_stop.load() || !g_queue.empty(); });
            if (g_stop) return;
            path = std::move(g_queue.front()); g_queue.pop_front();
        }
        unsigned long long size = 0; bool ok = false;
        DWORD attrs = GetFileAttributesW(path.c_str());
        if (attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_DIRECTORY)) ok = Measure(path, size);
        bool changed;
        {
            std::lock_guard lock(g_mutex);
            auto& e = g_cache[Lower(path)];
            changed = ok && !(e.state == 1 && e.size == size);
            e.state = ok ? 1 : 2; e.size = size; e.at = GetTickCount64();
        }
        if (changed && !g_stop) SHChangeNotify(SHCNE_UPDATEITEM, SHCNF_PATHW, path.c_str(), nullptr);  // Explorer asks again and now finds the number
    }
}

using GetSize_t = HRESULT(WINAPI*)(void*, ITEMID_CHILD const*, void const*, PROPVARIANT*);
GetSize_t g_getSize = nullptr;

bool FolderPath(void* folder, ITEMID_CHILD const* child, std::wstring& out) {
    auto* unknown = static_cast<IUnknown*>(folder);
    IPersistFolder2* persist = nullptr; IShellFolder* shell = nullptr; bool ok = false;
    if (SUCCEEDED(unknown->QueryInterface(IID_IPersistFolder2, reinterpret_cast<void**>(&persist))) && persist) {
        PIDLIST_ABSOLUTE pidl = nullptr;
        if (SUCCEEDED(persist->GetCurFolder(&pidl)) && pidl) {
            wchar_t parent[2048]{};
            if (SHGetPathFromIDListEx(pidl, parent, 2048, GPFIDL_DEFAULT) && parent[0] &&
                SUCCEEDED(unknown->QueryInterface(IID_IShellFolder, reinterpret_cast<void**>(&shell))) && shell) {
                STRRET name{};
                wchar_t leaf[MAX_PATH]{};
                if (SUCCEEDED(shell->GetDisplayNameOf(child, SHGDN_INFOLDER | SHGDN_FORPARSING, &name)) && SUCCEEDED(StrRetToBufW(&name, child, leaf, MAX_PATH)) && leaf[0]) {
                    out = parent; if (out.back() != L'\\') out += L'\\'; out += leaf;
                    if (out.rfind(L"\\\\?\\", 0) == 0) out.erase(0, 4);
                    ok = true;
                }
            }
            CoTaskMemFree(pidl);
        }
    }
    if (shell) shell->Release();
    if (persist) persist->Release();
    return ok;
}

// System.Size {B725F130-47EF-101A-A5F1-02608C9EEBAC},12
constexpr PROPERTYKEY kSizeKey{{0xB725F130, 0x47EF, 0x101A, {0xA5, 0xF1, 0x02, 0x60, 0x8C, 0x9E, 0xEB, 0xAC}}, 12};
using Format_t = HRESULT(STDMETHODCALLTYPE*)(IPropertyDescription*, REFPROPVARIANT, PROPDESC_FORMAT_FLAGS, LPWSTR*);
Format_t g_format = nullptr;
HRESULT STDMETHODCALLTYPE HookFormat(IPropertyDescription* self, REFPROPVARIANT value, PROPDESC_FORMAT_FLAGS flags, LPWSTR* out) {
    if (!g_stop && out && (value.vt == VT_UI8 || value.vt == VT_UI4)) {
        PROPERTYKEY key{};
        if (SUCCEEDED(self->GetPropertyKey(&key)) && !std::memcmp(&key, &kSizeKey, sizeof(key))) {
            unsigned long long bytes = value.vt == VT_UI8 ? value.uhVal.QuadPart : value.ulVal;
            wchar_t text[64]{};
            if (SUCCEEDED(StrFormatByteSizeEx(bytes, SFBS_FLAGS_ROUND_TO_NEAREST_DISPLAYED_DIGIT, text, 64))) {
                size_t n = (wcslen(text) + 1) * sizeof(wchar_t);
                if (auto* m = static_cast<LPWSTR>(CoTaskMemAlloc(n))) { std::memcpy(m, text, n); *out = m; return S_OK; }
            }
        }
    }
    return g_format(self, value, flags, out);
}
void HookSizeFormat() {
    using Get_t = HRESULT(WINAPI*)(REFPROPERTYKEY, REFIID, void**);
    HMODULE ps = GetModuleHandleW(L"propsys.dll"); if (!ps) ps = LoadLibraryW(L"propsys.dll");
    auto get = ps ? reinterpret_cast<Get_t>(GetProcAddress(ps, "PSGetPropertyDescription")) : nullptr;
    IPropertyDescription* d = nullptr;
    if (!get || FAILED(get(kSizeKey, __uuidof(IPropertyDescription), reinterpret_cast<void**>(&d))) || !d) return;
    void** vtable = *reinterpret_cast<void***>(d);
    MH_CreateHook(vtable[22], reinterpret_cast<void*>(&HookFormat), reinterpret_cast<void**>(&g_format));  // FormatForDisplay
    d->Release();
}

HRESULT WINAPI HookGetSize(void* folder, ITEMID_CHILD const* child, void const* idFolder, PROPVARIANT* value) {
    HRESULT hr = g_getSize(folder, child, idFolder, value);
    if (hr != S_OK || !value || value->vt != VT_EMPTY || g_stop) return hr;  // files (and anything already answered) stay as Windows has them
    try {
        std::wstring path;
        if (!FolderPath(folder, child, path)) return hr;
        std::wstring key = Lower(path);
        ULONGLONG now = GetTickCount64();
        bool queue = false;
        {
            std::lock_guard lock(g_mutex);
            auto it = g_cache.find(key);
            if (it == g_cache.end()) { g_cache[key] = Entry{0, 0, now}; queue = true; }
            else {
                Entry& e = it->second;
                if (e.state == 1) { value->vt = VT_UI8; value->uhVal.QuadPart = e.size; if (now - e.at > kFresh) { e.at = now; queue = true; } }  // old number now, a fresh one soon
                else if (e.state == 2 && now - e.at > kFresh) { e = Entry{0, 0, now}; queue = true; }
            }
            if (queue && g_queue.size() < 512) g_queue.push_back(path); else queue = false;
        }
        if (queue) g_wake.notify_one();
    } catch (...) {}
    return hr;
}

bool Init() {
    std::wstring dir = DataDir(), cache = dir + L"\\symbols.ini", guard = dir + L"\\filesizes-guard.ini";
    int starts = GetPrivateProfileIntW(L"guard", L"starts", 0, guard.c_str());
    if (starts >= 3) return false;  // it kept dying: stay off until YDesk resets the guard when the mod is switched on again
    HMODULE module = GetModuleHandleW(L"windows.storage.dll"); if (!module) module = LoadLibraryW(L"windows.storage.dll");
    if (!module) return false;
    auto* dos = reinterpret_cast<IMAGE_DOS_HEADER*>(module); auto* nt = reinterpret_cast<IMAGE_NT_HEADERS*>(reinterpret_cast<BYTE*>(module) + dos->e_lfanew);
    wchar_t stamp[32], size[32]; wsprintfW(stamp, L"%08X", nt->FileHeader.TimeDateStamp); wsprintfW(size, L"%08X", nt->OptionalHeader.SizeOfImage);
    if (ReadIni(cache, L"windows.storage", L"stamp") != stamp || ReadIni(cache, L"windows.storage", L"size") != size) return false;
    std::wstring rvaText = ReadIni(cache, L"windows.storage", L"getsize"), bytesText = ReadIni(cache, L"windows.storage", L"bytes");
    if (rvaText.empty() || bytesText.size() != 24) return false;
    BYTE* target = reinterpret_cast<BYTE*>(module) + wcstoul(rvaText.c_str(), nullptr, 16);
    for (int i = 0; i < 12; ++i) { wchar_t pair[3] = {bytesText[i * 2], bytesText[i * 2 + 1], 0}; if (target[i] != static_cast<BYTE>(wcstoul(pair, nullptr, 16))) return false; }
    wchar_t count[16]; wsprintfW(count, L"%d", starts + 1); WritePrivateProfileStringW(L"guard", L"starts", count, guard.c_str());  // counted only once everything matched and we are about to hook
    if (MH_CreateHook(target, reinterpret_cast<void*>(&HookGetSize), reinterpret_cast<void**>(&g_getSize)) != MH_OK) return false;
    HookSizeFormat();
    g_stop = false;
    for (auto& t : g_workers) t = std::thread(Worker);
    std::thread([guard] {  // alive for 30 s: this start counts as good
        for (int i = 0; i < 300 && !g_stop; ++i) Sleep(100);
        if (!g_stop) WritePrivateProfileStringW(L"guard", L"starts", L"0", guard.c_str());
    }).detach();
    return true;
}

void Shutdown() {
    g_stop = true; g_wake.notify_all();
    for (auto& t : g_workers) if (t.joinable()) t.join();
    Sleep(150);  // the 30 s timer thread sees g_stop and ends
}
}  // namespace

YD_DEFINE_MOD(L"filesizes", Init, Shutdown)
