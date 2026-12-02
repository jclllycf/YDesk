// Apps and Desktop kept in step (user, 2026-11-19: "app是扫描出来的汇总，desktop是原本在桌面的快捷方式和未来新加入的应用
// 快捷方式，两者要能同步新应用"). Apps is the scan of everything installed; Desktop is what was on the desktop plus the apps
// that arrive later. YDesk remembers which apps it has already seen (%LOCALAPPDATA%\YDesk\app-sync.txt):
//  - the first time, every installed app is "seen", and the ones installed in the last 30 days (their Start menu shortcut
//    or program file is that new) come to the Desktop at once, so the recent downloads without a desktop shortcut are there;
//  - afterwards, an app that was not seen before is new: it is remembered and comes to the Desktop;
//  - an app with a real shortcut on the desktop is never listed twice.
// The desktop FOLDER is never touched: these are entries in YDesk's Desktop view (a list YDesk keeps), shown as shortcuts.
#pragma once

#include "apps_catalog.h"
#include "log.h"

#include <shlobj.h>

#include <algorithm>
#include <atomic>
#include <map>
#include <future>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <vector>

namespace ydesk {

inline std::wstring AppSyncPath() {
#ifdef YDESK_PREVIEW
    return (std::filesystem::path(LogPath()).parent_path() / L"app-sync.txt").wstring();
#else
    PWSTR local = nullptr;
    std::wstring path;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &local))) path = std::wstring(local) + L"\\YDesk\\app-sync.txt";
    CoTaskMemFree(local);
    return path;
#endif
}

inline bool AppSyncEnabled() { return GetPrivateProfileIntW(L"desktop", L"syncnew", 1, SettingsPath().c_str()) != 0; }

// When the app was installed, as far as the machine says: the creation time of its Start menu shortcut or of its program.
inline std::map<std::wstring, ULONGLONG> StartShortcutDates() {
    std::map<std::wstring, ULONGLONG> dates;
    for (auto folderId : {FOLDERID_CommonPrograms, FOLDERID_Programs}) {
        PWSTR base = nullptr;
        if (FAILED(SHGetKnownFolderPath(folderId, 0, nullptr, &base))) continue;
        std::wstring root = base;
        CoTaskMemFree(base);
        std::error_code ec;
        for (auto it = std::filesystem::recursive_directory_iterator(root, std::filesystem::directory_options::skip_permission_denied, ec);
             it != std::filesystem::recursive_directory_iterator(); it.increment(ec)) {
            if (ec) break;
            if (Lower(it->path().extension().wstring()) != L".lnk") continue;
            auto& date = dates[Lower(it->path().stem().wstring())];
            date = std::max(date, CatalogDate(it->path().wstring()));
        }
    }
    return dates;
}

inline ULONGLONG AppInstalledAt(CatalogItem const& item, std::map<std::wstring, ULONGLONG> const& dates) {
    auto match = dates.find(Lower(item.name));
    ULONGLONG newest = match == dates.end() ? 0 : match->second;
    constexpr wchar_t kPrefix[] = L"shell:AppsFolder\\";
    if (item.launch.rfind(kPrefix, 0) == 0)
        newest = std::max(newest, CatalogDate(ResolveAppIdPath(item.launch.substr(wcslen(kPrefix)))));
    return newest;
}

// Not for the Desktop: Windows' own tools and utilities (they are in Apps), and YDesk itself.
inline bool SkipForDesktop(CatalogItem const& app) {
    std::wstring key = Lower(app.launch);
    // Windows' own programs: by their folder (the System32 / SysWOW64 / Windows known-folder ids, or a path under the Windows folder).
    for (auto const* system : {L"shell:appsfolder\\{1ac14e77", L"shell:appsfolder\\{d65231b0", L"shell:appsfolder\\{f38bf404", L"shell:appsfolder\\{6d809377"})
        if (key.rfind(system, 0) == 0) return true;
    wchar_t windows[MAX_PATH]{}; GetWindowsDirectoryW(windows, MAX_PATH);
    if (key.find(Lower(windows)) != std::wstring::npos) return true;
    std::wstring name = Lower(app.name);
    for (auto const* word : {L"powershell", L"live captions", L"voice access", L"steps recorder", L"ydesk", L"undo blank desktop", L"restore windows taskbar", L"show windows taskbar", L"hyper-v"})
        if (name.find(word) != std::wstring::npos) return true;
    return app.group == kSystem ||key.find(L"\\ydesk\\") != std::wstring::npos ||key.find(L"ydesk.exe") != std::wstring::npos || key.find(L"ydesk-") != std::wstring::npos;
}

class AppSync {
public:
    static AppSync& Get() { static AppSync sync; return sync; }

