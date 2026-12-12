// Filesystem traversal and the persistent cache run outside Explorer.
#include "filesizes_ipc.h"
#include <shlobj.h>

#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <deque>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

namespace {
using namespace ydesk::filesizes;
struct Entry { bool known; ULONGLONG size, at, used; };
std::mutex g_mutex;
std::unordered_map<std::wstring, Entry> g_cache;
std::atomic<bool> g_stop{false};
constexpr ULONGLONG kBudget = 120000;
constexpr size_t kSavedEntries = 50000;
constexpr ULONGLONG kDiskRank = 64ull * 1024 * 1024;
std::wstring g_cachePath;
std::wstring Lower(std::wstring s) { for (auto& c : s) c = static_cast<wchar_t>(towlower(c)); return s; }

bool IsNetwork(std::wstring const& p) {
    if (p.rfind(L"\\\\", 0) == 0) return true;
    if (p.size() >= 2 && p[1] == L':') { wchar_t root[4] = {p[0], L':', L'\\', 0}; return GetDriveTypeW(root) == DRIVE_REMOTE; }
    return false;
}

enum class ScanResult { More, Known, Unavailable, TimedOut };

// Keep a cursor only for the current directory. Yield between batches so a
// large tree cannot occupy a scan thread for its whole traversal.
class FolderScan {
public:
    struct Node { size_t parent; unsigned depth; ULONGLONG bytes; std::wstring path; };
    std::vector<Node> nodes;
    ~FolderScan() { Close(); }

    ScanResult Advance(std::wstring const& root) {
        if (!started) {
            started = GetTickCount64();
            if (IsNetwork(root)) return ScanResult::Unavailable;
            auto attrs = GetFileAttributesW(root.c_str());
            if (attrs == INVALID_FILE_ATTRIBUTES || !(attrs & FILE_ATTRIBUTE_DIRECTORY) ||
                (attrs & FILE_ATTRIBUTE_REPARSE_POINT)) return ScanResult::Unavailable;
            nodes.push_back({0, 0, 0, {}});
            pending.emplace_back(root, 0);
        }

        const auto slice = GetTickCount64();
        unsigned directories = 0, items = 0;
        for (;;) {
            if (g_stop || GetTickCount64() - started >= kBudget) return ScanResult::TimedOut;
            if (handle == INVALID_HANDLE_VALUE) {
                if (pending.empty()) {
                    for (size_t i = nodes.size(); i-- > 1;) nodes[nodes[i].parent].bytes += nodes[i].bytes;
                    return ScanResult::Known;
                }
                if (++directories > 16 || GetTickCount64() - slice >= 12) return ScanResult::More;
                auto entry = std::move(pending.back());
                pending.pop_back();
                dir = std::move(entry.first);
                index = entry.second;
                const bool first = dir == root;
                std::wstring pattern = (dir.starts_with(L"\\\\?\\") ? L"" : L"\\\\?\\") + dir + L"\\*";
                handle = FindFirstFileExW(pattern.c_str(), FindExInfoBasic, &data, FindExSearchNameMatch,
                                          nullptr, FIND_FIRST_EX_LARGE_FETCH);
                if (handle == INVALID_HANDLE_VALUE) {
                    if (first) return ScanResult::Unavailable;
                    continue;
                }
            }
            do {
                Record();
                if (!FindNextFileW(handle, &data)) { Close(); break; }
                if (++items % 128 == 0 && (g_stop || items >= 4096 || GetTickCount64() - slice >= 12))
                    return ScanResult::More;
            } while (true);
        }
    }

private:
    void Close() noexcept {
        if (handle != INVALID_HANDLE_VALUE) {
            FindClose(handle);
            handle = INVALID_HANDLE_VALUE;
        }
    }

