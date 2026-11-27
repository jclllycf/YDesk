// Everything the Apps collection shows, in sections. The Apps tab: installed
// apps exactly as Start knows them (the shell's Apps folder: desktop programs
// and Store apps), without help files, web links or uninstallers, grouped by
// what they are for. The Desktop tab: everything that sits on the desktop
// (the user's and the public Desktop, plus Recycle Bin and the other system
// icons the user shows there), grouped by kind. Nothing is moved, copied or
// deleted.
#pragma once

#include "shell_apps.h"
#include "dock_pins.h"
#include "icon_cache.h"
#include "strings.h"

#include <knownfolders.h>
#include <shlguid.h>

#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <string>
#include <string_view>
#include <vector>

namespace ydesk {

// Section order on the Apps tab (names in UiStrings::appGroups).
enum AppGroup { kProductivity, kInternet, kAi, kDeveloper, kCreative, kMedia, kGames, kUtilities, kSystem, kOtherApps };
// Section order on the Desktop tab (names in UiStrings::desktopGroups).
enum DesktopGroup { kShortcuts, kFolders, kDocuments, kPictures, kArchives, kScripts, kOtherFiles, kSystemItems };

struct CatalogItem {
    std::wstring name;
    std::wstring launch;      // what ShellExecute opens
    std::wstring iconSource;  // shell parsing name for the icon
    int group = 0;
    ULONGLONG addedAt = 0;
};

inline ULONGLONG CatalogDate(FILETIME value) {
    return (static_cast<ULONGLONG>(value.dwHighDateTime) << 32) | value.dwLowDateTime;
}

inline ULONGLONG CatalogDate(std::wstring const& path) {
    WIN32_FILE_ATTRIBUTE_DATA attributes{};
    return !path.empty() && GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &attributes)
        ? CatalogDate(attributes.ftCreationTime) : 0;
}

inline constexpr PROPERTYKEY kLinkTargetParsingPath{{0xB9B4B3FC, 0x2B51, 0x4A42, {0xB5, 0xD8, 0x32, 0x41, 0x46, 0xAF, 0xCF, 0x25}}, 2};

inline bool HasAny(std::wstring const& text, std::initializer_list<wchar_t const*> words) {
    for (auto w : words) {
        if (text.find(w) != std::wstring::npos) return true;
    }
    return false;
}

inline bool IsAny(std::wstring const& text, std::initializer_list<wchar_t const*> words) {
    for (auto w : words) {
        if (text == w) return true;
    }
    return false;
}

inline bool LooksLikeUninstaller(std::wstring const& name) {
    std::wstring lower = Lower(name);
    return lower.find(L"uninstall") != std::wstring::npos || lower.find(L"卸载") != std::wstring::npos;
}

// Programs and Store apps only: not help files, read-mes or web links.
inline bool IsLaunchableApp(std::wstring const& id, std::wstring const& target) {
    std::wstring lid = Lower(id), path = !target.empty() ? Lower(target) : ResolveAppIdPath(id);
    for (auto const* s : {&lid, &path}) {
        if (s->starts_with(L"steam://") || s->starts_with(L"com.epicgames.launcher://")) return true;  // games
        if (s->find(L"://") != std::wstring::npos || s->starts_with(L"mailto:")) return false;          // web links
    }
    std::wstring ext = Lower(std::filesystem::path(path).extension().wstring());
    if (path.empty() || ext.empty()) return true;  // Store apps and apps with their own id
    return IsAny(ext, {L".exe", L".msc", L".cpl", L".bat", L".cmd", L".appref-ms", L".lnk"});
}

