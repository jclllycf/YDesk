// Apps as the Windows shell knows them: the user's taskbar pins (the .lnk
// files Explorer keeps for pinned apps), running top-level windows grouped by
// AppUserModelID or executable, their icons, and launch/activate/minimize.
// (Links version.lib for program descriptions.)
#pragma once

#include <windows.h>
#include <dwmapi.h>
#include <propkey.h>
#include <propsys.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <exdisp.h>
#include <shlguid.h>
#include <appmodel.h>

#include <winrt/base.h>

#include "window_order.h"
#include "app_icons.h"
#include "icon_cache.h"
#include "log.h"
#include "settings_app.h"

#include <algorithm>
#include <filesystem>
#include <string>
#include <vector>

namespace ydesk {

inline std::wstring Lower(std::wstring s) {
    std::transform(s.begin(), s.end(), s.begin(), [](wchar_t c) { return static_cast<wchar_t>(towlower(c)); });
    return s;
}

struct AppEntry {
    std::wstring name;
    std::wstring launchPath;   // .lnk / exe / shell:AppsFolder\AUMID
    std::wstring targetPath;   // resolved exe (lower case), may be empty
    std::wstring appId;        // AppUserModelID, may be empty
    std::wstring iconPath;     // best parsing name for the icon, may be empty
    bool pinned = false;
    std::vector<HWND> windows; // running windows, most recent first
    int kind = 0;              // 0 app, 1 Windows (Start), 2 Apps, 3 separator, 4 quick settings, 5 notifications,
                               // 6 a folder stack (Downloads), 7 a minimized window, 8 the Recycle Bin
};

inline std::wstring PreferredName(AppEntry const& app);  // below

inline std::wstring PropertyString(IPropertyStore* store, PROPERTYKEY const& key) {
    PROPVARIANT value;
    PropVariantInit(&value);
    std::wstring result;
    if (SUCCEEDED(store->GetValue(key, &value)) && value.vt == VT_LPWSTR && value.pwszVal) result = value.pwszVal;
    PropVariantClear(&value);
    return result;
}

// A pinned app from its shortcut file: target program and AppUserModelID.
inline AppEntry PinFromShortcut(std::filesystem::path const& link) {
    AppEntry app;
    app.pinned = true;
    app.launchPath = link.wstring();
    app.name = link.stem().wstring();
    winrt::com_ptr<IShellLinkW> shellLink;
    if (SUCCEEDED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(shellLink.put())))) {
        auto persist = shellLink.as<IPersistFile>();
        if (SUCCEEDED(persist->Load(link.c_str(), STGM_READ))) {
            wchar_t target[MAX_PATH]{};
            if (SUCCEEDED(shellLink->GetPath(target, MAX_PATH, nullptr, SLGP_RAWPATH))) {
                wchar_t expanded[MAX_PATH]{};
                ExpandEnvironmentStringsW(target, expanded, MAX_PATH);
                app.targetPath = Lower(expanded);
            }
            if (auto store = shellLink.try_as<IPropertyStore>()) app.appId = PropertyString(store.get(), PKEY_AppUserModel_ID);
        }
    }
    return app;
}

// The taskbar's pinned apps in the user's order, from Explorer's own record
// (HKCU\...\Explorer\Taskband "Favorites": [0][size][shell item id list]...).
// Covers Store apps and the shortcuts Windows keeps for pinned programs.
inline std::vector<AppEntry> LoadTaskbandPins() {
    std::vector<AppEntry> pins;
    wchar_t const* key = L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Taskband";
    DWORD size = 0;
    if (RegGetValueW(HKEY_CURRENT_USER, key, L"Favorites", RRF_RT_REG_BINARY, nullptr, nullptr, &size) != ERROR_SUCCESS || size < 5) return pins;
    std::vector<BYTE> data(size);
    if (RegGetValueW(HKEY_CURRENT_USER, key, L"Favorites", RRF_RT_REG_BINARY, nullptr, data.data(), &size) != ERROR_SUCCESS) return pins;
    for (size_t at = 0; at + 5 <= size && data[at] == 0;) {
        DWORD length = 0;
        memcpy(&length, &data[at + 1], sizeof(length));
        if (length < 2 || at + 5 + length > size) break;
        auto* idList = static_cast<BYTE*>(CoTaskMemAlloc(length + 2));
        if (!idList) break;
        memcpy(idList, &data[at + 5], length);
        idList[length] = idList[length + 1] = 0;
        winrt::com_ptr<IShellItem> item;
        if (SUCCEEDED(SHCreateItemFromIDList(reinterpret_cast<PCIDLIST_ABSOLUTE>(idList), IID_PPV_ARGS(item.put())))) {
            wchar_t* parsing = nullptr;
            wchar_t* name = nullptr;
            item->GetDisplayName(SIGDN_DESKTOPABSOLUTEPARSING, &parsing);
            item->GetDisplayName(SIGDN_NORMALDISPLAY, &name);
            if (parsing && *parsing) {
                std::wstring path = parsing;
                AppEntry app;
                if (Lower(std::filesystem::path(path).extension().wstring()) == L".lnk") {
                    app = PinFromShortcut(path);
                } else if (path.size() > 2 && path[1] == L':') {
                    app.launchPath = app.iconPath = path;
                    app.targetPath = Lower(path);
                } else {
                    app.appId = path;  // a Store app's AppUserModelID
                    app.launchPath = app.iconPath = L"shell:AppsFolder\\" + path;
                }
                if (name && *name) app.name = name;
                app.name = PreferredName(app);
                app.pinned = true;
                pins.push_back(std::move(app));
            }
            CoTaskMemFree(parsing);
            CoTaskMemFree(name);
        }
        CoTaskMemFree(idList);
        at += 5 + length;
    }
    return pins;
}