    // Adds the synced apps to `desktop` (the desktop's own items); `apps` is the current scan of installed apps.
    // Returns how many apps were new this time.
    int Merge(std::vector<CatalogItem>& desktop, std::vector<CatalogItem> const& apps) {
        std::lock_guard lock(m_mutex);
        if (apps.empty()) return 0;  // a failed scan must not look like "everything was uninstalled"
        Load();
        int fresh = 0;
        if (!m_loaded) {  // the first time: all seen; the recent ones come to the Desktop
            ULONGLONG cutoff = NowFileTime() - 30ULL * 24 * 3600 * 10000000ULL;
            auto dates = StartShortcutDates();
            for (auto const& app : apps) {
                m_known.insert(Lower(app.launch));
                if (!SkipForDesktop(app) && AppInstalledAt(app, dates) >= cutoff) { m_synced.insert(Lower(app.launch)); ++fresh; Log(L"Apps: on the Desktop (recent): %ls", app.name.c_str()); }
            }
            m_loaded = true;
            Save();
        } else if (AppSyncEnabled()) {
            bool changed = false;
            for (auto const& app : apps) {
                std::wstring key = Lower(app.launch);
                if (m_known.insert(key).second) {
                    changed = true;
                    // Seen for the first time, but installed long ago (a store's games found by a newer scan): not new.
                    bool old = app.addedAt && app.addedAt < NowFileTime() - 30ULL * 24 * 3600 * 10000000ULL;
                    if (!old && !SkipForDesktop(app)) { m_synced.insert(key); ++fresh; Log(L"Apps: new app on the Desktop: %ls", app.name.c_str()); }
                }
            }
            if (changed) Save();
        } else {  // sync off: new apps are still remembered, so turning it on does not flood the Desktop
            bool changed = false;
            for (auto const& app : apps) changed |= m_known.insert(Lower(app.launch)).second;
            if (changed) Save();
        }
        // What the user took off the Desktop view (Apps, editing); the files themselves stay where they are.
        m_hiddenItems.clear();
        std::set<std::wstring> taken;  // (its shortcut taken off: the app itself does not step in for it)
        std::erase_if(desktop, [&](CatalogItem const& item) {
            if (!m_hidden.count(Lower(item.launch))) return false;
            taken.insert(Lower(item.name));
            m_hiddenItems.push_back(item);
            return true;
        });
        // What already sits on the desktop, by name or by shortcut target.
        std::set<std::wstring> onDesktop;
        for (auto const& item : desktop) { onDesktop.insert(Lower(item.launch)); onDesktop.insert(Lower(item.name)); }
        // Files the user picked (Apps, editing > Add > Choose files): as long as they are there.
        for (auto const& [key, path] : m_files) {
            if (onDesktop.count(key) || GetFileAttributesW(path.c_str()) == INVALID_FILE_ATTRIBUTES) continue;
            desktop.push_back(FileItem(path));
            onDesktop.insert(key);
            onDesktop.insert(Lower(desktop.back().name));
        }
        for (auto const& app : apps) {
            std::wstring key = Lower(app.launch);
            bool mine = m_added.count(key) != 0;  // put there by the user: whatever the setting says
            if (m_hidden.count(key) || (!mine && taken.count(Lower(app.name))) || (!mine && (!AppSyncEnabled() || !m_synced.count(key))) || onDesktop.count(key) || onDesktop.count(Lower(app.name))) continue;
            CatalogItem entry = app;
            entry.group = kShortcuts;
            desktop.push_back(std::move(entry));
        }
        return fresh;
    }

    // By the user's hand (Apps, editing): on the Desktop view, or off it. Nothing is installed, moved or deleted.
    void Show(std::wstring const& launch) {
        std::lock_guard lock(m_mutex);
        Load();
        ++m_generation;
        m_hidden.erase(Lower(launch));
        if (Lower(launch).starts_with(L"shell:appsfolder\\")) m_added.insert(Lower(launch));
        Save();
    }
    static CatalogItem FileItem(std::wstring const& path) {
        std::filesystem::path p(path);
        auto ext = Lower(p.extension().wstring());
        bool folder = (GetFileAttributesW(path.c_str()) & FILE_ATTRIBUTE_DIRECTORY) != 0;
        bool bare = ext == L".lnk" || ext == L".url" || ext == L".exe" || ext == L".appref-ms";
        return {bare ? p.stem().wstring() : p.filename().wstring(), path, path, DesktopGroupOf(p, folder), CatalogDate(path)};
    }
    void AddFile(std::wstring const& path) {
        std::lock_guard lock(m_mutex);
        Load();
        ++m_generation;
        m_hidden.erase(Lower(path));
        m_files[Lower(path)] = path;
        Save();
    }
    void Hide(CatalogItem const& item) {
        std::lock_guard lock(m_mutex);
        Load();
        ++m_generation;
        m_added.erase(Lower(item.launch));
        m_files.erase(Lower(item.launch));
        m_hidden.insert(Lower(item.launch));
        m_hiddenItems.push_back(item);
        Save();
    }
    // Goes up with each Show and Hide: a list read before one of them is out of date.
    unsigned Generation() const { return m_generation.load(); }
    std::vector<CatalogItem> HiddenItems() {
        std::lock_guard lock(m_mutex);
        return m_hiddenItems;
    }