// What an app is for, from its name and where it lives. A best guess from
// well-known names; anything unknown goes to Other.
inline int AppGroupOf(std::wstring const& name, std::wstring const& id, std::wstring const& target) {
    std::wstring n = Lower(name), all = n + L"|" + Lower(id) + L"|" + Lower(target);
    if (HasAny(all, {L"steam://", L"com.epicgames.launcher://", L"\\steamapps\\", L"\\epic games\\", L"\\riot games\\", L"\\games\\"}) ||
        HasAny(n, {L"game", L"steam", L"epic games", L"battle.net", L"ubisoft", L"ea app", L"xbox", L"gog galaxy", L"riot client",
                   L"league of legends", L"genshin", L"honkai", L"minecraft", L"terraria", L"balatro", L"palworld", L"civilization",
                   L"counter-strike", L"persona", L"女神异闻录", L"游戏", L"r2modman", L"mod manager", L"mod管理", L"cheat engine", L"完美世界",
                   L"wegame", L"sogame", L"mtool", L"sam.picker", L"openspeedy"}))
        return kGames;
    if (HasAny(n, {L"chatgpt", L"openai", L"claude", L"copilot", L"gemini", L"codex", L"perplexity", L"lm studio", L"ollama", L"deepseek",
                   L"kimi", L"豆包", L"通义", L"文心", L"cherry studio", L"ai router"}))
        return kAi;
    if (HasAny(n, {L"visual studio", L"vs code", L"vscode", L"git bash", L"git gui", L"git cmd", L"github", L"gitkraken", L"sourcetree",
                   L"python", L"node.js", L"docker", L"powershell", L"terminal", L"wsl", L"ubuntu", L"debian", L"intellij", L"pycharm",
                   L"webstorm", L"clion", L"rider", L"goland", L"android studio", L"postman", L"cursor", L"antigravity", L"sublime",
                   L"notepad++", L"windsurf", L"unity", L"unreal", L"mysql", L"postgres", L"sql server", L"wireshark", L"cmake",
                   L"jetbrains", L"ghidra", L"x64dbg", L"dnspy", L"sysinternals", L"process monitor", L"process explorer", L"putty",
                   L"winscp", L"filezilla", L"hyper-v", L"virtualbox", L"vmware", L"sandbox", L"developer", L"sdk", L".net", L"java",
                   L"anaconda", L"jupyter", L"spyder", L"rstudio", L"matlab", L"dev home"}))
        return kDeveloper;
    if (HasAny(n, {L"photoshop", L"illustrator", L"premiere", L"after effects", L"lightroom", L"indesign", L"audition", L"blender",
                   L"krita", L"gimp", L"inkscape", L"davinci", L"resolve", L"blackmagic", L"obs studio", L"audacity", L"clip studio",
                   L"figma", L"affinity", L"paint", L"画图", L"clipchamp", L"capcut", L"剪映", L"upscayl", L"video2x", L"sharex", L"snipaste",
                   L"voicemeeter", L"fl studio", L"ableton", L"reaper", L"cubase", L"topaz", L"handbrake", L"shotcut", L"kdenlive",
                   L"spleeter", L"ultimate vocal", L"soundpad", L"recordly", L"iopaint", L"graphic eq", L"output matrix", L"camera",
                   L"photos", L"snipping tool", L"pixpin"}))
        return kCreative;
    if (HasAny(n, {L"spotify", L"网易云", L"cloudmusic", L"qq音乐", L"qqmusic", L"酷狗", L"kugou", L"foobar", L"potplayer", L"vlc",
                   L"mpc-hc", L"mpc-be", L"itunes", L"apple music", L"apple tv", L"netflix", L"bilibili", L"哔哩", L"media player",
                   L"movies & tv", L"films & tv", L"kodi", L"plex", L"tidal", L"musicbee", L"aimp", L"music", L"player", L"youtube",
                   L"twitch"}))
        return kMedia;
    if (IsAny(n, {L"access"}) ||
        HasAny(n, {L"word", L"excel", L"powerpoint", L"outlook", L"onenote", L"publisher", L"visio", L"project", L"wps", L"notion",
                   L"obsidian", L"evernote", L"typora", L"acrobat", L"pdf", L"foxit", L"calibre", L"kindle", L"readest", L"有道",
                   L"youdao", L"translat", L"翻译", L"ocr", L"to do", L"todo", L"calendar", L"sticky notes", L"notepad", L"xmind",
                   L"zotero", L"office", L"logseq", L"joplin", L"anki", L"marktext", L"libreoffice", L"folia", L"journal", L"whiteboard"}))
        return kProductivity;
    if (HasAny(n, {L"chrome", L"edge", L"firefox", L"opera", L"brave", L"vivaldi", L"browser", L"telegram", L"wechat", L"微信", L"qq",
                   L"discord", L"slack", L"teams", L"zoom", L"钉钉", L"dingtalk", L"企业微信", L"wecom", L"thunderbird", L"whatsapp",
                   L"skype", L"clash", L"v2ray", L"vpn", L"proxy", L"百度网盘", L"baidunetdisk", L"onedrive", L"dropbox", L"google drive",
                   L"icloud", L"qbittorrent", L"bitcomet", L"motrix", L"internet download", L"迅雷", L"thunder", L"adspower",
                   L"kde connect", L"uu远程", L"todesk", L"anydesk", L"teamviewer", L"remote desktop", L"mail", L"飞书", L"feishu",
                   L"lark", L"signal", L"weibo"}))
        return kInternet;
    if (HasAny(n, {L"everything", L"7-zip", L"winrar", L"bandizip", L"powertoys", L"windhawk", L"process lasso", L"processlasso",
                   L"cpu-z", L"gpu-z", L"hwinfo", L"crystaldisk", L"diskgenius", L"dism++", L"bcuninstaller", L"geek", L"revo",
                   L"ccleaner", L"mem reduct", L"standby", L"logitech", L"g hub", L"razer", L"afterburner", L"calculator",
                   L"character map", L"imdisk", L"ramdisk", L"spacesniffer", L"keymousego", L"autohotkey", L"clickrun", L"magpie",
                   L"lossless scaling", L"spacedesk", L"cleaner", L"backup", L"rufus", L"ventoy", L"translucenttb", L"rainmeter",
                   L"wallpaper engine", L"lively", L"privazer", L"tiez", L"contextmenu", L"envguard", L"apple devices", L"clock",
                   L"alarms", L"voice recorder", L"phone link", L"quick assist", L"zip", L"traymond", L"kando", L"zyperwin", L"图吧",
                   L"工具箱", L"benchmark", L"speed test", L"bongo", L"桌宠", L"mfiles"}))
        return kUtilities;
    if (IsAny(n, {L"run", L"store"}) ||
        HasAny(n, {L"settings", L"control panel", L"task manager", L"file explorer", L"administrative tools", L"windows tools",
                   L"command prompt", L"registry", L"event viewer", L"device manager", L"disk management", L"services",
                   L"system information", L"windows security", L"defender", L"windows update", L"recovery", L"on-screen keyboard",
                   L"narrator", L"magnifier", L"windows backup", L"get help", L"tips", L"microsoft store", L"accessibility",
                   L"windows "}))
        return kSystem;
    return kOtherApps;
}