// Pinned taskbar shortcuts, in Explorer's order when it can be read (the
// folder order otherwise).
inline std::vector<AppEntry> LoadTaskbarPins() {
    std::vector<AppEntry> pins;
    wchar_t* appData = nullptr;
    if (FAILED(SHGetKnownFolderPath(FOLDERID_RoamingAppData, 0, nullptr, &appData))) return pins;
    std::filesystem::path folder = std::filesystem::path(appData) / L"Microsoft\\Internet Explorer\\Quick Launch\\User Pinned\\TaskBar";
    CoTaskMemFree(appData);
    std::error_code ec;
    std::vector<std::filesystem::path> links;
    for (auto const& entry : std::filesystem::directory_iterator(folder, ec)) {
        if (Lower(entry.path().extension().wstring()) == L".lnk") links.push_back(entry.path());
    }
    std::sort(links.begin(), links.end(), [](auto const& a, auto const& b) {
        std::error_code e1, e2;
        return std::filesystem::last_write_time(a, e1) < std::filesystem::last_write_time(b, e2);
    });
    for (auto const& link : links) pins.push_back(PinFromShortcut(link));
    return pins;
}

inline bool IsCloaked(HWND hwnd) {
    DWORD cloaked = 0;
    return SUCCEEDED(DwmGetWindowAttribute(hwnd, DWMWA_CLOAKED, &cloaked, sizeof(cloaked))) && cloaked;
}

// Windows a person would switch to (the same family Alt+Tab shows).
inline bool IsAppWindow(HWND hwnd) {
    if (!IsWindowVisible(hwnd) || IsCloaked(hwnd)) return false;
    LONG_PTR ex = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
    if ((ex & WS_EX_TOOLWINDOW) && !(ex & WS_EX_APPWINDOW)) return false;
    if (ex & WS_EX_NOACTIVATE) return false;
    if (GetWindow(hwnd, GW_OWNER) && !(ex & WS_EX_APPWINDOW)) return false;
    if (GetWindowTextLengthW(hwnd) == 0) {
        // Untitled windows are skipped, except the hosted PowerToys tools (Screen Ruler's bar has no title).
        DWORD pid = 0; GetWindowThreadProcessId(hwnd, &pid);
        bool tool = false;
        if (HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid)) {
            wchar_t path[MAX_PATH]{}; DWORD size = MAX_PATH;
            if (QueryFullProcessImageNameW(process, 0, path, &size)) {
                wchar_t const* name = wcsrchr(path, L'\\'); name = name ? name + 1 : path;
                tool = !_wcsnicmp(name, L"PowerToys.", 10) && _wcsicmp(name, L"PowerToys.AlwaysOnTop.exe") && _wcsicmp(name, L"PowerToys.GrabAndMove.exe");
            }
            CloseHandle(process);
        }
        if (!tool) return false;
    }
    wchar_t cls[64]{};
    GetClassNameW(hwnd, cls, 64);
    std::wstring c = cls;
    return c != L"Progman" && c != L"Shell_TrayWnd" && c != L"Shell_SecondaryTrayWnd" && (c.rfind(L"YDesk", 0) != 0 || c == L"YDeskSettings");  // (YDesk Settings is an app of its own in the Dock)
}

inline std::wstring ProcessAppId(HANDLE process) {
    UINT32 size = 0;
    if (GetApplicationUserModelId(process, &size, nullptr) != ERROR_INSUFFICIENT_BUFFER || size <= 1 || size > 32768)
        return {};
    std::wstring value(size, L'\0');
    if (GetApplicationUserModelId(process, &size, value.data()) != ERROR_SUCCESS) return {};
    value.resize(wcslen(value.c_str()));
    return value;
}

inline std::wstring WindowAppId(HWND hwnd) {
    winrt::com_ptr<IPropertyStore> store;
    if (SUCCEEDED(SHGetPropertyStoreForWindow(hwnd, IID_PPV_ARGS(store.put())))) {
        auto id = PropertyString(store.get(), PKEY_AppUserModel_ID);
        if (!id.empty()) return id; // preserve browser profiles and web apps
    }
    // Packaged desktop apps often put their identity on the process, not HWND.
    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    std::wstring id;
    if (HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid)) {
        id = ProcessAppId(process);
        CloseHandle(process);
    }
    return id;
}

inline std::wstring WindowExe(HWND hwnd) {
    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    std::wstring path;
    if (HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid)) {
        wchar_t buffer[MAX_PATH]{};
        DWORD size = MAX_PATH;
        if (QueryFullProcessImageNameW(process, 0, buffer, &size)) path = Lower(buffer);
        CloseHandle(process);
    }
    return path;
}

// "{KnownFolderGuid}\relative\app.exe" or an absolute path -> lower-case
// absolute path; empty for AppUserModelIDs that are not paths.
inline std::wstring ResolveAppIdPath(std::wstring const& appId) {
    if (appId.size() > 39 && appId[0] == L'{' && appId[37] == L'}' && appId[38] == L'\\') {
        GUID folder{};
        if (SUCCEEDED(CLSIDFromString(appId.substr(0, 38).c_str(), &folder))) {
            wchar_t* base = nullptr;
            if (SUCCEEDED(SHGetKnownFolderPath(folder, 0, nullptr, &base))) {
                std::wstring path = std::wstring(base) + appId.substr(38);
                CoTaskMemFree(base);
                return Lower(path);
            }
        }
        return {};
    }
    if (appId.size() > 2 && appId[1] == L':') return Lower(appId);
    return {};
}

inline std::wstring ShellDisplayName(std::wstring const& parsingName) {
    winrt::com_ptr<IShellItem> item;
    if (FAILED(SHCreateItemFromParsingName(parsingName.c_str(), nullptr, IID_PPV_ARGS(item.put())))) return {};
    wchar_t* name = nullptr;
    std::wstring result;
    if (SUCCEEDED(item->GetDisplayName(SIGDN_NORMALDISPLAY, &name)) && name) result = name;
    CoTaskMemFree(name);
    return result;
}

inline bool ShellItemExists(std::wstring const& parsingName) {
    winrt::com_ptr<IShellItem> item;
    return SUCCEEDED(SHCreateItemFromParsingName(parsingName.c_str(), nullptr, IID_PPV_ARGS(item.put())));
}

