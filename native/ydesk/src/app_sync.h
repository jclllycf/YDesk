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
inline ULONGLONG AppInstalledAt(CatalogItem const& item) {
    auto fileTime = [](std::wstring const& path) -> ULONGLONG {
        WIN32_FILE_ATTRIBUTE_DATA data{};
        if (!GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &data)) return 0;
        return (static_cast<ULONGLONG>(data.ftCreationTime.dwHighDateTime) << 32) | data.ftCreationTime.dwLowDateTime;
    };
    ULONGLONG newest = 0;
    constexpr wchar_t kPrefix[] = L"shell:AppsFolder\\";
    if (item.launch.rfind(kPrefix, 0) == 0) {
        std::wstring target = ResolveAppIdPath(item.launch.substr(wcslen(kPrefix)));
        if (!target.empty()) newest = std::max(newest, fileTime(target));
    }
    for (auto folderId : {FOLDERID_CommonPrograms, FOLDERID_Programs}) {
        PWSTR base = nullptr;
        if (FAILED(SHGetKnownFolderPath(folderId, 0, nullptr, &base))) continue;
        std::wstring root = base;
        CoTaskMemFree(base);
        std::error_code ec;
        for (auto it = std::filesystem::recursive_directory_iterator(root, std::filesystem::directory_options::skip_permission_denied, ec);
             it != std::filesystem::recursive_directory_iterator(); it.increment(ec)) {
            if (ec) break;
            if (Lower(it->path().extension().wstring()) == L".lnk" && Lower(it->path().stem().wstring()) == Lower(item.name)) newest = std::max(newest, fileTime(it->path().wstring()));
        }
    }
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
        std::set<std::wstring> present;
        for (auto const& app : apps) present.insert(Lower(app.launch));
        if (!m_loaded) {  // the first time: all seen; the recent ones come to the Desktop
            ULONGLONG cutoff = NowFileTime() - 30ULL * 24 * 3600 * 10000000ULL;
            for (auto const& app : apps) {
                m_known.insert(Lower(app.launch));
                if (!SkipForDesktop(app) && AppInstalledAt(app) >= cutoff) { m_synced.insert(Lower(app.launch)); ++fresh; Log(L"Apps: on the Desktop (recent): %ls", app.name.c_str()); }
            }
            m_loaded = true;
            Save();
        } else if (AppSyncEnabled()) {
            bool changed = false;
            for (auto const& app : apps) {
                std::wstring key = Lower(app.launch);
                if (m_known.insert(key).second) {
                    changed = true;
                    if (!SkipForDesktop(app)) { m_synced.insert(key); ++fresh; Log(L"Apps: new app on the Desktop: %ls", app.name.c_str()); }
                }
            }
            if (changed) Save();
        } else {  // sync off: new apps are still remembered, so turning it on does not flood the Desktop
            bool changed = false;
            for (auto const& app : apps) changed |= m_known.insert(Lower(app.launch)).second;
            if (changed) Save();
        }
        if (!AppSyncEnabled()) return fresh;
        // What already sits on the desktop, by name or by shortcut target.
        std::set<std::wstring> onDesktop;
        for (auto const& item : desktop) { onDesktop.insert(Lower(item.launch)); onDesktop.insert(Lower(item.name)); }
        for (auto const& app : apps) {
            std::wstring key = Lower(app.launch);
            if (!m_synced.count(key) || onDesktop.count(key) || onDesktop.count(Lower(app.name))) continue;
            CatalogItem entry = app;
            entry.group = kShortcuts;
            desktop.push_back(std::move(entry));
        }
        return fresh;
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
            (line[0] == L'S' ? m_synced : m_known).insert(line.substr(2));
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
        std::string bytes(WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0, nullptr, nullptr), '\0');
        WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), bytes.data(), static_cast<int>(bytes.size()), nullptr, nullptr);
        HANDLE file = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file == INVALID_HANDLE_VALUE) return;
        DWORD wrote = 0;
        WriteFile(file, bytes.data(), static_cast<DWORD>(bytes.size()), &wrote, nullptr);
        CloseHandle(file);
    }
    std::mutex m_mutex;
    std::set<std::wstring> m_known, m_synced;
    bool m_loaded = false;
};

}  // namespace ydesk