// The shell's Apps folder (FOLDERID_AppsFolder): what Start's "All apps" lists.
inline std::vector<CatalogItem> LoadInstalledApps() {
    std::vector<CatalogItem> items;
    winrt::com_ptr<IShellItem> folder;
    if (FAILED(SHGetKnownFolderItem(FOLDERID_AppsFolder, KF_FLAG_DEFAULT, nullptr, IID_PPV_ARGS(folder.put())))) return items;
    winrt::com_ptr<IEnumShellItems> children;
    if (FAILED(folder->BindToHandler(nullptr, BHID_EnumItems, IID_PPV_ARGS(children.put())))) return items;
    winrt::com_ptr<IShellItem> child;
    while (children->Next(1, child.put(), nullptr) == S_OK) {
        wchar_t* name = nullptr;
        wchar_t* id = nullptr;
        if (SUCCEEDED(child->GetDisplayName(SIGDN_NORMALDISPLAY, &name)) && SUCCEEDED(child->GetDisplayName(SIGDN_PARENTRELATIVEPARSING, &id)) &&
            name && id && !LooksLikeUninstaller(name)) {
            std::wstring target;
            if (auto item2 = child.try_as<IShellItem2>()) {
                wchar_t* t = nullptr;
                if (SUCCEEDED(item2->GetString(kLinkTargetParsingPath, &t)) && t) target = t;
                CoTaskMemFree(t);
            }
            if (IsLaunchableApp(id, target)) {
                std::wstring parsing = std::wstring(L"shell:AppsFolder\\") + id;
                FILETIME created{};
                if (auto item2 = child.try_as<IShellItem2>()) item2->GetFileTime(PKEY_DateCreated, &created);
                auto added = CatalogDate(created);
                items.push_back({name, parsing, parsing, AppGroupOf(name, id, target), added ? added : CatalogDate(target)});
            }
        }
        CoTaskMemFree(name);
        CoTaskMemFree(id);
        child = nullptr;
    }
    return items;
}