// A program's own name for itself ("Google Chrome" for chrome.exe).
inline std::wstring ProgramDescription(std::wstring const& exe) {
    DWORD ignored = 0, size = GetFileVersionInfoSizeW(exe.c_str(), &ignored);
    if (!size) return {};
    std::vector<BYTE> data(size);
    if (!GetFileVersionInfoW(exe.c_str(), 0, size, data.data())) return {};
    struct Translation { WORD language, codepage; } const* translations = nullptr;
    UINT bytes = 0;
    if (!VerQueryValueW(data.data(), L"\\VarFileInfo\\Translation", reinterpret_cast<void**>(const_cast<Translation**>(&translations)), &bytes) ||
        bytes < sizeof(Translation)) return {};
    wchar_t key[64];
    swprintf(key, 64, L"\\StringFileInfo\\%04x%04x\\FileDescription", translations[0].language, translations[0].codepage);
    wchar_t const* text = nullptr;
    if (!VerQueryValueW(data.data(), key, reinterpret_cast<void**>(const_cast<wchar_t**>(&text)), &bytes) || !text || !*text) return {};
    return text;
}

// An app id that only names a program file (what Windows gives programs that
// do not set their own) rather than an explicit AppUserModelID.
inline bool IsImplicitAppId(std::wstring const& appId) { return appId.empty() || !ResolveAppIdPath(appId).empty(); }

// Whether a name is written only in Chinese/Japanese script (no Latin letter).
inline bool AllCjk(std::wstring const& name) {
    bool cjk = false;
    for (wchar_t ch : name) {
        if ((ch >= L'A' && ch <= L'Z') || (ch >= L'a' && ch <= L'z')) return false;
        cjk |= (ch >= 0x3040 && ch <= 0x30FF) || (ch >= 0x3400 && ch <= 0x9FFF) || (ch >= 0xF900 && ch <= 0xFAFF);
    }
    return cjk;
}

// The name to show for an app: English (the Windows display language) when
// Windows knows one. Shortcuts made under a Chinese Windows keep Chinese file
// names ("设置" for Settings); the Apps folder or the program's own
// description usually has the English name. Apps known only by a Chinese name
// keep it.
inline std::wstring PreferredName(AppEntry const& app) {
    if (!_wcsicmp(app.appId.c_str(), kSettingsAppId) || IsSettingsAppPath(app.targetPath))
        return kSettingsDisplayName;
    if (!AllCjk(app.name)) return app.name;
    if (!IsImplicitAppId(app.appId)) {
        std::wstring shell = ShellDisplayName(L"shell:AppsFolder\\" + app.appId);
        if (!shell.empty() && !AllCjk(shell)) return shell;
    }
    if (!app.targetPath.empty()) {
        std::wstring described = ProgramDescription(app.targetPath);
        if (!described.empty() && !AllCjk(described)) return described;
    }
    return app.name;
}

// Whether a running app is a kept (dock) app: by explicit AppUserModelID when
// the kept app has one, as the taskbar groups them, otherwise by program.
// A kept (pinned) app and a running one are the same app (user, 2026-11-07: "务必确保固定栏和临时栏中
// 只能有一个应用icon的存在"):
//  - the same AppUserModelID, or the pin opens that ID (shell:AppsFolder\<ID>);
//  - a window with no ID of its own: the same program (a pin's ID may come from its shortcut only:
//    Claude's pin "YDesk.Claude.Original", its window none, 2026-11-07).
// A window with an ID of its own that a pin does not have is another app (Chrome's web apps run
// chrome.exe with their own IDs); SameProgram (below) is the dock's second pass for what is left.
inline bool SameApp(AppEntry const& kept, AppEntry const& running) {
    if (!running.appId.empty()) {
        if (!kept.appId.empty() && Lower(kept.appId) == Lower(running.appId)) return true;
        std::wstring launch = Lower(kept.launchPath), prefix = L"shell:appsfolder\\";
        return launch.starts_with(prefix) && launch.substr(prefix.size()) == Lower(running.appId);
    }
    return !kept.targetPath.empty() && Lower(kept.targetPath) == Lower(running.targetPath);
}
// The second pass: a running app no pin claimed by ID, whose program a pin with no ID of its own
// runs (an app that sets its ID only once running, as Electron apps do). Not File Explorer's
// windows (filed under File Explorer by their ID, and many pins open explorer.exe).
inline bool SameProgram(AppEntry const& kept, AppEntry const& running) {
    if (kept.targetPath.empty() || !IsImplicitAppId(kept.appId) || Lower(kept.targetPath).ends_with(L"\\explorer.exe")) return false;
    return Lower(kept.targetPath) == Lower(running.targetPath);
}

inline constexpr wchar_t kSteamClientId[] = L"Valve.Steam.Client";

// The Steam UI runs out of CEF, but the installed client owns the app.
// Derive the client from this installation's exact helper layout.
inline std::wstring SteamClientImage(std::wstring const& image) {
    auto path = std::filesystem::path(Lower(image));
    if (path.filename() == L"steamwebhelper.exe") {
        auto cef = path.parent_path();
        auto bin = cef.parent_path().parent_path();
        if ((cef.filename() != L"cef.win64" && cef.filename() != L"cef.win7x64" &&
             cef.filename() != L"cef.win32") || cef.parent_path().filename() != L"cef" ||
            bin.filename() != L"bin") return {};
        path = bin.parent_path() / L"steam.exe";
    }
    if (!path.is_absolute() || path.filename() != L"steam.exe") return {};
    std::error_code error;
    return std::filesystem::is_regular_file(path, error) ? path.wstring() : std::wstring{};
}

inline bool RepairSteamClient(AppEntry& app) {
    if (!app.appId.empty() && Lower(app.appId) != Lower(kSteamClientId)) return false;
    auto client = SteamClientImage(app.targetPath.empty() ? app.launchPath : app.targetPath);
    if (client.empty()) return false;
    app.appId = kSteamClientId;
    app.targetPath = client;
    // Keep a valid Steam shortcut, including any user-supplied flags.
    bool steamShortcut = Lower(app.launchPath).ends_with(L".lnk") &&
        PinFromShortcut(app.launchPath).targetPath == client;
    if (!steamShortcut) {
        auto folder = L"shell:AppsFolder\\" + client;
        app.launchPath = ShellItemExists(folder) ? std::move(folder) : client;
    }
    app.name = L"Steam";
    app.iconPath = client;
    return true;
}