    // "Sync now": everything the scan finds that was not seen is new (a rescan without waiting for the next change).
    void Reset() {
        std::lock_guard lock(m_mutex);
        m_loaded = false; m_known.clear(); m_synced.clear();
        DeleteFileW(AppSyncPath().c_str());
    }

private:
    static ULONGLONG NowFileTime() {
        FILETIME now{};
        GetSystemTimeAsFileTime(&now);
        return (static_cast<ULONGLONG>(now.dwHighDateTime) << 32) | now.dwLowDateTime;
    }
    void Load() {
        if (m_loaded) return;
        HANDLE file = CreateFileW(AppSyncPath().c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
        if (file == INVALID_HANDLE_VALUE) return;
        std::string bytes(static_cast<size_t>(GetFileSize(file, nullptr)), '\0');
        DWORD got = 0;
        if (!bytes.empty()) ReadFile(file, bytes.data(), static_cast<DWORD>(bytes.size()), &got, nullptr);
        CloseHandle(file);
        std::wstring text(MultiByteToWideChar(CP_UTF8, 0, bytes.data(), static_cast<int>(got), nullptr, 0), L'\0');
        MultiByteToWideChar(CP_UTF8, 0, bytes.data(), static_cast<int>(got), text.data(), static_cast<int>(text.size()));
        for (size_t at = 0; at < text.size();) {
            size_t end = text.find(L'\n', at);
            if (end == std::wstring::npos) end = text.size();
            std::wstring line = text.substr(at, end - at);
            at = end + 1;
            if (line.size() < 3) continue;
            if (line[0] == L'F') { m_files[Lower(line.substr(2))] = line.substr(2); continue; }
            (line[0] == L'S' ? m_synced : line[0] == L'A' ? m_added : line[0] == L'H' ? m_hidden : m_known).insert(line.substr(2));
        }
        m_loaded = !m_known.empty();
    }
    void Save() const {
        std::wstring path = AppSyncPath();
        if (path.empty()) return;
        CreateDirectoryW(path.substr(0, path.find_last_of(L'\\')).c_str(), nullptr);
        std::wstring text;
        for (auto const& k : m_known) text += L"K " + k + L"\n";
        for (auto const& k : m_synced) text += L"S " + k + L"\n";
        for (auto const& k : m_added) text += L"A " + k + L"\n";
        for (auto const& [k, path] : m_files) text += L"F " + path + L"\n";
        for (auto const& k : m_hidden) text += L"H " + k + L"\n";
        std::string bytes(WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0, nullptr, nullptr), '\0');
        WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), bytes.data(), static_cast<int>(bytes.size()), nullptr, nullptr);
        HANDLE file = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file == INVALID_HANDLE_VALUE) return;
        DWORD wrote = 0;
        WriteFile(file, bytes.data(), static_cast<DWORD>(bytes.size()), &wrote, nullptr);
        CloseHandle(file);
    }
    std::mutex m_mutex;
    std::set<std::wstring> m_known, m_synced, m_added, m_hidden;
    std::map<std::wstring, std::wstring> m_files;
    std::vector<CatalogItem> m_hiddenItems;
    std::atomic<unsigned> m_generation{0};
    bool m_loaded = false;
};

using MenuCatalog = std::pair<std::vector<CatalogItem>, std::vector<CatalogItem>>;

// Apps and Start share the initial Shell enumeration. In the desktop host,
// begin it alongside graphics initialization so icon prewarming starts sooner.
inline std::shared_future<MenuCatalog> InitialMenuCatalog(bool startEarly = false) {
    auto scan = [] {
        MenuCatalog catalog(LoadInstalledApps(), LoadDesktopItems());
        AppSync::Get().Merge(catalog.second, catalog.first);
        return catalog;
    };
    if (!startEarly) return std::async(std::launch::deferred, scan).share();
    return std::async(std::launch::async, [scan] {
        winrt::init_apartment(winrt::apartment_type::single_threaded);
        struct Apartment { ~Apartment() { winrt::uninit_apartment(); } } apartment;
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
        return scan();
    }).share();
}

// The worker keeps servicing icon jobs if the Shell throws during its first enumeration.
// A null result lets the UI retry without publishing a partial catalog or its default pins.
inline std::unique_ptr<MenuCatalog> TakeInitialMenuCatalog(std::shared_future<MenuCatalog> initial) {
    try {
        return std::make_unique<MenuCatalog>(initial.get());
    } catch (...) {
        Log(L"Menu catalog: initial enumeration failed; will retry");
        return {};
    }
}

}  // namespace ydesk