inline std::wstring ShortcutTarget(std::filesystem::path const& link) {
    winrt::com_ptr<IShellLinkW> shellLink;
    if (FAILED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(shellLink.put())))) return {};
    if (FAILED(shellLink.as<IPersistFile>()->Load(link.c_str(), STGM_READ))) return {};
    wchar_t target[MAX_PATH]{}, expanded[MAX_PATH]{};
    if (FAILED(shellLink->GetPath(target, MAX_PATH, nullptr, SLGP_RAWPATH))) return {};
    ExpandEnvironmentStringsW(target, expanded, MAX_PATH);
    return expanded;
}

inline int DesktopGroupOf(std::filesystem::path const& path, bool directory) {
    if (directory) return kFolders;
    std::wstring ext = Lower(path.extension().wstring());
    if (ext == L".lnk") {
        std::wstring target = ShortcutTarget(path);
        DWORD attributes = target.empty() ? INVALID_FILE_ATTRIBUTES : GetFileAttributesW(target.c_str());
        return attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY) ? kFolders : kShortcuts;
    }
    if (IsAny(ext, {L".url", L".exe", L".appref-ms", L".website", L".msc", L".cpl"})) return kShortcuts;
    if (IsAny(ext, {L".doc", L".docx", L".xls", L".xlsx", L".xlsm", L".csv", L".ppt", L".pptx", L".pdf", L".txt", L".md", L".rtf",
                    L".odt", L".ods", L".odp", L".epub", L".mobi", L".pages", L".numbers", L".key", L".one", L".xps"}))
        return kDocuments;
    if (IsAny(ext, {L".png", L".jpg", L".jpeg", L".gif", L".webp", L".bmp", L".svg", L".heic", L".tif", L".tiff", L".psd", L".kra",
                    L".mp4", L".mkv", L".mov", L".avi", L".webm", L".mp3", L".flac", L".wav", L".m4a", L".aac", L".ogg"}))
        return kPictures;
    if (IsAny(ext, {L".zip", L".7z", L".rar", L".tar", L".gz", L".xz", L".bz2", L".iso", L".img", L".vhd", L".vhdx", L".msi", L".cab"}))
        return kArchives;
    if (IsAny(ext, {L".bat", L".cmd", L".ps1", L".py", L".js", L".vbs", L".sh", L".reg", L".ahk", L".json", L".xml", L".yaml", L".yml",
                    L".ini", L".html", L".htm"}))
        return kScripts;
    return kOtherFiles;
}

// Recycle Bin, This PC... when the user shows them on the desktop.
inline void AddDesktopSystemItems(std::vector<CatalogItem>& items) {
    struct Known {
        wchar_t const* clsid;
        DWORD hiddenByDefault;
    };
    static constexpr Known known[] = {
        {L"{645FF040-5081-101B-9F08-00AA002F954E}", 0},  // Recycle Bin
        {L"{20D04FE0-3AEA-1069-A2D8-08002B30309D}", 1},  // This PC
        {L"{59031A47-3F72-44A7-89C5-5595FE6B30EE}", 1},  // the user's own folder
        {L"{F02C1A0D-BE21-4350-88B0-7367FC96EF3C}", 1},  // Network
        {L"{5399E694-6CE5-4D6C-8FCE-1D8870FDCBA0}", 1},  // Control Panel
    };
    HKEY key = nullptr;
    RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\HideDesktopIcons\\NewStartPanel", 0, KEY_READ, &key);
    for (auto const& k : known) {
        DWORD hidden = k.hiddenByDefault, size = sizeof(hidden);
        if (key) RegQueryValueExW(key, k.clsid, nullptr, nullptr, reinterpret_cast<BYTE*>(&hidden), &size);
        if (hidden) continue;
        std::wstring parsing = std::wstring(L"::") + k.clsid;
        std::wstring name = ShellDisplayName(parsing);
        if (!name.empty()) items.push_back({name, L"shell:::" + std::wstring(k.clsid), parsing, kSystemItems});
    }
    if (key) RegCloseKey(key);
}