// Running apps, grouped as the taskbar groups them: by the window's own
// AppUserModelID, else by its program. Windows are front to back. Each app
// gets its Start menu (Apps folder) entry for name/icon/launch when there is
// one, otherwise its program and the program's description.
inline std::vector<AppEntry> ScanRunningApps() {
    std::vector<AppEntry> apps;
    EnumWindows([](HWND hwnd, LPARAM param) -> BOOL {
        auto& list = *reinterpret_cast<std::vector<AppEntry>*>(param);
        if (!IsAppWindow(hwnd)) return TRUE;
        std::wstring id = WindowAppId(hwnd), exe = WindowExe(hwnd);
        if (id.empty() || Lower(id) == Lower(kSteamClientId)) {
            if (auto client = SteamClientImage(exe); !client.empty()) {
                id = kSteamClientId;
                exe = std::move(client);
            }
        }
        if (id.empty() && exe.empty()) return TRUE;
        // Explorer's folder windows carry no id; the taskbar files them under File Explorer.
        if (id.empty() && exe.ends_with(L"\\explorer.exe")) id = L"Microsoft.Windows.Explorer";
        auto it = std::find_if(list.begin(), list.end(), [&](AppEntry const& a) {
            return id.empty() ? a.appId.empty() && a.targetPath == exe : Lower(a.appId) == Lower(id);
        });
        if (it != list.end()) {
            it->windows.push_back(hwnd);
        } else {
            AppEntry app;
            app.appId = id;
            app.targetPath = exe;
            app.windows.push_back(hwnd);
            list.push_back(std::move(app));
        }
        return TRUE;
    }, reinterpret_cast<LPARAM>(&apps));

    struct Described { std::wstring name, launch; };
    thread_local std::vector<std::pair<std::wstring, Described>> known;  // lookups are slow; ids rarely change
    for (auto& app : apps) {
        if (!_wcsicmp(app.appId.c_str(), kSettingsAppId) || IsSettingsAppPath(app.targetPath)) {
            app.name = kSettingsDisplayName;
            app.launchPath = app.iconPath = app.targetPath.empty() ? SettingsAppPath() : app.targetPath;
            continue;
        }
        std::wstring key = Lower(app.appId) + L"|" + app.targetPath;
        auto hit = std::find_if(known.begin(), known.end(), [&](auto const& k) { return k.first == key; });
        if (hit == known.end()) {
            Described d;
            std::wstring folder = app.appId.empty() ? L"" : L"shell:AppsFolder\\" + app.appId;
            if (app.appId != kSteamClientId && !folder.empty()) d.name = ShellDisplayName(folder);
            if (RepairSteamClient(app)) {
                d.launch = app.launchPath;
                d.name = app.name;
            } else if (!d.name.empty()) {
                d.launch = std::move(folder);
            } else {
                auto explicitImage = ResolveAppIdPath(app.appId);
                std::error_code error;
                if (!explicitImage.empty() && Lower(std::filesystem::path(explicitImage).extension().wstring()) == L".exe" &&
                    std::filesystem::is_regular_file(explicitImage, error))
                    d.launch = std::move(explicitImage);
                else d.launch = app.targetPath;
                d.name = ProgramDescription(d.launch);
            }
            if (d.name.empty()) d.name = std::filesystem::path(app.targetPath).stem().wstring();
            known.push_back({key, d});
            hit = std::prev(known.end());
        }
        app.name = hit->second.name;
        app.launchPath = app.iconPath = hit->second.launch;
        if (app.appId == kSteamClientId) app.iconPath = app.targetPath;
    }
    return apps;
}

// The app's own big icon (256 px if it has one) as a 32-bit HBITMAP.
inline AppEntry ResolveIconApp(AppEntry app) {
    constexpr wchar_t prefix[]=L"shell:AppsFolder\\";
    if(app.appId.empty() && app.launchPath.starts_with(prefix))app.appId=app.launchPath.substr(ARRAYSIZE(prefix)-1);
    if(!app.appId.empty()) {
        std::wstring shell=prefix+app.appId;
        winrt::com_ptr<IShellItem2> item;
        if(SUCCEEDED(SHCreateItemFromParsingName(shell.c_str(),nullptr,IID_PPV_ARGS(item.put())))) {
            constexpr PROPERTYKEY targetKey{{0xB9B4B3FC,0x2B51,0x4A42,{0xB5,0xD8,0x32,0x41,0x46,0xAF,0xCF,0x25}},2};
            wchar_t* target=nullptr;
            if(SUCCEEDED(item->GetString(targetKey,&target)) && target && *target) {
                if(Lower(std::filesystem::path(target).extension().wstring())==L".lnk") {
                    auto link=PinFromShortcut(target);app.launchPath=link.launchPath;app.targetPath=link.targetPath;
                } else app.targetPath=target;
            }
            CoTaskMemFree(target);
        }
        if(app.targetPath.empty())app.targetPath=ResolveAppIdPath(app.appId);
    }
    return app;
}
inline std::wstring AppIconOverrideKey(AppEntry const& app) {
    auto extension = Lower(std::filesystem::path(app.launchPath).extension().wstring());
    auto identity = extension == L".lnk" || extension == L".url" ? app.launchPath :
        !IsImplicitAppId(app.appId) ? app.appId : !app.targetPath.empty() ? app.targetPath : app.launchPath;
    if (identity.empty()) return {};
    uint64_t hash = 14695981039346656037ull;
    for (wchar_t ch : Lower(identity)) { hash ^= static_cast<uint16_t>(ch); hash *= 1099511628211ull; }
    return std::to_wstring(hash);
}

inline std::wstring AppIconOverridePath() {
    return (std::filesystem::path(SettingsPath()).parent_path() / L"icon-overrides.ini").wstring();
}

inline std::wstring AppIconOverride(AppEntry const& app) {
    auto key = AppIconOverrideKey(app);
    if (key.empty()) return {};
    wchar_t file[32768]{};
    GetPrivateProfileStringW(L"artwork", key.c_str(), L"", file, ARRAYSIZE(file), AppIconOverridePath().c_str());
    return file;
}

