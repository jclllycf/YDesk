// Filesystem traversal and the persistent cache run outside Explorer.
#include "filesizes_ipc.h"
#include <shlobj.h>

#include <atomic>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

namespace {
using namespace ydesk::filesizes;
struct Entry { int state; unsigned long long size; ULONGLONG at; };
std::mutex g_mutex;
std::unordered_map<std::wstring, Entry> g_cache;
std::atomic<bool> g_stop{false};
constexpr ULONGLONG kBudget = 120000;
std::wstring g_cachePath;
std::wstring Lower(std::wstring s) { for (auto& c : s) c = static_cast<wchar_t>(towlower(c)); return s; }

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
        struct Search {
            HANDLE handle;
            ~Search() { if (handle != INVALID_HANDLE_VALUE) FindClose(handle); }
        } find{FindFirstFileExW(pattern.c_str(), FindExInfoBasic, &data, FindExSearchNameMatch, nullptr, FIND_FIRST_EX_LARGE_FETCH)};
        if (find.handle == INVALID_HANDLE_VALUE) { if (index == 0) return false; continue; }  // an unreadable subfolder counts as empty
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
            if (g_stop || GetTickCount64() - start > kBudget) return false;
        } while (FindNextFileW(find.handle, &data));
    }
    for (size_t i = nodes.size(); i-- > 1;) nodes[nodes[i].parent].bytes += nodes[i].bytes;  // children always come after their parent
    total = nodes[0].bytes;
    for (size_t i = 1; i < nodes.size(); ++i) inner.emplace_back(std::move(nodes[i].name), nodes[i].bytes);
    return true;
}

// Sizes survive Explorer restarts: known totals are kept in inject\filesizes-cache.txt ("bytes<TAB>path" lines) and shown
// at once next time (then measured again in the background).
std::atomic<bool> g_dirty{false};
void LoadCache() {
    HANDLE file = CreateFileW(g_cachePath.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (file == INVALID_HANDLE_VALUE) return;
    LARGE_INTEGER size{}; GetFileSizeEx(file, &size);
    if (size.QuadPart <= 0 || size.QuadPart > 64ll * 1024 * 1024) { CloseHandle(file); return; }
    std::wstring text;
    DWORD got = 0;
    try {
        text.resize(static_cast<size_t>(size.QuadPart) / sizeof(wchar_t));
        ReadFile(file, text.data(), static_cast<DWORD>(text.size() * sizeof(wchar_t)), &got, nullptr);
    } catch (...) {
        CloseHandle(file);
        throw;
    }
    CloseHandle(file);
    text.resize(got / sizeof(wchar_t));
    std::lock_guard lock(g_mutex);
    size_t pos = 0;
    while (pos < text.size()) {
        size_t end = text.find(L'\n', pos); if (end == std::wstring::npos) end = text.size();
        size_t tab = text.find(L'\t', pos);
        if (tab != std::wstring::npos && tab < end) g_cache[text.substr(tab + 1, end - tab - 1)] = Entry{1, wcstoull(text.c_str() + pos, nullptr, 10), 0};  // at 0: stale, re-measured when asked
        pos = end + 1;
    }
}
bool SaveCache() {
    std::wstring text;
    {
        std::lock_guard lock(g_mutex);
        size_t n = 0;
        for (auto const& [key, e] : g_cache) if (e.state == 1 && n++ < 50000) text += std::to_wstring(e.size) + L"\t" + key + L"\n";
    }
    std::wstring tmp = g_cachePath + L"." + std::to_wstring(GetCurrentProcessId()) + L".tmp";
    HANDLE file = CreateFileW(tmp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
    if (file == INVALID_HANDLE_VALUE) return false;
    DWORD length = static_cast<DWORD>(text.size() * sizeof(wchar_t)), put = 0;
    bool written = WriteFile(file, text.data(), length, &put, nullptr) && put == length;
    CloseHandle(file);
    if (written && MoveFileExW(tmp.c_str(), g_cachePath.c_str(), MOVEFILE_REPLACE_EXISTING)) return true;
    DeleteFileW(tmp.c_str());
    return false;
}

void SaveDirtyCache() noexcept {
    if (!g_dirty.exchange(false)) return;
    try {
        if (SaveCache()) return;
    } catch (...) {
        OutputDebugStringW(L"YDesk filesizes: could not serialize the size cache.\n");
    }
    g_dirty = true;
}

bool LockWhileRunning(Slot& slot) noexcept {
    while (!g_stop) {
        if (TryLock(slot)) return true;
        Sleep(1);
    }
    return false;
}

void Complete(Slot& slot, ULONGLONG bytes, bool known) noexcept {
    if (!LockWhileRunning(slot)) return;
    slot.bytes = bytes;
    slot.known = known;
    slot.measuredAt = GetTickCount64();
    slot.state = known ? Ready : Unavailable;
    Unlock(slot);
}

void MeasureSlot(Slot& slot) noexcept {
    ULONGLONG bytes = slot.bytes;
    bool known = slot.known;
    try {
        std::wstring path(slot.path);
        auto key = Lower(path);
        bool cachedFresh = false, cachedKnown = false;
        {
            std::lock_guard lock(g_mutex);
            auto cached = g_cache.find(key);
            if (cached != g_cache.end()) {
                if (cached->second.state == 1) {
                    bytes = cached->second.size;
                    known = true;
                }
                cachedFresh = cached->second.at && GetTickCount64() - cached->second.at < kFreshMs;
                cachedKnown = cached->second.state == 1;
            }
        }
        if (cachedFresh) {
            Complete(slot, bytes, cachedKnown);
            if (cachedKnown) SHChangeNotify(SHCNE_UPDATEITEM, SHCNF_PATHW | SHCNF_FLUSHNOWAIT, path.c_str(), nullptr);
            return;
        }
        // Give Explorer a disk-cached number while a fresh scan is in flight.
        if (known) {
            if (!LockWhileRunning(slot)) return;
            slot.bytes = bytes;
            slot.known = TRUE;
            Unlock(slot);
            SHChangeNotify(SHCNE_UPDATEITEM, SHCNF_PATHW | SHCNF_FLUSHNOWAIT, path.c_str(), nullptr);
        }
        std::vector<std::pair<std::wstring, unsigned long long>> inner;
        unsigned long long size = 0;
        DWORD attrs = GetFileAttributesW(path.c_str());
        bool ok = attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_DIRECTORY) &&
                  !(attrs & FILE_ATTRIBUTE_REPARSE_POINT) && Measure(path, size, inner);
        if (g_stop) return;
        {
            std::lock_guard lock(g_mutex);
            auto now = GetTickCount64();
            g_cache[key] = Entry{ok ? 1 : 2, size, now};
            for (auto& [child, total] : inner) g_cache[Lower(child)] = Entry{1, total, now};
        }
        Complete(slot, size, ok);
        if (ok) g_dirty = true;
        if (ok != known || (ok && size != bytes))
            SHChangeNotify(SHCNE_UPDATEITEM, SHCNF_PATHW | SHCNF_FLUSHNOWAIT, path.c_str(), nullptr);
    } catch (...) {
        Complete(slot, bytes, known);
        OutputDebugStringW(L"YDesk folder size worker: scan failed.\n");
    }
}

std::atomic<unsigned> g_nextSlot{0};

void Scan(Shared& shared, HANDLE pending, HANDLE parent, HANDLE stop) noexcept {
    HANDLE signals[]{stop, parent, pending};
    for (;;) {
        if (WaitForMultipleObjects(ARRAYSIZE(signals), signals, FALSE, INFINITE) != WAIT_OBJECT_0 + 2) return;
        const auto first = g_nextSlot.fetch_add(1);
        bool claimed = false;
        while (!claimed && !g_stop) {
            for (unsigned i = 0; i < kSlots; ++i) {
                auto& slot = shared.slots[(first + i) % kSlots];
                if (!TryLock(slot)) continue;
                claimed = slot.state == Requested;
                if (claimed) slot.state = Measuring;
                Unlock(slot);
                if (claimed) { MeasureSlot(slot); break; }
            }
            if (!claimed) Sleep(1);
        }
    }
}
}  // namespace