// Files, folders and shortcuts on the user's and the public Desktop.
inline std::vector<std::wstring> DesktopFolders() {
    std::vector<std::wstring> folders;
    for (auto folderId : {FOLDERID_Desktop, FOLDERID_PublicDesktop}) {
        wchar_t* base = nullptr;
        if (FAILED(SHGetKnownFolderPath(folderId, 0, nullptr, &base))) continue;
        folders.emplace_back(base);
        CoTaskMemFree(base);
    }
    return folders;
}

inline std::vector<CatalogItem> LoadDesktopItems(std::vector<std::wstring> const& folders = DesktopFolders(), bool includeSystem = true) {
    std::vector<CatalogItem> items;
    for (auto const& base : folders) {
        std::error_code ec;
        for (auto const& entry : std::filesystem::directory_iterator(base, std::filesystem::directory_options::skip_permission_denied, ec)) {
            DWORD attributes = GetFileAttributesW(entry.path().c_str());
            if (attributes == INVALID_FILE_ATTRIBUTES || (attributes & (FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM))) continue;
            std::wstring ext = Lower(entry.path().extension().wstring());
            std::wstring name = (ext == L".lnk" || ext == L".url") ? entry.path().stem().wstring() : entry.path().filename().wstring();
            items.push_back({name, entry.path().wstring(), entry.path().wstring(),
                             DesktopGroupOf(entry.path(), (attributes & FILE_ATTRIBUTE_DIRECTORY) != 0),
                             CatalogDate(entry.path().wstring())});
        }
    }
    if (includeSystem) AddDesktopSystemItems(items);
    return items;
}

// A known folder's items, newest first (the dock's Downloads stack, as macOS sorts it), at most `max`.
inline std::vector<CatalogItem> LoadFolderNewestFirst(REFKNOWNFOLDERID folderId, size_t max = 60) {
    std::vector<std::pair<std::filesystem::file_time_type, CatalogItem>> found;
    wchar_t* base = nullptr;
    if (SUCCEEDED(SHGetKnownFolderPath(folderId, 0, nullptr, &base))) {
        std::error_code ec;
        for (auto const& entry : std::filesystem::directory_iterator(base, std::filesystem::directory_options::skip_permission_denied, ec)) {
            DWORD attributes = GetFileAttributesW(entry.path().c_str());
            if (attributes == INVALID_FILE_ATTRIBUTES || (attributes & (FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM))) continue;
            std::wstring ext = Lower(entry.path().extension().wstring());
            if (ext == L".crdownload" || ext == L".part" || ext == L".tmp") continue;  // (still downloading)
            std::error_code timeError;
            auto when = std::filesystem::last_write_time(entry.path(), timeError);
            std::wstring name = (ext == L".lnk" || ext == L".url") ? entry.path().stem().wstring() : entry.path().filename().wstring();
            found.push_back({when, {name, entry.path().wstring(), entry.path().wstring(), DesktopGroupOf(entry.path(), (attributes & FILE_ATTRIBUTE_DIRECTORY) != 0)}});
        }
        CoTaskMemFree(base);
    }
    std::stable_sort(found.begin(), found.end(), [](auto const& a, auto const& b) { return a.first > b.first; });
    std::vector<CatalogItem> items;
    for (auto& [when, item] : found) {
        if (items.size() >= max) break;
        items.push_back(std::move(item));
    }
    return items;
}