// One app's plate, shared by Apps and the Dock: its program is the same whichever shortcut shows it. Hosts that run many
// apps (a browser's app windows, scripts) are told apart by their own id or shortcut.
inline std::wstring AppPlateIdentity(AppEntry const& app) {
    // A packaged app is its package: its window may belong to a shared host, and its program's folder changes with each update.
    if (app.appId.find(L'!') != std::wstring::npos) return Lower(app.appId);
    auto target = Lower(app.targetPath);
    auto file = std::filesystem::path(target).filename().wstring();
    bool host = file.ends_with(L"_proxy.exe") || file == L"applicationframehost.exe" || file == L"cmd.exe" || file == L"powershell.exe" || file == L"pwsh.exe" || file == L"explorer.exe" ||
                file == L"rundll32.exe" || file == L"mmc.exe" || file == L"wscript.exe" || file == L"mshta.exe" || file == L"conhost.exe" ||
                file == L"javaw.exe" || file == L"java.exe" || file == L"wsl.exe" || file.starts_with(L"python");
    if (!target.empty() && !host && Lower(std::filesystem::path(app.launchPath).extension().wstring()) != L".url") return target;
    if (!IsImplicitAppId(app.appId)) return Lower(app.appId);
    return Lower(app.launchPath);
}
// What an Apps or Start entry's plate is kept under (resolves the shortcut: not on the UI thread for many).
inline std::wstring LaunchPlateIdentity(std::wstring const& launch) {
    if (Lower(std::filesystem::path(launch).extension().wstring()) == L".lnk") return AppPlateIdentity(ResolveIconApp(PinFromShortcut(launch)));
    if (launch.starts_with(L"shell:AppsFolder\\")) {
        AppEntry app;
        app.launchPath = launch;
        return AppPlateIdentity(ResolveIconApp(app));
    }
    return Lower(launch);
}
inline std::wstring PlateKey(std::wstring const& identity) {
    uint64_t hash = 14695981039346656037ull;
    for (wchar_t ch : identity) { hash ^= static_cast<uint16_t>(ch); hash *= 1099511628211ull; }
    return std::to_wstring(hash);
}
inline std::wstring OwnIconPlate(std::wstring const& identity) {  // auto | light | dark | none
    if (identity.empty()) return L"auto";
    wchar_t value[16]{};
    GetPrivateProfileStringW(L"plate", PlateKey(identity).c_str(), L"auto", value, ARRAYSIZE(value), AppIconOverridePath().c_str());
    return value;
}
// None set (the usual case): no shortcut needs resolving for it.
inline bool AnyOwnIconPlates() {
    wchar_t some[8]{};
    return GetPrivateProfileSectionW(L"plate", some, ARRAYSIZE(some), AppIconOverridePath().c_str()) > 0;
}
inline bool SetOwnIconPlate(HWND owner, std::wstring const& identity, wchar_t const* value) {
    bool automatic = !wcscmp(value, L"auto");
    if (!identity.empty() && WritePrivateProfileStringW(L"plate", PlateKey(identity).c_str(), automatic ? nullptr : value, AppIconOverridePath().c_str())) return true;
    if (automatic && GetFileAttributesW(AppIconOverridePath().c_str()) == INVALID_FILE_ATTRIBUTES) return true;
    MessageBoxW(owner, ToolText(L"Could not save the icon plate.", L"无法保存图标底板。"), L"YDesk", MB_OK | MB_ICONERROR);
    return false;
}
inline constexpr wchar_t const* kIconPlates[] = {L"auto", L"light", L"dark", L"none"};
inline wchar_t const* IconPlateName(int i) {
    return i == 0 ? ToolText(L"Automatic", L"自动判断") : i == 1 ? ToolText(L"Light plate", L"亮底板") :
           i == 2 ? ToolText(L"Dark plate", L"暗底板") : ToolText(L"No plate", L"不加底板");
}

inline bool PickAppIcon(HWND owner, AppEntry const& app, bool reset) {
    auto key = AppIconOverrideKey(app);
    if (key.empty()) return false;
    std::wstring path;
    if (!reset) {
        winrt::com_ptr<IFileOpenDialog> picker;
        if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(picker.put())))) return false;
        COMDLG_FILTERSPEC formats[] = {{ToolText(L"Icon artwork", L"图标文件"), L"*.ico;*.png"}};
        picker->SetFileTypes(ARRAYSIZE(formats), formats);
        picker->SetTitle(ToolText(L"Choose an app icon", L"选择应用图标"));
        picker->SetOptions(FOS_FORCEFILESYSTEM | FOS_FILEMUSTEXIST | FOS_PATHMUSTEXIST);
        if (FAILED(picker->Show(owner))) return false;
        winrt::com_ptr<IShellItem> item;
        PWSTR name = nullptr;
        if (FAILED(picker->GetResult(item.put())) || FAILED(item->GetDisplayName(SIGDN_FILESYSPATH, &name))) return false;
        path = name;
        CoTaskMemFree(name);
        auto extension = Lower(std::filesystem::path(path).extension().wstring());
        HBITMAP bitmap = extension == L".ico" || extension == L".png" ? LoadNativeIconArtwork(path) : nullptr;
        if (!bitmap) {
            MessageBoxW(owner, ToolText(L"This icon file could not be opened.", L"无法打开此图标文件。"), L"YDesk", MB_OK | MB_ICONERROR);
            return false;
        }
        DeleteObject(bitmap);
    }
    if (WritePrivateProfileStringW(L"artwork", key.c_str(), reset ? nullptr : path.c_str(), AppIconOverridePath().c_str())) return true;
    MessageBoxW(owner, ToolText(L"Could not save the app icon.", L"无法保存应用图标。"), L"YDesk", MB_OK | MB_ICONERROR);
    return false;
}

