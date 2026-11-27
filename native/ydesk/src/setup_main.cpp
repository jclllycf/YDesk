// YDesk Setup & In-Place Sync Updater (ydesk-setup.exe / YDesk-Setup.exe)
// A standalone per-user Windows GUI installer & updater for YDesk:
//  1. Language selection first: English (en-US) / 简体中文 (zh-CN), persisted to settings.ini.
//  2. Full installation & in-place sync update without uninstalling existing versions.
//  3. Preserves user settings.ini, dock.tsv, launcher-layout.tsv, start-pins.txt, statusbar-layout.ini,
//     while seeding curated defaults on a fresh install so new users get the exact full YDesk experience.
//  4. Supports local payload archives (YDesk-Update-*.zip / YDesk-Full-*.zip), user-picked .zip packages,
//     or automatic download from GitHub Releases when a repository URL is configured.
#include <windows.h>
#include <commctrl.h>
#include <commdlg.h>
#include <d2d1.h>
#include <dwrite.h>
#include <dwmapi.h>
#include <shellapi.h>
#include <shlobj.h>
#include <tlhelp32.h>
#include <windowsx.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <string>
#include <thread>
#include <vector>

namespace fs = std::filesystem;

namespace {

constexpr UINT WM_SETUP_PROGRESS = WM_APP + 101;
constexpr UINT WM_SETUP_DONE = WM_APP + 102;

enum class Lang { Zh, En };
enum class Mode { Install, Update, Uninstall };

struct Strings {
    wchar_t const* windowTitle;
    wchar_t const* subtitle;
    wchar_t const* langLabel;
    wchar_t const* statusDetectedInstalled;
    wchar_t const* statusFreshInstall;
    wchar_t const* pkgDetectedFull;
    wchar_t const* pkgDetectedUpdate;
    wchar_t const* pkgDetectedInstalled;
    wchar_t const* pkgNone;
    wchar_t const* optDefaultExperience;
    wchar_t const* optAutostart;
    wchar_t const* optDesktopShortcut;
    wchar_t const* btnInstallFull;
    wchar_t const* btnSyncUpdate;
    wchar_t const* btnPickPackage;
    wchar_t const* btnUninstall;
    wchar_t const* btnLaunch;
    wchar_t const* btnClose;
    wchar_t const* notePreserve;
    wchar_t const* stepStopping;
    wchar_t const* stepExtracting;
    wchar_t const* stepConfiguring;
    wchar_t const* stepPermissions;
    wchar_t const* stepStarting;
    wchar_t const* stepDoneInstall;
    wchar_t const* stepDoneUpdate;
    wchar_t const* stepDoneUninstall;
    wchar_t const* errNoPackage;
};

constexpr Strings kZh{
    L"YDesk 安装与同步更新程序 v1.0.0",
    L"Quiet Glass · 悬浮程序坞 · 全屏启动台 · 状态栏 · 内置效率工具集",
    L"第一步：选择界面语言 / Select Language",
    L"当前状态：已检测到本机已安装 YDesk（支持直接覆盖同步更新，保留全部个人布局与设置）",
    L"当前状态：全新安装（将部署完整版 YDesk 桌面体验与全部内置效率模块）",
    L"已就绪安装包：本地完整版离线包 — ",
    L"已就绪更新包：本地增量同步更新包 — ",
    L"已就绪源目录：本机现有完整版组件库（可直接同步或修复更新）",
    L"未在同目录检测到离线包（可点击“选择更新包/安装包”或配置 GitHub 源在线拉取）",
    L"应用作者同款完整体验配置（首次安装自动启用果冻玻璃、状态栏与精选效率模块；更新时不覆盖已有个人设置）",
    L"开机自动启动 YDesk（写入当前用户 HKCU Run）",
    L"在桌面与开始菜单创建 YDesk 设置快捷方式",
    L"一键安装完整版",
    L"直接同步更新",
    L"选择本地包 (.zip)…",
    L"卸载并恢复原生桌面",
    L"完成并启动 YDesk",
    L"关闭",
    L"同步更新机制说明：更新时无需卸载旧版。程序会自动平滑停止运行中的宿主、仅替换更新的核心与模块文件，并 100% 保留你的程序坞固定项、应用收纳盒布局与个性化设置。",
    L"正在平滑退出运行中的 YDesk 与后台模块宿主…",
    L"正在同步部署 YDesk 核心程序、外壳玻璃适配器与效率模块…",
    L"正在同步语言偏好、完整版默认配置与快捷方式…",
    L"正在配置 Windows 外壳与输入法宿主（AppContainer）只读访问权限…",
    L"正在启动新版本 YDesk…",
    L"完整版安装成功！YDesk 已启动并应用你选择的语言。",
    L"同步更新完成！所有个人布局与设置均已保留，新版 YDesk 已生效。",
    L"YDesk 已卸载，Windows 原生任务栏与桌面已恢复（个人配置文件保留在 %LOCALAPPDATA%\\YDesk）。",
    L"未找到可用的安装包或更新包 (.zip)。请将 YDesk-Full-*.zip 或 YDesk-Update-*.zip 放在本程序同目录下，或点击“选择本地包”手动指定。"
};

constexpr Strings kEn{
    L"YDesk Setup & Sync Updater v1.0.0",
    L"Quiet Glass · Floating Dock · Fullscreen Apps · Status Bar · Integrated Productivity Suite",
    L"Step 1: Select Interface Language / 选择界面语言",
    L"Status: Existing YDesk installation detected (Ready for in-place sync update; all layouts & settings preserved)",
    L"Status: Fresh installation (Deploys the complete YDesk desktop experience and all integrated tools)",
    L"Package ready: Full offline bundle — ",
    L"Package ready: In-place update bundle — ",
    L"Source ready: Installed full runtime payload (Ready to sync or repair in place)",
    L"No local archive found beside Setup (Click 'Choose Package (.zip)' or configure GitHub release URL)",
    L"Apply the complete curated experience preset (Enables jelly glass, status bar & tools on fresh install; preserves existing user settings on update)",
    L"Start YDesk automatically when I sign in to Windows (HKCU Run)",
    L"Create YDesk Settings shortcuts on Desktop and Start Menu",
    L"Install Full Experience",
    L"Sync Update In-Place",
    L"Choose Package (.zip)…",
    L"Uninstall & Restore Windows",
    L"Finish & Start YDesk",
    L"Close",
    L"In-Place Sync Update: No need to uninstall previous versions. Setup gracefully stops active hosts, updates binaries and adapters in place, and preserves 100% of your Dock pins, Apps collections, and preferences.",
    L"Gracefully stopping running YDesk and module hosts…",
    L"Deploying YDesk core binaries, shell glass adapters, and modules…",
    L"Synchronizing language preference, curated configuration, and shortcuts…",
    L"Granting read-only AppContainer permissions for Windows shell & input panels…",
    L"Starting the updated YDesk…",
    L"Full installation complete! YDesk is now running in your chosen language.",
    L"In-place sync update complete! Your layouts and settings were preserved and YDesk is active.",
    L"YDesk has been uninstalled and the native Windows taskbar is restored (user data kept in %LOCALAPPDATA%\\YDesk).",
    L"No installation or update package (.zip) found. Place YDesk-Full-*.zip or YDesk-Update-*.zip beside this installer, or click 'Choose Package (.zip)'."
};

std::wstring KnownFolder(REFKNOWNFOLDERID id) {
    PWSTR p = nullptr;
    std::wstring res;
    if (SUCCEEDED(SHGetKnownFolderPath(id, 0, nullptr, &p))) res = p;
    CoTaskMemFree(p);
    return res;
}

std::wstring InstallDir() { return KnownFolder(FOLDERID_LocalAppData) + L"\\Programs\\YDesk"; }
std::wstring DataDir() { return KnownFolder(FOLDERID_LocalAppData) + L"\\YDesk"; }
std::wstring SettingsIniPath() { return DataDir() + L"\\settings.ini"; }
std::wstring SelfPath() {
    wchar_t buf[32768]{};
    GetModuleFileNameW(nullptr, buf, 32768);
    return buf;
}
std::wstring SelfDir() {
    fs::path p(SelfPath());
    return p.parent_path().wstring();
}

bool FileExists(std::wstring const& path) {
    DWORD a = GetFileAttributesW(path.c_str());
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}
bool DirExists(std::wstring const& path) {
    DWORD a = GetFileAttributesW(path.c_str());
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY);
}