    void Record() {
        if (!(data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) {
            nodes[index].bytes += (static_cast<ULONGLONG>(data.nFileSizeHigh) << 32) | data.nFileSizeLow;
            return;
        }
        if ((data.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) ||
            !wcscmp(data.cFileName, L".") || !wcscmp(data.cFileName, L"..")) return;
        std::wstring child = dir + L"\\" + data.cFileName;
        size_t destination = index;
        if (nodes[index].depth < 3) {
            destination = nodes.size();
            nodes.push_back({index, nodes[index].depth + 1, 0, child});
        }
        pending.emplace_back(std::move(child), destination);
    }

    ULONGLONG started = 0;
    std::vector<std::pair<std::wstring, size_t>> pending;
    std::wstring dir;
    size_t index = 0;
    HANDLE handle = INVALID_HANDLE_VALUE;
    WIN32_FIND_DATAW data{};
};

// Sizes survive Explorer restarts: known totals are kept in inject\filesizes-cache.txt ("bytes<TAB>path" lines) and shown
// at once next time (then measured again in the background).
std::atomic<bool> g_dirty{false};
void LoadCache() {
    HANDLE file = CreateFileW(g_cachePath.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (file == INVALID_HANDLE_VALUE) return;
    LARGE_INTEGER size{}; GetFileSizeEx(file, &size);
    if (size.QuadPart <= 0 || static_cast<ULONGLONG>(size.QuadPart) > kDiskRank) { CloseHandle(file); return; }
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
        if (tab != std::wstring::npos && tab < end) {
            auto rank = text.size() - pos;
            g_cache[text.substr(tab + 1, end - tab - 1)] = {true, wcstoull(text.c_str() + pos, nullptr, 10), 0, rank};
        }
        pos = end + 1;
    }
}
bool SaveCache() {
    std::vector<std::pair<std::wstring, Entry>> known;
    {
        std::lock_guard lock(g_mutex);
        known.reserve(g_cache.size());
        for (auto const& [key, entry] : g_cache) if (entry.known) known.emplace_back(key, entry);
    }
    auto recent = [](auto const& a, auto const& b) {
        if (a.second.used != b.second.used) return a.second.used > b.second.used;
        if (a.second.at != b.second.at) return a.second.at > b.second.at;
        return a.first < b.first;
    };
    const size_t count = std::min(known.size(), kSavedEntries);
    std::partial_sort(known.begin(), known.begin() + count, known.end(), recent);
    std::wstring text;
    for (size_t i = 0; i < count; ++i)
        text += std::to_wstring(known[i].second.size) + L"\t" + known[i].first + L"\n";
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

void Complete(Slot& slot, ULONGLONG bytes, bool known, ULONGLONG at) noexcept {
    if (!LockWhileRunning(slot)) return;
    slot.bytes = bytes;
    slot.known = known;
    slot.measuredAt = at;
    slot.state = known ? Ready : Unavailable;
    Unlock(slot);
}

struct Job {
    Slot& slot;
    std::wstring path, key;
    ULONGLONG bytes;
    bool known;
    FolderScan scan;
};

struct ScanQueue {
    std::mutex mutex;
    std::condition_variable wake;
    std::deque<std::unique_ptr<Job>> cold, refresh;

    void Push(std::unique_ptr<Job>& job) {
        {
            std::lock_guard lock(mutex);
            (job->known ? refresh : cold).push_back(std::move(job));
        }
        wake.notify_one();
    }

    std::unique_ptr<Job> Pop() {
        std::unique_lock lock(mutex);
        wake.wait(lock, [&] { return g_stop || !cold.empty() || !refresh.empty(); });
        if (g_stop) return {};
        auto& queue = cold.empty() ? refresh : cold;
        auto job = std::move(queue.front());
        queue.pop_front();
        return job;
    }
};

class SizeNotifications {
public:
    void Post(std::wstring const& path) noexcept {
        try {
            {
                std::lock_guard lock(mutex);
                if (stopping) return;
                paths.push_back(path);
            }
            wake.notify_one();
        } catch (...) {
            OutputDebugStringW(L"YDesk folder size worker: could not queue a shell update.\n");
        }
    }

    void Run() {
        std::vector<std::wstring> batch;
        for (;;) {
            {
                std::unique_lock lock(mutex);
                wake.wait(lock, [&] { return stopping || !paths.empty(); });
                if (stopping) return;
                paths.swap(batch);
            }
            for (auto const& path : batch) {
                if (g_stop) return;
                SHChangeNotify(SHCNE_UPDATEITEM, SHCNF_PATHW | SHCNF_FLUSHNOWAIT, path.c_str(), nullptr);
            }
            batch.clear();
        }
    }

    void Stop() {
        {
            std::lock_guard lock(mutex);
            stopping = true;
        }
        wake.notify_one();
    }

private:
    std::mutex mutex;
    std::condition_variable wake;
    std::vector<std::wstring> paths;
    bool stopping = false;
};

void Resolve(Slot& slot, ScanQueue& queue, SizeNotifications& notifications) noexcept {
    auto now = GetTickCount64();
    const auto shown = slot.bytes;
    const bool showing = slot.known;
    try {
        auto job = std::make_unique<Job>(slot, std::wstring(slot.path), std::wstring{}, shown, showing);
        job->key = Lower(job->path);
        Entry value{};
        {
            std::lock_guard lock(g_mutex);
            if (auto found = g_cache.find(job->key); found != g_cache.end()) {
                found->second.used = kDiskRank + now;
                value = found->second;
            }
        }
        if (value.at && now - value.at < kFreshMs) {
            Complete(slot, value.size, value.known, value.at);
            if (value.known != showing || (value.known && value.size != shown)) notifications.Post(job->path);
            return;
        }
        // Serve the saved index before scheduling any disk traversal.
        if (value.known && (!showing || value.size != shown)) {
            if (!LockWhileRunning(slot)) return;
            slot.bytes = job->bytes = value.size;
            slot.known = job->known = true;
            Unlock(slot);
            notifications.Post(job->path);
        }
        queue.Push(job);
    } catch (...) {
        Complete(slot, shown, showing, now);
        OutputDebugStringW(L"YDesk folder size worker: could not queue a scan.\n");
    }
}

void Finish(Job& job, ScanResult result, SizeNotifications& notifications) {
    auto now = GetTickCount64();
    if (result == ScanResult::TimedOut) {
        Complete(job.slot, job.bytes, job.known, now);
        return;
    }
    bool known = result == ScanResult::Known;
    auto size = known ? job.scan.nodes[0].bytes : 0;
    {
        std::lock_guard lock(g_mutex);
        auto& record = g_cache[job.key];
        if (known || record.known) g_dirty = true;
        record = {known, size, now, kDiskRank + now};
        if (known) {
            for (size_t i = 1; i < job.scan.nodes.size(); ++i) {
                auto const& node = job.scan.nodes[i];
                auto& child = g_cache[Lower(node.path)];
                child = {true, node.bytes, now, std::max(child.used, kDiskRank)};
            }
        }
    }
    Complete(job.slot, size, known, now);
    if (known != job.known || (known && size != job.bytes)) notifications.Post(job.path);
}

void Scan(ScanQueue& queue, SizeNotifications& notifications) noexcept {
    while (auto job = queue.Pop()) {
        try {
            auto result = job->scan.Advance(job->path);
            if (g_stop) return;
            if (result == ScanResult::More) queue.Push(job);
            else Finish(*job, result, notifications);
        } catch (...) {
            Complete(job->slot, job->bytes, job->known, GetTickCount64());
            OutputDebugStringW(L"YDesk folder size worker: scan failed.\n");
        }
    }
}

void Dispatch(Shared& shared, HANDLE pending, HANDLE parent, HANDLE stop, ScanQueue& queue,
              SizeNotifications& notifications) noexcept {
    HANDLE signals[]{stop, parent, pending};
    unsigned first = 0;
    for (;;) {
        if (WaitForMultipleObjects(ARRAYSIZE(signals), signals, FALSE, INFINITE) != WAIT_OBJECT_0 + 2) return;
        bool claimed = false;
        while (!claimed && !g_stop) {
            for (unsigned i = 0; i < kSlots; ++i) {
                auto& slot = shared.slots[(first + i) % kSlots];
                if (!TryLock(slot)) continue;
                claimed = slot.state == Requested;
                if (claimed) slot.state = Measuring;
                Unlock(slot);
                if (claimed) {
                    first = (first + i + 1) % kSlots;
                    Resolve(slot, queue, notifications);
                    break;
                }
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
    ScanQueue queue;
    SizeNotifications notifications;
    std::thread workers[4], dispatcher, notifier;
    try {
        notifier = std::thread(&SizeNotifications::Run, &notifications);
        for (auto& worker : workers) worker = std::thread(Scan, std::ref(queue), std::ref(notifications));
        dispatcher = std::thread(Dispatch, std::ref(*shared), handles[1], handles[2], handles[3], std::ref(queue), std::ref(notifications));
        HANDLE exitSignals[]{handles[2], handles[3]};
        while (WaitForMultipleObjects(ARRAYSIZE(exitSignals), exitSignals, FALSE, 20000) == WAIT_TIMEOUT)
            SaveDirtyCache();
    } catch (...) {
        OutputDebugStringW(L"YDesk folder size worker: could not start scanning.\n");
    }
    {
        std::lock_guard lock(queue.mutex);
        g_stop = true;
    }
    SetEvent(handles[3]);
    queue.wake.notify_all();
    notifications.Stop();
    if (dispatcher.joinable()) dispatcher.join();
    for (auto& worker : workers) if (worker.joinable()) worker.join();
    if (notifier.joinable()) notifier.join();
    SaveDirtyCache();
    UnmapViewOfFile(shared);
    return 0;
}