inline HBITMAP LoadAppIconUncached(AppEntry const& app, int size, bool preferNative = true) {
    if (auto artwork = AppIconOverride(app); !artwork.empty())
        if (auto bitmap = LoadNativeIconArtwork(artwork)) return bitmap;
    if (!preferNative) {
        for (auto const* source : {&app.launchPath, &app.iconPath, &app.targetPath})
            if (!source->empty()) if (auto bitmap = LoadShellIconImage(*source, size)) return bitmap;
    }
    // PowerRename's EXE carries no icon resource (the original sets its window icon at run time);
    // use the artwork the original ships beside it, exactly named, never a directory scan.
    if(Lower(std::filesystem::path(app.targetPath).filename().wstring())==L"powertoys.powerrename.exe") {
        auto ico=std::filesystem::path(app.targetPath).parent_path()/L"Assets"/L"PowerRename"/L"PowerRenameUI.ico";
        if(std::filesystem::exists(ico))if(auto bitmap=LoadNativeIconArtwork(ico.wstring()))return bitmap;
    }
    // Explicit shortcut artwork (including browser profiles) is user intent.
    if(Lower(std::filesystem::path(app.launchPath).extension().wstring())==L".lnk") {
        auto source=ResolveShortcutIcon(app.launchPath);
        if(source.explicitIcon)if(auto bitmap=LoadNativeIconArtwork(source.path,source.index))return bitmap;
    }
    if(!app.iconPath.empty() && !app.iconPath.starts_with(L"shell:AppsFolder\\") &&
        Lower(app.iconPath)!=Lower(app.launchPath) && Lower(app.iconPath)!=Lower(app.targetPath))
    {
        if(auto bitmap=LoadNativeIconArtwork(app.iconPath))return bitmap;
        if(auto bitmap=LoadUnifiedShellIcon(app.iconPath,size))return bitmap;
    }
    // Packaged apps can carry different internal EXE artwork. Use their
    // registered AppsFolder icon for both running windows and launcher entries.
    // Explicit shortcut/user artwork above still takes precedence.
    if(app.appId.find(L'!')!=std::wstring::npos)
        if(auto bitmap=LoadUnifiedShellIcon(L"shell:AppsFolder\\"+app.appId,size))return bitmap;
    HBITMAP best=nullptr;
    auto consider=[&](HBITMAP bitmap){
        if(IconResolution(bitmap)>IconResolution(best)){if(best)DeleteObject(best);best=bitmap;}
        else if(bitmap)DeleteObject(bitmap);
    };
    std::vector<std::wstring> tried;
    for(auto const* path:{&app.targetPath,&app.launchPath,&app.iconPath}) {
        if(path->empty() || std::find(tried.begin(),tried.end(),Lower(*path))!=tried.end())continue;
        tried.push_back(Lower(*path));
        consider(LoadUnifiedShellIcon(*path,size));
        if(IconResolution(best)>=size)return best;
    }
    if(!app.appId.empty())consider(LoadUnifiedShellIcon(L"shell:AppsFolder\\"+app.appId,size));
    return best;
}
inline IconDiskCache& SharedAppIconCache() {
    static IconDiskCache cache(std::filesystem::path(LogPath()).parent_path()/L"icon-cache-v2");return cache;
}
inline std::wstring AppIconCacheKey(AppEntry const& app,int size, bool preferNative = true) {
    std::wstring key = (preferNative ? L"native-v5|" : L"shell-v5|") + app.appId;
    key += L"|" + IconDiskCache::Key(AppIconOverride(app), size);
    for(auto const* path:{&app.iconPath,&app.launchPath,&app.targetPath}) {
        key+=L"|"+IconDiskCache::Key(*path,size);
        if(Lower(std::filesystem::path(*path).extension().wstring())==L".lnk") {
            auto source=ResolveShortcutIcon(*path);
            key+=L"|"+IconDiskCache::Key(source.path,size)+L":"+std::to_wstring(source.index);
        }
    }
    return key;
}
inline HBITMAP LoadAppIcon(AppEntry const& app,int size) {
    auto resolved=ResolveIconApp(app);
    bool preferNative = PreferNativeIconArtwork();
    auto key=AppIconCacheKey(resolved,size,preferNative);auto& cache=SharedAppIconCache();
    if(auto bitmap=cache.Read(key))return bitmap;
    auto bitmap=LoadAppIconUncached(resolved,size,preferNative);if(bitmap)cache.Write(key,bitmap);return bitmap;
}

// ---- the dock's file end (user, 2026-11-06: "最右侧是文件栏，一些打开的文件和文件夹最小化就可以到最右侧") ----

// The folder a File Explorer window shows (its parsing path), empty if `hwnd` is no Explorer window.
inline std::wstring ExplorerFolder(HWND hwnd) {
    wchar_t cls[32]{};
    if (!GetClassNameW(hwnd, cls, 32) || wcscmp(cls, L"CabinetWClass")) return {};
    winrt::com_ptr<IShellWindows> windows;
    if (FAILED(CoCreateInstance(CLSID_ShellWindows, nullptr, CLSCTX_ALL, IID_PPV_ARGS(windows.put())))) return {};
    long count = 0;
    windows->get_Count(&count);
    for (long i = 0; i < count; i++) {
        VARIANT index;
        VariantInit(&index);
        index.vt = VT_I4;
        index.lVal = i;
        winrt::com_ptr<IDispatch> dispatch;
        if (FAILED(windows->Item(index, dispatch.put())) || !dispatch) continue;
        auto browser = dispatch.try_as<IWebBrowserApp>();
        SHANDLE_PTR handle = 0;
        if (!browser || FAILED(browser->get_HWND(&handle)) || reinterpret_cast<HWND>(handle) != hwnd) continue;
        auto provider = browser.try_as<IServiceProvider>();
        winrt::com_ptr<IShellBrowser> shellBrowser;
        winrt::com_ptr<IShellView> view;
        if (!provider || FAILED(provider->QueryService(SID_STopLevelBrowser, IID_PPV_ARGS(shellBrowser.put()))) ||
            FAILED(shellBrowser->QueryActiveShellView(view.put())))
            continue;
        auto folderView = view.try_as<IFolderView>();
        winrt::com_ptr<IPersistFolder2> folder;
        if (!folderView || FAILED(folderView->GetFolder(IID_PPV_ARGS(folder.put())))) continue;
        PIDLIST_ABSOLUTE pidl = nullptr;
        if (FAILED(folder->GetCurFolder(&pidl)) || !pidl) continue;
        wchar_t* name = nullptr;
        std::wstring result;
        if (SUCCEEDED(SHGetNameFromIDList(pidl, SIGDN_DESKTOPABSOLUTEPARSING, &name)) && name) result = name;
        CoTaskMemFree(name);
        CoTaskMemFree(pidl);
        if (!result.empty()) return result;
    }
    return {};
}