// Curated default settings matching the author's complete daily experience.
struct DefaultKey { wchar_t const *section, *key, *value; };
constexpr DefaultKey kCuratedDefaults[] = {
    {L"dock", L"fullscreen", L"shrink"},
    {L"dock", L"maximized", L"shrink"},
    {L"dock", L"middleclose", L"1"},
    {L"dock", L"middlekill", L"1"},
    {L"dock", L"volumewheel", L"1"},
    {L"glass", L"mode", L"0"},
    {L"glass", L"strength", L"100"},
    {L"glass", L"adaptive", L"1"},
    {L"glass", L"rainbow", L"100"},
    {L"skin", L"quicksettings", L"0"},
    {L"skin", L"controlcenter", L"1"},
    {L"skin", L"notificationinprocess", L"1"},
    {L"skin", L"notificationlive", L"1"},
    {L"skin", L"inputglassnative", L"1"},
    {L"skin", L"inputlive", L"1"},
    {L"skin", L"hardwareosd", L"1"},
    {L"statusbar", L"enabled", L"1"},
    {L"statusbar", L"reserve", L"1"},
    {L"statusbar", L"tray", L"1"},
    {L"statusbar", L"media", L"0"},
    {L"statusbar", L"cpu", L"1"},
    {L"start", L"own", L"1"},
    {L"desktop", L"cover", L"1"},
    {L"desktop", L"syncnew", L"1"},
    {L"winkeys", L"space", L"1"},
    {L"winkeys", L"h", L"0"},
    {L"voice", L"nativeglass", L"1"},
    {L"browser", L"tabwheel", L"1"},
    {L"colorpicker", L"enabled", L"1"},
    {L"colorpicker", L"hotkey", L"Win+Shift+C"},
    {L"colorpicker", L"changecursor", L"0"},
    {L"colorpicker", L"showname", L"1"},
    {L"colorpicker", L"activation", L"picker"},
    {L"colorpicker", L"primary", L"editor"},
    {L"colorpicker", L"middle", L"copy"},
    {L"colorpicker", L"secondary", L"close"},
    {L"colorpicker", L"format", L"HEX"},
    {L"colorpicker", L"history", L"20"},
    {L"awake", L"mode", L"passive"},
    {L"awake", L"minutes", L"60"},
    {L"awake", L"display", L"1"},
    {L"alwaysontop", L"enabled", L"1"},
    {L"cropandlock", L"enabled", L"1"},
    {L"grabandmove", L"enabled", L"1"},
    {L"findmymouse", L"enabled", L"1"},
    {L"mousehighlighter", L"enabled", L"1"},
    {L"quickaccent", L"enabled", L"1"},
    {L"textextractor", L"enabled", L"1"},
    {L"advancedpaste", L"enabled", L"1"},
    {L"shortcutguide", L"enabled", L"1"},
    {L"measure", L"enabled", L"1"},
    {L"envvars", L"enabled", L"1"},
    {L"registrypreview", L"enabled", L"1"},
    {L"filelocksmith", L"enabled", L"1"},
    {L"imageresizer", L"enabled", L"1"},
    {L"powerrename", L"enabled", L"1"},
    {L"newplus", L"enabled", L"1"},
    {L"fileexplorer", L"enabled", L"1"},
    {L"peek", L"enabled", L"1"},
    {L"cmdpal", L"enabled", L"1"},
    {L"classicmenu", L"enabled", L"1"},
    {L"windowarrange", L"enabled", L"1"},
    {L"folderpicker", L"enabled", L"1"},
    {L"filesizes", L"enabled", L"1"},
    {L"fancyzones", L"enabled", L"1"},
};

void EnsureIniFile(std::wstring const& path) {
    fs::create_directories(fs::path(path).parent_path());
    if (!FileExists(path)) {
        HANDLE f = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (f != INVALID_HANDLE_VALUE) {
            const wchar_t bom = 0xFEFF;
            DWORD w = 0;
            WriteFile(f, &bom, sizeof(bom), &w, nullptr);
            CloseHandle(f);
        }
    }
}

void ApplyLanguageAndPreset(Lang lang, bool applyCuratedDefaults) {
    std::wstring ini = SettingsIniPath();
    EnsureIniFile(ini);
    // Always write the user's explicitly chosen language in the installer/updater.
    WritePrivateProfileStringW(L"ui", L"language", lang == Lang::Zh ? L"zh-CN" : L"en-US", ini.c_str());
    if (applyCuratedDefaults) {
        // Only fill keys that do not already exist in settings.ini so an in-place update
        // never overwrites a user's customized preferences.
        for (auto const& item : kCuratedDefaults) {
            wchar_t existing[64]{};
            GetPrivateProfileStringW(item.section, item.key, L"\x1", existing, 64, ini.c_str());
            if (existing[0] == L'\x1') {
                WritePrivateProfileStringW(item.section, item.key, item.value, ini.c_str());
            }
        }
    }
    WritePrivateProfileStringW(nullptr, nullptr, nullptr, ini.c_str());
}

