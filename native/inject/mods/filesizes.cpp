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
#include <chrono>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

namespace {
struct Entry { int state = 0; unsigned long long size = 0; ULONGLONG at = 0; };  // 0 queued, 1 known, 2 unavailable
std::mutex g_mutex; std::condition_variable g_wake;
std::unordered_map<std::wstring, Entry> g_cache; std::deque<std::wstring> g_queue;
std::atomic<bool> g_stop{false}; std::thread g_workers[4];
constexpr ULONGLONG kFresh = 120000, kBudget = 120000;
constexpr size_t kQueueLimit = 512;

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

// Total bytes of everything under 'path' (an absolute path), or false when it should not be shown. On the way, the totals of
// the folders up to three levels below it are noted too (`inner`), so opening one of them shows its sizes at once.
bool Measure(std::wstring const& path, unsigned long long& total, std::vector<std::pair<std::wstring, unsigned long long>>& inner) {
    if (IsNetwork(path)) return false;
    ULONGLONG start = GetTickCount64();
    struct Node { int parent; int depth; unsigned long long bytes; std::wstring name; };
    std::vector<Node> nodes;  // Deeper descendants contribute directly to their depth-three ancestor.
    std::vector<std::pair<std::wstring, int>> pending;  // (directory, node index)
    nodes.push_back({-1, 0, 0, {}}); pending.push_back({path, 0});
    while (!pending.empty()) {
        if (g_stop || GetTickCount64() - start > kBudget) return false;
        auto [dir, index] = std::move(pending.back()); pending.pop_back();
        std::wstring pattern = (dir.rfind(L"\\\\?\\", 0) == 0 ? L"" : L"\\\\?\\") + dir + L"\\*";
        WIN32_FIND_DATAW data;
        HANDLE find = FindFirstFileExW(pattern.c_str(), FindExInfoBasic, &data, FindExSearchNameMatch, nullptr, FIND_FIRST_EX_LARGE_FETCH);
        if (find == INVALID_HANDLE_VALUE) { if (index == 0) return false; continue; }  // an unreadable subfolder counts as empty
        int depth = nodes[index].depth;
        do {
            if (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
                if (!wcscmp(data.cFileName, L".") || !wcscmp(data.cFileName, L"..")) continue;
                if (data.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) continue;  // never follow junctions or symbolic links
                std::wstring child = dir + L"\\" + data.cFileName;
                int at = index;
                if (depth < 3) {
                    at = static_cast<int>(nodes.size());
                    nodes.push_back({index, depth + 1, 0, child});
                }
                pending.push_back({std::move(child), at});
            } else nodes[index].bytes += (static_cast<unsigned long long>(data.nFileSizeHigh) << 32) | data.nFileSizeLow;
            if (g_stop) { FindClose(find); return false; }
        } while (FindNextFileW(find, &data));
        FindClose(find);
    }
    for (size_t i = nodes.size(); i-- > 1;) nodes[nodes[i].parent].bytes += nodes[i].bytes;  // children always come after their parent
    total = nodes[0].bytes;
    for (size_t i = 1; i < nodes.size(); ++i) inner.emplace_back(std::move(nodes[i].name), nodes[i].bytes);
    return true;
}

// Sizes survive Explorer restarts: known totals are kept in inject\filesizes-cache.txt ("bytes<TAB>path" lines) and shown
// at once next time (then measured again in the background).
std::atomic<bool> g_dirty{false}; std::thread g_saver, g_guardTimer;
std::condition_variable g_shutdown;
bool StoppedWithin(std::chrono::seconds interval) {
    std::unique_lock lock(g_mutex);
    return g_shutdown.wait_for(lock, interval, [] { return g_stop.load(); });
}
std::wstring CacheFile() { return DataDir() + L"\\filesizes-cache.txt"; }
void LoadCache() {
    HANDLE file = CreateFileW(CacheFile().c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    if (file == INVALID_HANDLE_VALUE) return;
    LARGE_INTEGER size{}; GetFileSizeEx(file, &size);
    if (size.QuadPart <= 0 || size.QuadPart > 64ll * 1024 * 1024) { CloseHandle(file); return; }
    std::wstring text(static_cast<size_t>(size.QuadPart) / sizeof(wchar_t), L'\0'); DWORD got = 0;
    ReadFile(file, text.data(), static_cast<DWORD>(size.QuadPart), &got, nullptr); CloseHandle(file);
    std::lock_guard lock(g_mutex);
    size_t pos = 0;
    while (pos < text.size()) {
        size_t end = text.find(L'\n', pos); if (end == std::wstring::npos) end = text.size();
        size_t tab = text.find(L'\t', pos);
        if (tab != std::wstring::npos && tab < end) g_cache[text.substr(tab + 1, end - tab - 1)] = Entry{1, wcstoull(text.c_str() + pos, nullptr, 10), 0};  // at 0: stale, re-measured when asked
        pos = end + 1;
    }
}
void SaveCache() {
    std::wstring text;
    {
        std::lock_guard lock(g_mutex);
        size_t n = 0;
        for (auto const& [key, e] : g_cache) if (e.state == 1 && n++ < 50000) text += std::to_wstring(e.size) + L"\t" + key + L"\n";
    }
    std::wstring tmp = CacheFile() + L".tmp";
    HANDLE file = CreateFileW(tmp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
    if (file == INVALID_HANDLE_VALUE) return;
    DWORD put = 0; WriteFile(file, text.data(), static_cast<DWORD>(text.size() * sizeof(wchar_t)), &put, nullptr); CloseHandle(file);
    MoveFileExW(tmp.c_str(), CacheFile().c_str(), MOVEFILE_REPLACE_EXISTING);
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
        std::vector<std::pair<std::wstring, unsigned long long>> inner;
        DWORD attrs = GetFileAttributesW(path.c_str());
        if (attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_DIRECTORY)) ok = Measure(path, size, inner);
        bool changed;
        {
            std::lock_guard lock(g_mutex);
            ULONGLONG now = GetTickCount64();
            auto& e = g_cache[Lower(path)];
            changed = ok && !(e.state == 1 && e.size == size);
            e.state = ok ? 1 : 2; e.size = size; e.at = now;
            for (auto& [p, bytes] : inner) g_cache[Lower(p)] = Entry{1, bytes, now};
        }
        if (ok) g_dirty = true;
        if (changed && !g_stop) SHChangeNotify(SHCNE_UPDATEITEM, SHCNF_PATHW | SHCNF_FLUSHNOWAIT, path.c_str(), nullptr);  // Explorer asks again and now finds the number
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
            bool ok = bytes < 1024 ? (wsprintfW(text, L"%d KB", bytes ? 1 : 0), true)  // never bytes: KB is the smallest unit
                                   : SUCCEEDED(StrFormatByteSizeEx(bytes, SFBS_FLAGS_ROUND_TO_NEAREST_DISPLAYED_DIGIT, text, 64));
            if (ok) {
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

bool ReadOrQueueSize(std::wstring path, ULONGLONG now, PROPVARIANT& value) {
    auto key = Lower(path);
    std::lock_guard lock(g_mutex);
    auto it = g_cache.find(key);
    if (it != g_cache.end()) {
        auto const& cached = it->second;
        if (cached.state == 1) {
            value.vt = VT_UI8;
            value.uhVal.QuadPart = cached.size;
        }
        if (cached.state == 0 || now - cached.at <= kFresh) return false;
    }
    // Keep a rejected request eligible to retry when a worker frees a slot.
    if (g_queue.size() >= kQueueLimit) return false;
    g_queue.push_back(std::move(path));
    if (it == g_cache.end()) {
        try { g_cache.emplace(std::move(key), Entry{0, 0, now}); }
        catch (...) { g_queue.pop_back(); throw; }
    } else {
        auto& cached = it->second;
        if (cached.state == 2) cached.state = 0;
        cached.at = now;
    }
    return true;
}

HRESULT WINAPI HookGetSize(void* folder, ITEMID_CHILD const* child, void const* idFolder, PROPVARIANT* value) {
    HRESULT hr = g_getSize(folder, child, idFolder, value);
    if (hr != S_OK || !value || value->vt != VT_EMPTY || g_stop) return hr;  // files (and anything already answered) stay as Windows has them
    try {
        std::wstring path;
        if (FolderPath(folder, child, path) && ReadOrQueueSize(std::move(path), GetTickCount64(), *value)) g_wake.notify_one();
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
    LoadCache();
    g_stop = false;
    for (auto& t : g_workers) t = std::thread(Worker);
    g_saver = std::thread([] {
        while (!StoppedWithin(std::chrono::seconds(20))) if (g_dirty.exchange(false)) SaveCache();
    });
    g_guardTimer = std::thread([guard] {
        if (!StoppedWithin(std::chrono::seconds(30))) WritePrivateProfileStringW(L"guard", L"starts", L"0", guard.c_str());
    });
    return true;
}

void Shutdown() {
    { std::lock_guard lock(g_mutex); g_stop = true; }
    g_shutdown.notify_all();
    g_wake.notify_all();
    if (g_saver.joinable()) g_saver.join();
    if (g_guardTimer.joinable()) g_guardTimer.join();
    for (auto& t : g_workers) if (t.joinable()) t.join();
    if (g_dirty.exchange(false)) SaveCache();
}
}  // namespace

YD_DEFINE_MOD(L"filesizes", Init, Shutdown)