// A known folder's name as Explorer shows it ("Downloads", "下载").
inline std::wstring KnownFolderName(REFKNOWNFOLDERID folderId) {
    winrt::com_ptr<IShellItem> item;
    if (FAILED(SHGetKnownFolderItem(folderId, KF_FLAG_DEFAULT, nullptr, IID_PPV_ARGS(item.put())))) return {};
    wchar_t* name = nullptr;
    std::wstring result;
    if (SUCCEEDED(item->GetDisplayName(SIGDN_NORMALDISPLAY, &name)) && name) result = name;
    CoTaskMemFree(name);
    return result;
}
inline std::wstring KnownFolderPath(REFKNOWNFOLDERID folderId) {
    wchar_t* base = nullptr;
    std::wstring result;
    if (SUCCEEDED(SHGetKnownFolderPath(folderId, 0, nullptr, &base))) result = base;
    CoTaskMemFree(base);
    return result;
}

inline void SortByName(std::vector<CatalogItem>& items) {
    std::stable_sort(items.begin(), items.end(), [](CatalogItem const& a, CatalogItem const& b) {
        return CompareStringEx(LOCALE_NAME_USER_DEFAULT, LINGUISTIC_IGNORECASE | SORT_DIGITSASNUMBERS, a.name.c_str(), -1,
                               b.name.c_str(), -1, nullptr, nullptr, 0) == CSTR_LESS_THAN;
    });
}

// Case- and width-insensitive "contains" (works for Chinese names too).
inline bool NameMatches(std::wstring const& name, std::wstring const& query) {
    if (query.empty()) return true;
    return FindNLSStringEx(LOCALE_NAME_USER_DEFAULT, FIND_FROMSTART | LINGUISTIC_IGNORECASE | NORM_IGNOREWIDTH | NORM_IGNOREKANATYPE,
                           name.c_str(), -1, query.c_str(), -1, nullptr, nullptr, nullptr, 0) >= 0;
}

inline HBITMAP LoadShellIconUncached(std::wstring const& parsingName, int size) {
    if (Lower(std::filesystem::path(parsingName).extension().wstring()) == L".lnk")
        return LoadAppIconUncached(ResolveIconApp(PinFromShortcut(parsingName)), size);
    if(parsingName.starts_with(L"shell:AppsFolder\\")) {
        AppEntry app;app.launchPath=parsingName;
        return LoadAppIconUncached(ResolveIconApp(app),size);
    }
    return LoadUnifiedShellIcon(parsingName, size);
}

inline HBITMAP LoadShellIcon(std::wstring const& parsingName, int size) {
    if (Lower(std::filesystem::path(parsingName).extension().wstring()) == L".lnk")
        return LoadAppIcon(PinFromShortcut(parsingName),size);
    if(parsingName.starts_with(L"shell:AppsFolder\\")) {
        AppEntry app;app.launchPath=parsingName;return LoadAppIcon(app,size);
    }
    auto& cache=SharedAppIconCache();
    auto key=IconDiskCache::Key(parsingName,size);
    if(Lower(std::filesystem::path(parsingName).extension().wstring())==L".url") {
        wchar_t source[32768]{};
        GetPrivateProfileStringW(L"InternetShortcut",L"IconFile",L"",source,ARRAYSIZE(source),parsingName.c_str());
        key+=L"|"+IconDiskCache::Key(source,size);
    }
    if(auto bitmap=cache.Read(key))return bitmap;
    auto bitmap=LoadShellIconUncached(parsingName,size);
    if(bitmap)cache.Write(key,bitmap);
    return bitmap;
}