// A window showing a document: its title starts with a file name ("report.pdf - Acrobat",
// "notes.txt - Notepad"). Returns {file name, extension}, or empty.
inline std::pair<std::wstring, std::wstring> DocumentInTitle(HWND hwnd) {
    wchar_t title[260]{};
    if (!GetWindowTextW(hwnd, title, 260)) return {};
    std::wstring t = title;
    for (auto sep : {L" - ", L" \x2014 ", L" \x2013 ", L" | "}) {
        auto at = t.find(sep);
        if (at != std::wstring::npos) t = t.substr(0, at);
    }
    while (!t.empty() && (t.back() == L' ' || t.back() == L'*' || t.back() == L'\x25CF')) t.pop_back();
    while (!t.empty() && (t.front() == L'*' || t.front() == L'\x25CF' || t.front() == L' ')) t.erase(0, 1);
    auto dot = t.rfind(L'.');
    if (dot == std::wstring::npos || dot == 0 || t.size() - dot > 6) return {};
    std::wstring ext = t.substr(dot);
    for (auto& c : ext) c = static_cast<wchar_t>(towlower(c));
    static wchar_t const* const kDocuments[] = {L".pdf", L".doc", L".docx", L".xls", L".xlsx", L".csv", L".ppt", L".pptx", L".txt", L".md",
                                                L".rtf", L".odt", L".ods", L".odp", L".epub", L".jpg", L".jpeg", L".png", L".gif", L".webp",
                                                L".bmp", L".heic", L".svg", L".mp4", L".mkv", L".mov", L".avi", L".mp3", L".flac", L".wav",
                                                L".zip", L".rar", L".7z", L".psd", L".ai", L".json", L".xml", L".html", L".log", L".ini"};
    for (auto d : kDocuments)
        if (ext == d) return {t, ext};
    return {};
}

// The icon Windows gives a file type (no such file needed), `size` px.
inline HBITMAP LoadFileTypeIcon(std::wstring const& ext, int size) {
    wchar_t temp[MAX_PATH]{};
    GetTempPathW(MAX_PATH, temp);
    std::wstring path = std::wstring(temp) + L"ydesk-type" + ext;
    PIDLIST_ABSOLUTE pidl = SHSimpleIDListFromPath(path.c_str());
    if (!pidl) return nullptr;
    winrt::com_ptr<IShellItemImageFactory> factory;
    HBITMAP bitmap = nullptr;
    if (SUCCEEDED(SHCreateItemFromIDList(pidl, IID_PPV_ARGS(factory.put()))))
        if (FAILED(factory->GetImage({size, size}, SIIGBF_ICONONLY | SIIGBF_BIGGERSIZEOK, &bitmap))) bitmap = nullptr;
    CoTaskMemFree(pidl);
    return bitmap;
}

// The ID Windows' taskbar groups an app by: its own AppUserModelID, else the one Windows makes from
// its exe path (known folders as GUIDs: "{6D809377-...}\Notepad++\notepad++.exe").
inline std::wstring TaskbarAppId(AppEntry const& app) {
    if (!app.appId.empty()) return app.appId;
    if (app.targetPath.empty()) return {};
    for (auto const* folder : {&FOLDERID_ProgramFilesX64, &FOLDERID_ProgramFilesX86, &FOLDERID_System, &FOLDERID_SystemX86, &FOLDERID_Windows}) {
        PWSTR base = nullptr;
        if (FAILED(SHGetKnownFolderPath(*folder, 0, nullptr, &base)) || !base) continue;
        std::wstring prefix = base;
        CoTaskMemFree(base);
        if (prefix.empty() || app.targetPath.size() <= prefix.size() + 1 || app.targetPath[prefix.size()] != L'\\' ||
            _wcsnicmp(app.targetPath.c_str(), prefix.c_str(), prefix.size()))
            continue;
        wchar_t guid[64]{};
        StringFromGUID2(*folder, guid, 64);
        return guid + app.targetPath.substr(prefix.size());
    }
    return app.targetPath;
}

struct RecentDestination {
    std::wstring name, path, arguments, directory;
    int show = SW_SHOWNORMAL;
    bool shellLink = false;
};
inline RecentDestination ReadRecentLink(IShellLinkW* link) {
    wchar_t path[32768]{}, description[260]{}, arguments[32768]{}, directory[32768]{};
    RecentDestination item;
    link->GetPath(path, 32768, nullptr, SLGP_RAWPATH);
    link->GetDescription(description, 260);
    link->GetArguments(arguments, 32768);
    link->GetWorkingDirectory(directory, 32768);
    link->GetShowCmd(&item.show);
    item.name = description[0] ? description : std::filesystem::path(path).filename().wstring();
    item.path = path; item.arguments = arguments; item.directory = directory; item.shellLink = true;
    return item;
}
// What Windows' taskbar menu lists for an app: its recent (else frequent) items.
// (Apps' own task lists live in files Windows gives no reader for, so they are not here.)
inline std::vector<RecentDestination> RecentItems(std::wstring const& appId, UINT max = 8, bool* frequent = nullptr) {
    std::vector<RecentDestination> out;
    if (frequent) *frequent = false;
    if (appId.empty()) return out;
    winrt::com_ptr<IApplicationDocumentLists> lists;
    if (FAILED(CoCreateInstance(CLSID_ApplicationDocumentLists, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(lists.put())))) return out;
    if (FAILED(lists->SetAppID(appId.c_str()))) return out;
    for (auto type : {ADLT_RECENT, ADLT_FREQUENT}) {
        if (frequent) *frequent = type == ADLT_FREQUENT;
        winrt::com_ptr<IObjectArray> array;
        if (FAILED(lists->GetList(type, max, IID_PPV_ARGS(array.put()))) || !array) continue;
        UINT n = 0;
        array->GetCount(&n);
        for (UINT i = 0; i < n && out.size() < max; i++) {
            winrt::com_ptr<IShellItem> item;
            if (SUCCEEDED(array->GetAt(i, IID_PPV_ARGS(item.put())))) {
                wchar_t *name = nullptr, *parsing = nullptr;
                if (SUCCEEDED(item->GetDisplayName(SIGDN_NORMALDISPLAY, &name)) && SUCCEEDED(item->GetDisplayName(SIGDN_DESKTOPABSOLUTEPARSING, &parsing)) &&
                    name && parsing)
                    out.push_back({name, parsing});
                CoTaskMemFree(name);
                CoTaskMemFree(parsing);
                continue;
            }
            winrt::com_ptr<IShellLinkW> link;
            if (SUCCEEDED(array->GetAt(i, IID_PPV_ARGS(link.put())))) {
                auto destination = ReadRecentLink(link.get());
                if (!destination.path.empty()) out.push_back(std::move(destination));
            }
        }
        if (!out.empty()) break;
    }
    return out;
}