DWORD RunHiddenPowerShell(std::wstring const& script) {
    std::wstring cmd = L"powershell.exe -NoProfile -NonInteractive -ExecutionPolicy Bypass -Command \"" + script + L"\"";
    STARTUPINFOW si{sizeof(si)};
    si.dwFlags = STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi))
        return GetLastError();
    WaitForSingleObject(pi.hProcess, 300000);
    DWORD code = 1;
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return code;
}

void StopRunningYDeskProcesses(std::wstring const& installDir) {
    std::wstring ydeskExe = installDir + L"\\ydesk.exe";
    if (FileExists(ydeskExe)) {
        std::wstring cmd = L"\"" + ydeskExe + L"\" --quit";
        STARTUPINFOW si{sizeof(si)};
        PROCESS_INFORMATION pi{};
        if (CreateProcessW(ydeskExe.c_str(), cmd.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) {
            WaitForSingleObject(pi.hProcess, 5000);
            CloseHandle(pi.hThread);
            CloseHandle(pi.hProcess);
        }
    }
    if (HANDLE e = OpenEventW(EVENT_MODIFY_STATE, FALSE, L"Local\\YDeskPinyinGlassStop")) {
        SetEvent(e);
        CloseHandle(e);
    }
    // Wait up to 6 seconds for graceful exit of ydesk.exe and its child hosts.
    DWORD selfPid = GetCurrentProcessId();
    for (int attempt = 0; attempt < 30; ++attempt) {
        bool anyRunning = false;
        HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
        if (snap != INVALID_HANDLE_VALUE) {
            PROCESSENTRY32W entry{sizeof(entry)};
            for (BOOL ok = Process32FirstW(snap, &entry); ok; ok = Process32NextW(snap, &entry)) {
                if (entry.th32ProcessID == selfPid) continue;
                HANDLE p = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, entry.th32ProcessID);
                if (!p) continue;
                wchar_t img[32768]{};
                DWORD len = 32768;
                if (QueryFullProcessImageNameW(p, 0, img, &len)) {
                    std::wstring path(img);
                    if (path.size() > installDir.size() &&
                        _wcsnicmp(path.c_str(), installDir.c_str(), installDir.size()) == 0 &&
                        _wcsicmp(entry.szExeFile, L"ydesk-setup.exe") != 0 &&
                        _wcsicmp(entry.szExeFile, L"YDesk-Setup.exe") != 0) {
                        anyRunning = true;
                    }
                }
                CloseHandle(p);
            }
            CloseHandle(snap);
        }
        if (!anyRunning) break;
        Sleep(200);
    }
    // Terminate any lingering helper processes inside installDir (never touches Explorer or external apps).
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap != INVALID_HANDLE_VALUE) {
        PROCESSENTRY32W entry{sizeof(entry)};
        for (BOOL ok = Process32FirstW(snap, &entry); ok; ok = Process32NextW(snap, &entry)) {
            if (entry.th32ProcessID == selfPid) continue;
            HANDLE p = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | PROCESS_TERMINATE | SYNCHRONIZE, FALSE, entry.th32ProcessID);
            if (!p) continue;
            wchar_t img[32768]{};
            DWORD len = 32768;
            if (QueryFullProcessImageNameW(p, 0, img, &len)) {
                std::wstring path(img);
                if (path.size() > installDir.size() &&
                    _wcsnicmp(path.c_str(), installDir.c_str(), installDir.size()) == 0 &&
                    _wcsicmp(entry.szExeFile, L"ydesk-setup.exe") != 0 &&
                    _wcsicmp(entry.szExeFile, L"YDesk-Setup.exe") != 0) {
                    TerminateProcess(p, 0);
                    WaitForSingleObject(p, 2000);
                }
            }
            CloseHandle(p);
        }
        CloseHandle(snap);
    }
}

// If a target DLL (like ydesk-control-center.dll or pinyin-glass-tap.dll) is currently mapped
// inside ShellHost.exe, ShellExperienceHost.exe, or TextInputHost.exe, Windows allows renaming
// an in-use DLL on the same volume so the new DLL can be written immediately without killing Explorer!
void PrepareInUseFilesForOverwrite(std::wstring const& dir) {
    if (!DirExists(dir)) return;
    // First try cleaning up old .old-update files that are no longer locked
    std::error_code ec;
    for (auto const& entry : fs::recursive_directory_iterator(dir, ec)) {
        if (!entry.is_regular_file(ec)) continue;
        auto name = entry.path().filename().wstring();
        if (name.find(L".old-update") != std::wstring::npos ||
            name.find(L".previous") != std::wstring::npos ||
            name.find(L".temporary") != std::wstring::npos) {
            fs::remove(entry.path(), ec);
        }
    }
    // Check active .dll and .exe files inside ShellPanels and Modules\Inject
    for (auto const& sub : {L"ShellPanels", L"Modules\\Inject"}) {
        fs::path subPath = fs::path(dir) / sub;
        if (!fs::exists(subPath, ec)) continue;
        for (auto const& entry : fs::recursive_directory_iterator(subPath, ec)) {
            if (!entry.is_regular_file(ec)) continue;
            std::wstring full = entry.path().wstring();
            HANDLE h = CreateFileW(full.c_str(), GENERIC_WRITE, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
            if (h == INVALID_HANDLE_VALUE) {
                // File is currently mapped by a shell host: rename it out of the way!
                std::wstring backup = full + L"." + std::to_wstring(GetTickCount64()) + L".old-update";
                MoveFileExW(full.c_str(), backup.c_str(), MOVEFILE_REPLACE_EXISTING);
            } else {
                CloseHandle(h);
            }
        }
    }
}

class SetupWindow {
public:
    SetupWindow(HINSTANCE instance, bool startInUpdateMode, std::wstring explicitPkg, bool silent, Lang initialLang)
        : m_instance(instance), m_lang(initialLang), m_silent(silent), m_explicitPkg(std::move(explicitPkg)) {
        DetectEnvironment(startInUpdateMode);
    }

    int Run() {
        if (m_silent) {
            bool ok = ExecuteInstallOrUpdate(nullptr);
            return ok ? 0 : 1;
        }
        D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, &m_d2d);
        DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory), reinterpret_cast<IUnknown**>(&m_dwrite));

        WNDCLASSEXW wc{sizeof(wc)};
        wc.hInstance = m_instance;
        wc.lpfnWndProc = StaticProc;
        wc.lpszClassName = L"YDeskSetupWindow";
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.hIcon = LoadIconW(m_instance, MAKEINTRESOURCEW(1));
        RegisterClassExW(&wc);

        POINT pt{};
        GetCursorPos(&pt);
        HMONITOR mon = MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST);
        MONITORINFO mi{sizeof(mi)};
        GetMonitorInfoW(mon, &mi);
        UINT dpiX = 96, dpiY = 96;
        if (HMODULE shcore = LoadLibraryExW(L"shcore.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32)) {
            using GetDpiForMonitorFn = HRESULT(WINAPI*)(HMONITOR, int, UINT*, UINT*);
            if (auto fn = reinterpret_cast<GetDpiForMonitorFn>(GetProcAddress(shcore, "GetDpiForMonitor")))
                fn(mon, 0, &dpiX, &dpiY);
            FreeLibrary(shcore);
        }
        m_scale = std::max(1.0f, dpiX / 96.0f);
        int w = static_cast<int>(std::round(660 * m_scale));
        int h = static_cast<int>(std::round(510 * m_scale));
        int x = mi.rcWork.left + (mi.rcWork.right - mi.rcWork.left - w) / 2;
        int y = mi.rcWork.top + (mi.rcWork.bottom - mi.rcWork.top - h) / 2;

        m_hwnd = CreateWindowExW(WS_EX_APPWINDOW, wc.lpszClassName, Text().windowTitle,
                                 WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX,
                                 x, y, w, h, nullptr, nullptr, m_instance, this);
        if (!m_hwnd) return 1;

        BOOL dark = TRUE;
        DwmSetWindowAttribute(m_hwnd, 20 /* DWMWA_USE_IMMERSIVE_DARK_MODE */, &dark, sizeof(dark));
        DWORD corner = 2 /* DWMWCP_ROUND */;
        DwmSetWindowAttribute(m_hwnd, 33 /* DWMWA_WINDOW_CORNER_PREFERENCE */, &corner, sizeof(corner));

        ShowWindow(m_hwnd, SW_SHOWNORMAL);
        UpdateWindow(m_hwnd);

        MSG msg{};
        while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        if (m_rt) m_rt->Release();
        if (m_dwrite) m_dwrite->Release();
        if (m_d2d) m_d2d->Release();
        return 0;
    }