inline std::filesystem::path SteamShortcutIconExecutable(std::wstring const& shortcut) {
    if (Lower(std::filesystem::path(shortcut).extension().wstring()) != L".url") return {};
    constexpr std::wstring_view run = L"steam://rungameid/";
    wchar_t url[96]{};
    GetPrivateProfileStringW(L"InternetShortcut", L"URL", L"", url, ARRAYSIZE(url), shortcut.c_str());
    std::wstring_view address(url);
    if (!address.starts_with(run)) return {};
    auto id = address.substr(run.size());
    if (id.empty() || id.size() > 10 || id.find_first_not_of(L"0123456789") != std::wstring_view::npos) return {};

    wchar_t iconFile[32768]{};
    GetPrivateProfileStringW(L"InternetShortcut", L"IconFile", L"", iconFile, ARRAYSIZE(iconFile), shortcut.c_str());
    std::filesystem::path icon(iconFile), games = icon.parent_path(), steam = games.parent_path();
    auto iconStem = Lower(icon.stem().wstring());
    if (!icon.is_absolute() || icon.native().starts_with(L"\\\\") ||
        Lower(games.filename().wstring()) != L"games" || Lower(steam.filename().wstring()) != L"steam" ||
        Lower(icon.extension().wstring()) != L".ico" || iconStem.size() != 40 ||
        iconStem.find_first_not_of(L"0123456789abcdef") != std::wstring::npos ||
        GetPrivateProfileIntW(L"InternetShortcut", L"IconIndex", 0, shortcut.c_str()) != 0) return {};

    // Look only in this Steam install's library. Keep the shortcut art if the
    // manifest or an unambiguous, same-name executable is unavailable.
    auto library = steam.parent_path() / L"steamapps";
    std::ifstream manifest(library / (L"appmanifest_" + std::wstring(id) + L".acf"), std::ios::binary);
    if (!manifest) return {};
    char prefix[8192]{};
    manifest.read(prefix, sizeof(prefix));
    std::string_view content(prefix, static_cast<size_t>(manifest.gcount()));
    constexpr std::string_view key = "\"installdir\"";
    auto field = content.find(key);
    if (field == std::string_view::npos) return {};
    auto first = content.find_first_not_of(" \t", field + key.size());
    if (first == std::string_view::npos || content[first] != '"') return {};
    auto last = content.find('"', first + 1);
    if (last == std::string_view::npos) return {};
    auto name = content.substr(first + 1, last - first - 1);
    if (name.empty() || name.size() > 255 || name.back() == ' ' || name.back() == '.' ||
        name.find_first_of("\\/:*?<>|") != std::string_view::npos ||
        std::any_of(name.begin(), name.end(), [](unsigned char c) { return c < 32; })) return {};
    wchar_t directory[256]{};
    if (!MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, name.data(), static_cast<int>(name.size()),
                            directory, ARRAYSIZE(directory) - 1)) return {};
    return library / L"common" / directory / (std::wstring(directory) + L".exe");
}

inline bool MatchesShortcutArtwork(HBITMAP original, HBITMAP highResolution) {
    auto base = ReadIconPixels(original);
    auto high = ReadIconPixels(highResolution);
    if (base.width < 16 || base.height < 16 || high.width < 16 || high.height < 16) return false;
    // Compare the actual artwork in premultiplied form, so differences in
    // transparent pixels and native anti-aliasing do not change the identity.
    constexpr int samples = 16;
    int difference = 0;
    for (int y = 0; y < samples; ++y)
        for (int x = 0; x < samples; ++x) {
            auto sample = [x, y](IconPixels const& image) {
                return image.At((2 * x + 1) * image.width / (2 * samples),
                                (2 * y + 1) * image.height / (2 * samples));
            };
            auto a = sample(base), b = sample(high);
            for (int shift = 0; shift < 32; shift += 8)
                difference += std::abs(static_cast<int>((a >> shift) & 255) - static_cast<int>((b >> shift) & 255));
        }
    return difference <= samples * samples * 4 * 15;
}

inline HBITMAP LoadLauncherIcon(std::wstring const& source, int size) {
    auto original = LoadShellIcon(source, size);
    int resolution = IconResolution(original);
    if (resolution < 16 || resolution > 48) return original;
    auto exe = SteamShortcutIconExecutable(source);
    if (exe.empty()) return original;
    auto artwork = LoadNativeIconArtwork(exe.wstring());
    if (IconResolution(artwork) >= 96 && MatchesShortcutArtwork(original, artwork)) {
        DeleteObject(original);
        return artwork;
    }
    if (artwork) DeleteObject(artwork);
    return original;
}

inline void OpenCatalogItem(CatalogItem const& item) {
    SHELLEXECUTEINFOW info{sizeof(info)};
    info.fMask = SEE_MASK_ASYNCOK | SEE_MASK_FLAG_NO_UI;
    info.lpFile = item.launch.c_str();
    info.nShow = SW_SHOWNORMAL;
    ShellExecuteExW(&info);
}

}  // namespace ydesk