inline bool LaunchApp(AppEntry const& app, bool waitForShell = false) {
    SHELLEXECUTEINFOW info{sizeof(info)};
    info.fMask = (waitForShell ? SEE_MASK_NOASYNC : SEE_MASK_ASYNCOK) | SEE_MASK_FLAG_NO_UI;
    info.lpFile = app.launchPath.c_str();
    // A direct executable uses its own working directory, like a shortcut.
    std::wstring directory;
    auto path = std::filesystem::path(app.launchPath);
    if (path.is_absolute() && Lower(path.extension().wstring()) == L".exe") {
        directory = path.parent_path().wstring();
        info.lpDirectory = directory.c_str();
    }
    info.nShow = SW_SHOWNORMAL;
    return ShellExecuteExW(&info) != FALSE;
}

inline HWND ActivationWindow(HWND hwnd) {
    if (!IsWindow(hwnd)) return nullptr;
    // A modal dialog, not its disabled owner, must receive focus.
    HWND popup = GetLastActivePopup(hwnd);
    if (popup && popup != hwnd && IsWindowVisible(popup) && IsWindowEnabled(popup)) return popup;
    return hwnd;
}

inline void RestoreMinimizedWindow(HWND hwnd) {
    if (!hwnd || !IsIconic(hwnd)) return;
    WINDOWPLACEMENT placement{sizeof(placement)};
    bool maximized = GetWindowPlacement(hwnd, &placement) && (placement.flags & WPF_RESTORETOMAXIMIZED);
    ShowWindowAsync(hwnd, maximized ? SW_SHOWMAXIMIZED : SW_RESTORE);
}

inline bool IsActivationForeground(HWND target, HWND foreground) {
    if (!target || !foreground || !IsWindowVisible(target) || IsIconic(target) || IsIconic(foreground)) return false;
    if (target == foreground) return true;
    HWND root = GetAncestor(target, GA_ROOTOWNER);
    return root && root == GetAncestor(foreground, GA_ROOTOWNER) && !IsIconic(root);
}

inline bool BringToFront(HWND hwnd, bool allowInputAttach = true) {
    if (!IsWindow(hwnd)) return false;
    HWND owner = GetAncestor(hwnd, GA_ROOTOWNER);
    RestoreMinimizedWindow(owner);
    hwnd = ActivationWindow(hwnd);
    if (!hwnd) return false;
    if (hwnd != owner) RestoreMinimizedWindow(hwnd);
    // A full-screen app that keeps itself above everything (many games) would
    // still cover it: switching away minimizes it, as Alt+Tab does.
    if (HWND cover = FullscreenWindow(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST), hwnd);
        cover && cover == GetForegroundWindow()) ShowWindowAsync(cover, SW_MINIMIZE);
    // We just received the user's click, so Windows normally lets us hand
    // focus over; if it refuses (another app holds on to it), join the
    // foreground's input queue for a moment to raise it anyway.
    SetWindowPos(hwnd, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_ASYNCWINDOWPOS | SWP_SHOWWINDOW);
    SetForegroundWindow(hwnd);
    if (IsActivationForeground(hwnd, GetForegroundWindow())) return true;
    if (!allowInputAttach) return false;
    if (IsHungAppWindow(hwnd)) return false; // never tie Dock's input queue to a hung application
    HWND foreground = GetForegroundWindow();
    if (foreground && IsHungAppWindow(foreground)) return false;
    DWORD theirs = foreground ? GetWindowThreadProcessId(foreground, nullptr) : 0, ours = GetCurrentThreadId();
    bool attached = theirs && theirs != ours && AttachThreadInput(ours, theirs, TRUE);
    BringWindowToTop(hwnd);
    SetForegroundWindow(hwnd);
    if (attached) AttachThreadInput(ours, theirs, FALSE);
    if (!IsActivationForeground(hwnd, GetForegroundWindow())) SwitchToThisWindow(hwnd, TRUE);
    return IsActivationForeground(hwnd, GetForegroundWindow());
}

// A click always shows the app: open it if it is not running; bring its
// window to the front; if it is already in front, the next of its windows
// (one window: it stays). Windows closed since the dock last looked are skipped.
inline HWND AppActivationTarget(AppEntry const& app) {
    std::vector<HWND> windows;
    for (HWND w : app.windows) {
        if (IsWindow(w) && (IsWindowVisible(w) || IsIconic(w))) windows.push_back(w);
    }
    if (windows.empty()) return nullptr;
    HWND foreground = GetForegroundWindow();
    auto inFront = std::find(windows.begin(), windows.end(), foreground);
    HWND target = windows.front();
    if (inFront != windows.end()) {
        if (windows.size() > 1) target = std::next(inFront) == windows.end() ? windows.front() : *std::next(inFront);
    }
    return ActivationWindow(target);
}
inline void ActivateApp(AppEntry const& app) {
    if (HWND target = AppActivationTarget(app)) BringToFront(target);
    else LaunchApp(app);
}

inline void CloseApp(AppEntry const& app) {
    for (HWND w : app.windows) PostMessageW(w, WM_CLOSE, 0, 0);
}

}  // namespace ydesk