private:
    struct ButtonHit {
        D2D1_RECT_F rect;
        int id;
        bool enabled;
    };

    HINSTANCE m_instance{};
    HWND m_hwnd{};
    ID2D1Factory* m_d2d{};
    IDWriteFactory* m_dwrite{};
    ID2D1HwndRenderTarget* m_rt{};
    float m_scale = 1.0f;

    Lang m_lang = Lang::Zh;
    bool m_installed = false;
    bool m_updateMode = false;
    bool m_silent = false;
    bool m_optCurated = true;
    bool m_optAutostart = true;
    bool m_optShortcuts = true;

    std::wstring m_explicitPkg;
    std::wstring m_detectedFullPkg;
    std::wstring m_detectedUpdatePkg;
    std::wstring m_stagedDir;

    bool m_busy = false;
    bool m_finished = false;
    float m_progress = 0.0f;
    std::wstring m_statusLine;
    int m_hoverId = 0;
    std::vector<ButtonHit> m_hits;

    Strings const& Text() const { return m_lang == Lang::Zh ? kZh : kEn; }

    void DetectEnvironment(bool forceUpdateMode) {
        std::wstring ini = SettingsIniPath();
        if (FileExists(ini)) {
            wchar_t langBuf[32]{};
            GetPrivateProfileStringW(L"ui", L"language", L"", langBuf, 32, ini.c_str());
            if (_wcsicmp(langBuf, L"en-US") == 0) m_lang = Lang::En;
            else if (_wcsicmp(langBuf, L"zh-CN") == 0) m_lang = Lang::Zh;
        }
        m_installed = FileExists(InstallDir() + L"\\ydesk.exe");
        m_updateMode = forceUpdateMode || m_installed;

        // Scan beside the setup executable and parent directory for packages
        std::vector<std::wstring> searchDirs = {SelfDir()};
        fs::path parent = fs::path(SelfDir()).parent_path();
        if (!parent.empty()) searchDirs.push_back(parent.wstring());

        if (!m_explicitPkg.empty() && FileExists(m_explicitPkg)) {
            if (m_explicitPkg.find(L"Update") != std::wstring::npos || m_explicitPkg.find(L"update") != std::wstring::npos)
                m_detectedUpdatePkg = m_explicitPkg;
            else
                m_detectedFullPkg = m_explicitPkg;
        }

        std::error_code ec;
        for (auto const& d : searchDirs) {
            if (FileExists(d + L"\\payload\\ydesk.exe")) m_stagedDir = d + L"\\payload";
            for (auto const& entry : fs::directory_iterator(d, ec)) {
                if (!entry.is_regular_file(ec)) continue;
                std::wstring name = entry.path().filename().wstring();
                std::wstring ext = entry.path().extension().wstring();
                if (_wcsicmp(ext.c_str(), L".zip") != 0) continue;
                if (name.find(L"YDesk-Full") != std::wstring::npos || name.find(L"ydesk-full") != std::wstring::npos) {
                    if (m_detectedFullPkg.empty()) m_detectedFullPkg = entry.path().wstring();
                } else if (name.find(L"YDesk-Update") != std::wstring::npos || name.find(L"ydesk-update") != std::wstring::npos) {
                    if (m_detectedUpdatePkg.empty()) m_detectedUpdatePkg = entry.path().wstring();
                }
            }
        }
    }

    std::wstring ActivePackagePath() const {
        if (!m_explicitPkg.empty() && FileExists(m_explicitPkg)) return m_explicitPkg;
        if (m_installed && !m_detectedUpdatePkg.empty()) return m_detectedUpdatePkg;
        if (!m_detectedFullPkg.empty()) return m_detectedFullPkg;
        if (!m_detectedUpdatePkg.empty()) return m_detectedUpdatePkg;
        return L"";
    }

    std::wstring PackageSummaryText() const {
        auto const& t = Text();
        if (!m_explicitPkg.empty() && FileExists(m_explicitPkg))
            return std::wstring(t.pkgDetectedUpdate) + fs::path(m_explicitPkg).filename().wstring();
        if (m_installed && !m_detectedUpdatePkg.empty())
            return std::wstring(t.pkgDetectedUpdate) + fs::path(m_detectedUpdatePkg).filename().wstring();
        if (!m_detectedFullPkg.empty())
            return std::wstring(t.pkgDetectedFull) + fs::path(m_detectedFullPkg).filename().wstring();
        if (!m_detectedUpdatePkg.empty())
            return std::wstring(t.pkgDetectedUpdate) + fs::path(m_detectedUpdatePkg).filename().wstring();
        if (!m_stagedDir.empty())
            return std::wstring(t.pkgDetectedFull) + L"payload\\";
        if (m_installed)
            return t.pkgDetectedInstalled;
        return t.pkgNone;
    }

    void PickPackageDialog() {
        wchar_t file[MAX_PATH]{};
        OPENFILENAMEW ofn{sizeof(ofn)};
        ofn.hwndOwner = m_hwnd;
        ofn.lpstrFilter = L"YDesk Package (*.zip)\0*.zip\0All Files (*.*)\0*.*\0";
        ofn.lpstrFile = file;
        ofn.nMaxFile = MAX_PATH;
        ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST;
        ofn.lpstrTitle = m_lang == Lang::Zh ? L"选择 YDesk 安装包或同步更新包 (.zip)" : L"Select YDesk Setup or Update Package (.zip)";
        if (GetOpenFileNameW(&ofn)) {
            m_explicitPkg = file;
            InvalidateRect(m_hwnd, nullptr, FALSE);
        }
    }

    bool ExecuteInstallOrUpdate(HWND notifyHwnd, bool uninstall = false) {
        auto report = [&](int pct, wchar_t const* msg) {
            m_progress = pct / 100.0f;
            m_statusLine = msg;
            if (notifyHwnd) PostMessageW(notifyHwnd, WM_SETUP_PROGRESS, pct, 0);
        };

        std::wstring dest = InstallDir();
        std::wstring data = DataDir();
        auto const& t = Text();

        if (uninstall) {
            report(15, t.stepStopping);
            StopRunningYDeskProcesses(dest);
            std::wstring exe = dest + L"\\ydesk.exe";
            if (FileExists(exe)) {
                std::wstring cmd = L"\"" + exe + L"\" --restore-native";
                STARTUPINFOW si{sizeof(si)};
                PROCESS_INFORMATION pi{};
                if (CreateProcessW(exe.c_str(), cmd.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) {
                    WaitForSingleObject(pi.hProcess, 5000);
                    CloseHandle(pi.hThread);
                    CloseHandle(pi.hProcess);
                }
            }
            report(60, t.stepConfiguring);
            std::wstring ps = L"$ErrorActionPreference='SilentlyContinue'; "
                              L"Remove-ItemProperty -Path 'HKCU:\\Software\\Microsoft\\Windows\\CurrentVersion\\Run' -Name 'YDesk'; "
                              L"$menu = Join-Path $env:APPDATA 'Microsoft\\Windows\\Start Menu\\Programs\\YDesk'; "
                              L"if (Test-Path $menu) { Remove-Item $menu -Recurse -Force }; "
                              L"$desk = Join-Path ([Environment]::GetFolderPath('Desktop')) 'YDesk Settings.lnk'; "
                              L"if (Test-Path $desk) { Remove-Item $desk -Force };";
            RunHiddenPowerShell(ps);
            report(100, t.stepDoneUninstall);
            return true;
        }

        std::wstring pkg = ActivePackagePath();
        bool hasSelfCopy = FileExists(SelfDir() + L"\\ydesk.exe") && (_wcsicmp(SelfDir().c_str(), dest.c_str()) != 0);
        if (pkg.empty() && m_stagedDir.empty() && !hasSelfCopy && !m_installed) {
            report(0, t.errNoPackage);
            return false;
        }

        report(12, t.stepStopping);
        StopRunningYDeskProcesses(dest);

        report(35, t.stepExtracting);
        fs::create_directories(dest);
        PrepareInUseFilesForOverwrite(dest);

        if (!pkg.empty()) {
            // Use Windows built-in tar.exe (fast native C archive extractor in Windows 11) or Expand-Archive fallback
            std::wstring tarCmd = L"tar.exe -xf \"" + pkg + L"\" -C \"" + dest + L"\"";
            STARTUPINFOW si{sizeof(si)};
            si.dwFlags = STARTF_USESHOWWINDOW;
            si.wShowWindow = SW_HIDE;
            PROCESS_INFORMATION pi{};
            bool extracted = false;
            if (CreateProcessW(nullptr, tarCmd.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) {
                WaitForSingleObject(pi.hProcess, 300000);
                DWORD code = 1;
                GetExitCodeProcess(pi.hProcess, &code);
                CloseHandle(pi.hThread);
                CloseHandle(pi.hProcess);
                extracted = (code == 0);
            }
            if (!extracted) {
                std::wstring psExtract = L"Expand-Archive -LiteralPath '" + pkg + L"' -DestinationPath '" + dest + L"' -Force";
                if (RunHiddenPowerShell(psExtract) != 0) {
                    report(0, L"Failed to extract package archive.");
                    return false;
                }
            }
        } else if (!m_stagedDir.empty()) {
            std::wstring psCopy = L"robocopy '" + m_stagedDir + L"' '" + dest + L"' /E /R:1 /W:1 /NFL /NDL /NJH /NJS /NP | Out-Null; exit 0";
            RunHiddenPowerShell(psCopy);
        } else if (hasSelfCopy) {
            std::wstring psCopy = L"robocopy '" + SelfDir() + L"' '" + dest + L"' /E /R:1 /W:1 /NFL /NDL /NJH /NJS /NP | Out-Null; exit 0";
            RunHiddenPowerShell(psCopy);
        }

        // Copy this Setup/Updater binary into %LOCALAPPDATA%\Programs\YDesk\ydesk-setup.exe
        // so that "Check & Sync Update" inside YDesk Settings can always launch it directly!
        std::wstring installedSetup = dest + L"\\ydesk-setup.exe";
        if (_wcsicmp(SelfPath().c_str(), installedSetup.c_str()) != 0) {
            CopyFileW(SelfPath().c_str(), installedSetup.c_str(), FALSE);
        }

        report(68, t.stepConfiguring);
        ApplyLanguageAndPreset(m_lang, m_optCurated);

        // Seed default user layout files (dock.tsv, launcher-layout.tsv, start-pins.txt, statusbar-layout.ini, symbols)
        // ONLY if the user does not already have them in %LOCALAPPDATA%\YDesk!
        std::wstring seedDir = dest + L"\\DefaultProfile";
        if (DirExists(seedDir)) {
            fs::create_directories(data);
            std::error_code ec;
            for (auto const& name : {L"dock.tsv", L"launcher-layout.tsv", L"start-pins.txt", L"statusbar-layout.ini"}) {
                fs::path srcFile = fs::path(seedDir) / name;
                fs::path dstFile = fs::path(data) / name;
                if (fs::exists(srcFile, ec) && !fs::exists(dstFile, ec)) {
                    fs::copy_file(srcFile, dstFile, fs::copy_options::none, ec);
                }
            }
            fs::path srcInject = fs::path(seedDir) / L"inject";
            fs::path dstInject = fs::path(data) / L"inject";
            if (fs::exists(srcInject, ec)) {
                for (auto const& entry : fs::recursive_directory_iterator(srcInject, ec)) {
                    auto rel = fs::relative(entry.path(), srcInject, ec);
                    fs::path target = dstInject / rel;
                    if (entry.is_directory(ec)) fs::create_directories(target, ec);
                    else if (!fs::exists(target, ec)) {
                        fs::create_directories(target.parent_path(), ec);
                        fs::copy_file(entry.path(), target, fs::copy_options::none, ec);
                    }
                }
            }
        }

        report(82, t.stepPermissions);
        // Grant AppContainer read & execute access for ShellExperienceHost and TextInputHost,
        // create shortcuts, and update HKCU Run + install.json.
        std::wstring grantScript = dest + L"\\Grant-ShellPanelsAccess.ps1";
        std::wstring psSetup = L"$ErrorActionPreference='Stop'; "
                               L"$dest = Join-Path $env:LOCALAPPDATA 'Programs\\YDesk'; "
                               L"$data = Join-Path $env:LOCALAPPDATA 'YDesk'; "
                               L"New-Item -ItemType Directory -Force -Path $data | Out-Null; "
                               L"if (Test-Path (Join-Path $dest 'Grant-ShellPanelsAccess.ps1')) { & (Join-Path $dest 'Grant-ShellPanelsAccess.ps1') -InstallDirectory $dest }; ";
        if (m_optShortcuts) {
            psSetup += L"$menu = Join-Path $env:APPDATA 'Microsoft\\Windows\\Start Menu\\Programs\\YDesk'; "
                       L"New-Item -ItemType Directory -Force -Path $menu | Out-Null; "
                       L"$sh = New-Object -ComObject WScript.Shell; "
                       L"$lnk1 = $sh.CreateShortcut((Join-Path $menu 'YDesk.lnk')); $lnk1.TargetPath = (Join-Path $dest 'ydesk.exe'); $lnk1.WorkingDirectory = $dest; $lnk1.Save(); "
                       L"$lnk2 = $sh.CreateShortcut((Join-Path $menu 'YDesk Settings.lnk')); $lnk2.TargetPath = (Join-Path $dest 'ydesk-settings.exe'); $lnk2.WorkingDirectory = $dest; $lnk2.Save(); "
                       L"$lnk3 = $sh.CreateShortcut((Join-Path $menu 'YDesk Setup & Updater.lnk')); $lnk3.TargetPath = (Join-Path $dest 'ydesk-setup.exe'); $lnk3.Arguments = '--update'; $lnk3.WorkingDirectory = $dest; $lnk3.Save(); "
                       L"$lnk4 = $sh.CreateShortcut((Join-Path $menu 'Restore Windows taskbar and desktop.lnk')); $lnk4.TargetPath = (Join-Path $dest 'ydesk.exe'); $lnk4.Arguments = '--quit'; $lnk4.WorkingDirectory = $dest; $lnk4.Save(); "
                       L"$lnkDesk = $sh.CreateShortcut((Join-Path ([Environment]::GetFolderPath('Desktop')) 'YDesk Settings.lnk')); $lnkDesk.TargetPath = (Join-Path $dest 'ydesk-settings.exe'); $lnkDesk.WorkingDirectory = $dest; $lnkDesk.Save(); ";
        }
        if (m_optAutostart) {
            psSetup += L"$exe = Join-Path $dest 'ydesk.exe'; "
                       L"Set-ItemProperty -Path 'HKCU:\\Software\\Microsoft\\Windows\\CurrentVersion\\Run' -Name 'YDesk' -Value \"`\"$exe`\"\"; ";
        }
        psSetup += L"$exe = Join-Path $dest 'ydesk.exe'; "
                   L"if (Test-Path $exe) { "
                   L"  $journal = Join-Path $data 'install.json'; "
                   L"  [ordered]@{ version = '1.0.0'; installedAt = (Get-Date).ToString('s'); language = '" + std::wstring(m_lang == Lang::Zh ? L"zh-CN" : L"en-US") + L"'; program = $dest; sha256 = (Get-FileHash $exe).Hash } | ConvertTo-Json | Out-File -LiteralPath $journal -Encoding utf8 "
                   L"};";
        RunHiddenPowerShell(psSetup);

        // Recycle idle ShellHost / TextInputHost only if DLL adapters were updated, so new glass takes effect immediately
        std::wstring ydeskExe = dest + L"\\ydesk.exe";
        if (FileExists(ydeskExe)) {
            report(94, t.stepStarting);
            STARTUPINFOW si{sizeof(si)};
            PROCESS_INFORMATION pi{};
            std::wstring cmd = L"\"" + ydeskExe + L"\"";
            if (CreateProcessW(ydeskExe.c_str(), cmd.data(), nullptr, nullptr, FALSE, 0, nullptr, dest.c_str(), &si, &pi)) {
                CloseHandle(pi.hThread);
                CloseHandle(pi.hProcess);
            }
        }

        bool wasInstalled = m_installed;
        m_installed = FileExists(ydeskExe);
        report(100, wasInstalled ? t.stepDoneUpdate : t.stepDoneInstall);
        return true;
    }

    void StartWorker(bool uninstall = false) {
        if (m_busy) return;
        m_busy = true;
        m_finished = false;
        m_progress = 0.05f;
        InvalidateRect(m_hwnd, nullptr, FALSE);
        HWND hwnd = m_hwnd;
        std::thread([this, hwnd, uninstall] {
            bool ok = ExecuteInstallOrUpdate(hwnd, uninstall);
            PostMessageW(hwnd, WM_SETUP_DONE, ok ? 1 : 0, 0);
        }).detach();
    }

    void DrawTextBlock(std::wstring const& text, D2D1_RECT_F rect, float size, D2D1_COLOR_F color, bool bold = false,
                       DWRITE_TEXT_ALIGNMENT align = DWRITE_TEXT_ALIGNMENT_LEADING) {
        if (!m_rt || !m_dwrite || text.empty()) return;
        wchar_t const* font = (m_lang == Lang::Zh) ? L"Microsoft YaHei UI" : L"Segoe UI Variable Text";
        IDWriteTextFormat* fmt = nullptr;
        if (FAILED(m_dwrite->CreateTextFormat(font, nullptr, bold ? DWRITE_FONT_WEIGHT_SEMI_BOLD : DWRITE_FONT_WEIGHT_NORMAL,
                                              DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, size, L"", &fmt)))
            return;
        fmt->SetTextAlignment(align);
        fmt->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        ID2D1SolidColorBrush* brush = nullptr;
        m_rt->CreateSolidColorBrush(color, &brush);
        if (brush) {
            m_rt->DrawTextW(text.c_str(), static_cast<UINT32>(text.size()), fmt, rect, brush, D2D1_DRAW_TEXT_OPTIONS_CLIP);
            brush->Release();
        }
        fmt->Release();
    }

    void FillRounded(D2D1_RECT_F rect, float radius, D2D1_COLOR_F fill, D2D1_COLOR_F stroke = {0, 0, 0, 0}, float strokeWidth = 1.0f) {
        D2D1_ROUNDED_RECT rr{rect, radius, radius};
        ID2D1SolidColorBrush* b = nullptr;
        if (SUCCEEDED(m_rt->CreateSolidColorBrush(fill, &b))) {
            m_rt->FillRoundedRectangle(rr, b);
            b->Release();
        }
        if (stroke.a > 0.001f && SUCCEEDED(m_rt->CreateSolidColorBrush(stroke, &b))) {
            m_rt->DrawRoundedRectangle(rr, b, strokeWidth);
            b->Release();
        }
    }

    void Render() {
        if (!m_hwnd || !m_d2d) return;
        RECT rc{};
        GetClientRect(m_hwnd, &rc);
        if (!m_rt) {
            D2D1_RENDER_TARGET_PROPERTIES props = D2D1::RenderTargetProperties();
            props.dpiX = 96.0f * m_scale;
            props.dpiY = 96.0f * m_scale;
            D2D1_HWND_RENDER_TARGET_PROPERTIES hwndProps = D2D1::HwndRenderTargetProperties(
                m_hwnd, D2D1::SizeU(rc.right - rc.left, rc.bottom - rc.top));
            if (FAILED(m_d2d->CreateHwndRenderTarget(props, hwndProps, &m_rt))) return;
        }

        m_hits.clear();
        m_rt->BeginDraw();
        m_rt->Clear(D2D1::ColorF(0x0E131D));

        auto const& t = Text();
        float W = (rc.right - rc.left) / m_scale;

        // Top glass header card
        FillRounded({20, 18, W - 20, 96}, 16, D2D1::ColorF(0x182232, 0.95f), D2D1::ColorF(0xFFFFFF, 0.12f));
        FillRounded({36, 33, 48, 48}, 12, D2D1::ColorF(0x0A84FF, 0.9f));
        DrawTextBlock(L"Y", {36, 33, 84, 81}, 24, D2D1::ColorF(0xFFFFFF), true, DWRITE_TEXT_ALIGNMENT_CENTER);
        DrawTextBlock(t.windowTitle, {98, 28, W - 36, 58}, 18, D2D1::ColorF(0xFFFFFF), true);
        DrawTextBlock(t.subtitle, {98, 58, W - 36, 84}, 12, D2D1::ColorF(0xB8C7E0));

        // Step 1: Bilingual Selector Card
        FillRounded({20, 108, W - 20, 162}, 14, D2D1::ColorF(0x151D2A, 0.95f), D2D1::ColorF(0xFFFFFF, 0.10f));
        DrawTextBlock(t.langLabel, {36, 118, 340, 152}, 13.5f, D2D1::ColorF(0xE8EEF8), true);

        auto drawPill = [&](int id, wchar_t const* label, float l, float top, float r, float b, bool selected, bool accent = false, bool enabled = true) {
            bool hot = (m_hoverId == id) && enabled;
            D2D1_COLOR_F fill = !enabled ? D2D1::ColorF(0x1C2430, 0.5f)
                              : selected ? D2D1::ColorF(0x0A84FF, 0.95f)
                              : accent   ? D2D1::ColorF(0x0A84FF, hot ? 1.0f : 0.88f)
                                         : D2D1::ColorF(0x263246, hot ? 0.95f : 0.72f);
            D2D1_COLOR_F border = (selected || accent) ? D2D1::ColorF(0x66B2FF, 0.45f) : D2D1::ColorF(0xFFFFFF, hot ? 0.25f : 0.12f);
            FillRounded({l, top, r, b}, 10, fill, border);
            DrawTextBlock(label, {l + 8, top, r - 8, b}, 13.0f, D2D1::ColorF(0xFFFFFF, enabled ? 0.98f : 0.4f), selected || accent, DWRITE_TEXT_ALIGNMENT_CENTER);
            m_hits.push_back({{l, top, r, b}, id, enabled});
        };

        drawPill(1, L"简体中文 (zh-CN)", W - 290, 118, W - 164, 152, m_lang == Lang::Zh, false, !m_busy);
        drawPill(2, L"English (en-US)", W - 154, 118, W - 34, 152, m_lang == Lang::En, false, !m_busy);

        // Status & Package Card
        FillRounded({20, 174, W - 20, 254}, 14, D2D1::ColorF(0x151D2A, 0.95f), D2D1::ColorF(0xFFFFFF, 0.10f));
        DrawTextBlock(m_installed ? t.statusDetectedInstalled : t.statusFreshInstall,
                      {36, 182, W - 36, 212}, 12.5f, m_installed ? D2D1::ColorF(0x5CE0A0) : D2D1::ColorF(0x66B2FF), true);
        DrawTextBlock(PackageSummaryText(), {36, 214, W - 190, 246}, 12.0f, D2D1::ColorF(0xC6D2E6));
        drawPill(3, t.btnPickPackage, W - 182, 213, W - 34, 245, false, false, !m_busy);

        // Options Card
        FillRounded({20, 266, W - 20, 382}, 14, D2D1::ColorF(0x151D2A, 0.95f), D2D1::ColorF(0xFFFFFF, 0.10f));
        auto drawCheck = [&](int id, float y, bool checked, wchar_t const* text) {
            bool hot = (m_hoverId == id) && !m_busy;
            FillRounded({36, y + 4, 56, y + 24}, 6, checked ? D2D1::ColorF(0x0A84FF) : D2D1::ColorF(0x243044),
                        D2D1::ColorF(0xFFFFFF, hot ? 0.35f : 0.18f));
            if (checked) DrawTextBlock(L"✓", {36, y + 2, 56, y + 24}, 13, D2D1::ColorF(0xFFFFFF), true, DWRITE_TEXT_ALIGNMENT_CENTER);
            DrawTextBlock(text, {68, y, W - 36, y + 28}, 12.2f, D2D1::ColorF(0xDCE4F2));
            m_hits.push_back({{36, y, W - 36, y + 28}, id, !m_busy});
        };
        drawCheck(10, 276, m_optCurated, t.optDefaultExperience);
        drawCheck(11, 312, m_optAutostart, t.optAutostart);
        drawCheck(12, 346, m_optShortcuts, t.optDesktopShortcut);

        // Progress or Sync explanation bar
        FillRounded({20, 392, W - 20, 440}, 12, D2D1::ColorF(0x121924, 0.95f), D2D1::ColorF(0xFFFFFF, 0.08f));
        if (m_busy || m_finished || !m_statusLine.empty()) {
            float barW = (W - 72) * std::clamp(m_progress, 0.0f, 1.0f);
            FillRounded({36, 400, W - 36, 410}, 5, D2D1::ColorF(0x222E42));
            if (barW > 4) FillRounded({36, 400, 36 + barW, 410}, 5, D2D1::ColorF(m_finished ? 0x34C759 : 0x0A84FF));
            DrawTextBlock(m_statusLine, {36, 412, W - 36, 436}, 12.0f, D2D1::ColorF(0xE4ECF8));
        } else {
            DrawTextBlock(t.notePreserve, {34, 395, W - 34, 437}, 11.2f, D2D1::ColorF(0x9FB0CA));
        }

        // Bottom Action Buttons
        if (m_installed) {
            drawPill(20, t.btnSyncUpdate, W - 336, 450, W - 172, 488, false, true, !m_busy);
            drawPill(21, t.btnInstallFull, W - 162, 450, W - 20, 488, false, false, !m_busy);
            drawPill(22, t.btnUninstall, 20, 450, 184, 488, false, false, !m_busy);
        } else {
            drawPill(21, t.btnInstallFull, W - 210, 450, W - 20, 488, false, true, !m_busy);
            drawPill(23, t.btnClose, 20, 450, 120, 488, false, false, !m_busy);
        }

        if (m_rt->EndDraw() == D2DERR_RECREATE_TARGET) {
            m_rt->Release();
            m_rt = nullptr;
        }
    }

    int HitTest(float x, float y) const {
        for (auto const& h : m_hits) {
            if (h.enabled && x >= h.rect.left && x <= h.rect.right && y >= h.rect.top && y <= h.rect.bottom)
                return h.id;
        }
        return 0;
    }

    void OnClick(int id) {
        switch (id) {
        case 1:
            m_lang = Lang::Zh;
            SetWindowTextW(m_hwnd, Text().windowTitle);
            ApplyLanguageAndPreset(m_lang, false);
            InvalidateRect(m_hwnd, nullptr, FALSE);
            break;
        case 2:
            m_lang = Lang::En;
            SetWindowTextW(m_hwnd, Text().windowTitle);
            ApplyLanguageAndPreset(m_lang, false);
            InvalidateRect(m_hwnd, nullptr, FALSE);
            break;
        case 3:
            PickPackageDialog();
            break;
        case 10:
            m_optCurated = !m_optCurated;
            InvalidateRect(m_hwnd, nullptr, FALSE);
            break;
        case 11:
            m_optAutostart = !m_optAutostart;
            InvalidateRect(m_hwnd, nullptr, FALSE);
            break;
        case 12:
            m_optShortcuts = !m_optShortcuts;
            InvalidateRect(m_hwnd, nullptr, FALSE);
            break;
        case 20: // Sync Update In-Place
        case 21: // Install Full Experience
            StartWorker(false);
            break;
        case 22: // Uninstall
            StartWorker(true);
            break;
        case 23:
            PostQuitMessage(0);
            break;
        }
    }

    static LRESULT CALLBACK StaticProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
        auto* self = reinterpret_cast<SetupWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        if (msg == WM_NCCREATE) {
            self = static_cast<SetupWindow*>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams);
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        }
        return self ? self->Proc(hwnd, msg, wp, lp) : DefWindowProcW(hwnd, msg, wp, lp);
    }

    LRESULT Proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
        switch (msg) {
        case WM_PAINT: {
            PAINTSTRUCT ps{};
            BeginPaint(hwnd, &ps);
            Render();
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_ERASEBKGND:
            return 1;
        case WM_MOUSEMOVE: {
            float x = GET_X_LPARAM(lp) / m_scale;
            float y = GET_Y_LPARAM(lp) / m_scale;
            int hit = HitTest(x, y);
            if (hit != m_hoverId) {
                m_hoverId = hit;
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        }
        case WM_LBUTTONUP: {
            float x = GET_X_LPARAM(lp) / m_scale;
            float y = GET_Y_LPARAM(lp) / m_scale;
            int hit = HitTest(x, y);
            if (hit) OnClick(hit);
            return 0;
        }
        case WM_SETUP_PROGRESS:
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        case WM_SETUP_DONE:
            m_busy = false;
            m_finished = (wp != 0);
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        case WM_CLOSE:
            if (!m_busy) DestroyWindow(hwnd);
            return 0;
        case WM_DESTROY:
            PostQuitMessage(0);
            return 0;
        }
        return DefWindowProcW(hwnd, msg, wp, lp);
    }
};

}  // namespace

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);

    int argc = 0;
    wchar_t** argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    bool updateMode = false;
    bool silent = false;
    Lang initialLang = (PRIMARYLANGID(GetUserDefaultUILanguage()) == LANG_CHINESE) ? Lang::Zh : Lang::En;
    std::wstring pkg;

    for (int i = 1; i < argc; ++i) {
        if (_wcsicmp(argv[i], L"--update") == 0) updateMode = true;
        else if (_wcsicmp(argv[i], L"--silent") == 0) silent = true;
        else if (_wcsicmp(argv[i], L"--lang") == 0 && i + 1 < argc) {
            ++i;
            initialLang = (_wcsnicmp(argv[i], L"zh", 2) == 0) ? Lang::Zh : Lang::En;
        } else if (_wcsicmp(argv[i], L"--package") == 0 && i + 1 < argc) {
            pkg = argv[++i];
        } else if (argv[i][0] != L'-' && FileExists(argv[i])) {
            pkg = argv[i];
        }
    }
    LocalFree(argv);

    SetupWindow app(instance, updateMode, pkg, silent, initialLang);
    int code = app.Run();
    CoUninitialize();
    return code;
}