int wmain(int argc, wchar_t** argv) {
    if (argc != 5) return 1;
    HANDLE handles[4]{};
    for (int i = 0; i < 4; ++i) {
        wchar_t* end = nullptr;
        auto raw = wcstoull(argv[i + 1], &end, 16);
        if (!raw || !end || *end) return 2;
        handles[i] = reinterpret_cast<HANDLE>(static_cast<UINT_PTR>(raw));
    }
    auto* shared = static_cast<Shared*>(MapViewOfFile(handles[0], FILE_MAP_ALL_ACCESS, 0, 0, sizeof(Shared)));
    if (!shared || shared->protocol != kProtocol || !shared->cachePath[0] ||
        shared->cachePath[kPathSize - 1]) return 3;
    g_cachePath = shared->cachePath;
    try { LoadCache(); }
    catch (...) { OutputDebugStringW(L"YDesk folder size worker: existing cache could not be read.\n"); }
    std::thread workers[4];
    try {
        for (auto& worker : workers) worker = std::thread(Scan, std::ref(*shared), handles[1], handles[2], handles[3]);
        HANDLE exitSignals[]{handles[2], handles[3]};
        while (WaitForMultipleObjects(ARRAYSIZE(exitSignals), exitSignals, FALSE, 20000) == WAIT_TIMEOUT)
            SaveDirtyCache();
    } catch (...) {
        OutputDebugStringW(L"YDesk folder size worker: could not start scanning.\n");
    }
    g_stop = true;
    SetEvent(handles[3]);
    for (auto& worker : workers) if (worker.joinable()) worker.join();
    SaveDirtyCache();
    UnmapViewOfFile(shared);
    return 0;
}
