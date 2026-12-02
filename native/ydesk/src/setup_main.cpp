// Your Desk (YDesk) Native Windows Setup Wizard (ydesk-setup.exe / YDesk-Setup-v1.0.1.exe)
// Classic multi-page Windows Installer wizard using native Win32 ComCtl32 v6 controls:
//   Page 0: Welcome, language selector & operation mode (Install / Sync Update / Uninstall)
//   Page 1: Modular 3-component selection (Core, Curated PowerToys, System Injection)
//   Page 2: Download folder picker & Windows Defender dual-path exclusion assistant
//   Page 3: Additional tasks & Ready to Install summary
//   Page 4: Live download, SHA-256 verification & extraction with native Windows progress bar
//   Page 5: Completion & launch option
// Supports unattended / AI Agent CLI flags:
//   --silent, --dry-run [file], --lang zh-CN|en-US, --download-dir <path>, --no-powertoys,
//   --no-inject, --no-curated, --no-autostart, --no-shortcuts, --update, --uninstall,
//   --package <zip>, --repo <owner/repo>.
#include <windows.h>
#include <commctrl.h>
#include <commdlg.h>
#include <dwmapi.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <tlhelp32.h>
#include <urlmon.h>
#include <wingdi.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <functional>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace fs = std::filesystem;

namespace {

constexpr wchar_t kVersion[] = L"1.0.1";
constexpr wchar_t kDefaultRepo[] = L"jclllycf/YDesk";
constexpr UINT WM_SETUP_PROGRESS = WM_APP + 101;
constexpr UINT WM_SETUP_DONE = WM_APP + 102;
constexpr UINT_PTR kToastTimerId = 101;

enum class Lang { Zh, En };
enum class ActionMode { InstallOrModify, SyncUpdate, Uninstall };

enum ControlId : int {
    ID_BTN_BACK = 1001,
    ID_BTN_NEXT = 1002,
    ID_BTN_CANCEL = 1003,

    // Page 0: Welcome
    ID_W_TITLE = 1101,
    ID_W_DESC = 1102,
    ID_W_LANG_LBL = 1103,
    ID_W_LANG_COMBO = 1104,
    ID_W_MODE_GRP = 1105,
    ID_W_RADIO_UPDATE = 1106,
    ID_W_RADIO_INSTALL = 1107,
    ID_W_RADIO_UNINSTALL = 1108,
    ID_W_HINT = 1109,

    // Page 1: Components
    ID_C_INTRO = 1201,
    ID_C_CHK_CORE = 1202,
    ID_C_DESC_CORE = 1203,
    ID_C_CHK_PT = 1204,
    ID_C_DESC_PT = 1205,
    ID_C_PT_WARN = 1206,
    ID_C_CHK_INJ = 1207,
    ID_C_DESC_INJ = 1208,
    ID_C_SIZE_SUMMARY = 1209,

    // Page 2: Download Folder & Defender Exclusions
    ID_D_DL_LBL = 1301,
    ID_D_DL_EDIT = 1302,
    ID_D_BTN_BROWSE = 1303,
    ID_D_BTN_ZIP = 1304,
    ID_D_INST_LBL = 1305,
    ID_D_INST_EDIT = 1306,
    ID_D_DEF_GRP = 1307,
    ID_D_DEF_TEXT = 1308,
    ID_D_BTN_DEFENDER = 1309,
    ID_D_BTN_COPY_DL = 1310,
    ID_D_BTN_COPY_INST = 1311,
    ID_D_STATUS = 1312,

    // Page 3: Additional Tasks & Ready
    ID_R_CHK_CURATED = 1401,
    ID_R_CHK_AUTOSTART = 1402,
    ID_R_CHK_SHORTCUTS = 1403,
    ID_R_SUM_LBL = 1404,
    ID_R_SUM_EDIT = 1405,

    // Page 4: Progress
    ID_P_STATUS = 1501,
    ID_P_BAR = 1502,
    ID_P_LOG = 1503,

    // Page 5: Finish
    ID_F_TITLE = 1601,
    ID_F_DESC = 1602,
    ID_F_CHK_LAUNCH = 1603,
};

struct Strings {
    wchar_t const* windowTitle;
    wchar_t const* footerBrand;
    wchar_t const* btnBack;
    wchar_t const* btnNext;
    wchar_t const* btnInstall;
    wchar_t const* btnUpdate;
    wchar_t const* btnUninstall;
    wchar_t const* btnFinish;
    wchar_t const* btnCancel;

    // Page 0
    wchar_t const* welcomeTitle;
    wchar_t const* welcomeFresh;
    wchar_t const* welcomeInstalled;
    wchar_t const* langLabel;
    wchar_t const* modeGroup;
    wchar_t const* radioUpdate;
    wchar_t const* radioInstall;
    wchar_t const* radioUninstall;
    wchar_t const* welcomeHint;

    // Page 1
    wchar_t const* compHeader;
    wchar_t const* compSub;
    wchar_t const* compIntro;
    wchar_t const* compCoreTitle;
    wchar_t const* compCoreDesc;
    wchar_t const* compPtTitle;
    wchar_t const* compPtDesc;
    wchar_t const* compPtWarn;
    wchar_t const* compInjTitle;
    wchar_t const* compInjDesc;
    wchar_t const* compSizePrefix;

    // Page 2
    wchar_t const* dlHeader;
    wchar_t const* dlSub;
    wchar_t const* dlFolderLbl;
    wchar_t const* btnBrowse;
    wchar_t const* btnLocalZip;
    wchar_t const* instFolderLbl;
    wchar_t const* defGroup;
    wchar_t const* defText;
    wchar_t const* btnOpenDefender;
    wchar_t const* btnCopyDl;
    wchar_t const* btnCopyInst;
    wchar_t const* copiedDlToast;
    wchar_t const* copiedInstToast;
    wchar_t const* srcLocalReady;
    wchar_t const* srcOnlineReady;
    wchar_t const* srcExplicitZip;

    // Page 3
    wchar_t const* readyHeader;
    wchar_t const* readySub;
    wchar_t const* readySubUninstall;
    wchar_t const* optCurated;
    wchar_t const* optAutostart;
    wchar_t const* optShortcuts;
    wchar_t const* summaryLbl;
    wchar_t const* uninstallWarning;

    // Page 4
    wchar_t const* progHeader;
    wchar_t const* progSub;
    wchar_t const* progHeaderUninstall;
    wchar_t const* progSubUninstall;

    // Page 5
    wchar_t const* finishTitleOk;
    wchar_t const* finishTitleUpdate;
    wchar_t const* finishTitleUninstall;
    wchar_t const* finishTitleFail;
    wchar_t const* finishDescOk;
    wchar_t const* finishDescUpdate;
    wchar_t const* finishDescUninstall;
    wchar_t const* chkLaunchNow;

    // Worker messages
    wchar_t const* stepQuery;
    wchar_t const* stepDownload;
    wchar_t const* stepVerify;
    wchar_t const* stepVerifiedOk;
    wchar_t const* stepStop;
    wchar_t const* stepExtract;
    wchar_t const* stepConfig;
    wchar_t const* stepAcl;
    wchar_t const* stepDone;
    wchar_t const* errNoRelease;
    wchar_t const* errDownload;
    wchar_t const* errVerify;
    wchar_t const* errExtract;
    wchar_t const* errCancel;
    wchar_t const* errNoPkg;
    wchar_t const* confirmCancelTitle;
    wchar_t const* confirmCancelMsg;
};

constexpr Strings kZh{
    L"Your Desk (YDesk) 安装程序 v1.0.1",
    L"Your Desk (YDesk) v1.0.1",
    L"< 上一步(&B)",
    L"下一步(&N) >",
    L"安装(&I)",
    L"开始更新(&U)",
    L"开始卸载(&U)",
    L"完成(&F)",
    L"取消",

    L"欢迎使用 Your Desk (YDesk) 安装向导",
    L"本向导将在您的 Windows 11 电脑上安装 Your Desk (YDesk) v1.0.1。\r\n\r\n"
    L"Your Desk 仅安装于当前用户空间，无需管理员权限、不替换系统资源管理器，所有改动均支持随时一键还原。",
    L"检测到您的电脑已安装 Your Desk (YDesk)。\r\n\r\n"
    L"您可以直接原地同步更新（100% 保留程序坞固定项、应用收纳与个人设置），也可以增删组件或完整卸载。",
    L"安装界面与软件语言 (Language)：",
    L"请选择要执行的操作",
    L"原地同步更新（推荐 — 仅更新程序，保留全部个人布局与设置）",
    L"安装或变更组件（重新勾选三大功能模块并下载部署）",
    L"卸载 Your Desk 并恢复 Windows 原生任务栏与桌面",
    L"单击“下一步”继续，或单击“取消”退出安装向导。",

    L"选择组件",
    L"请选择要下载并安装的 Your Desk 功能组件（默认推荐全选）。",
    L"勾选您想要安装的组件，取消勾选不需要的可选组件，然后单击“下一步”。",
    L"核心美化与桌面接管（必选 · 约 10.2 MB）",
    L"悬浮光学液态玻璃 Dock、全屏 Apps 启动台、状态栏、开始菜单、原生系统面板玻璃化与设置中心。",
    L"精选 PowerToys 效率工具集（可选 · 推荐 · 约 486.9 MB）",
    L"FancyZones、Peek、取色器、命令面板、文本提取、高级粘贴等（已有原版可取消勾选）。",
    L"提示：检测到本机已安装 Microsoft PowerToys，如想保留原版建议取消勾选以节省空间并避免热键冲突。",
    L"系统注入与交互增强组件（可选 · 推荐 · 约 6.7 MB）",
    L"资源管理器显示文件夹大小、现代文件夹选择器、资源重定向、浏览器滚轮切标签与经典右键菜单。",
    L"已选组件预计下载大小：",

    L"下载位置与安全排除项",
    L"选择安装包保存目录，并建议先将下载目录与安装目录加入 Windows 安全中心排除项。",
    L"下载 / 离线包目录（可自由选择任意盘符文件夹）：",
    L"浏览(&R)...",
    L"本地 .zip...",
    L"程序默认安装目录（当前用户，不可修改）：",
    L"Windows Defender 排除项指引（推荐下载前完成）",
    L"因涉及系统面板玻璃挂载与可选注入，Windows Defender 可能在下载或解压时误报隔离。\r\n"
    L"请点击下方按钮打开安全中心，将上述「下载目录」与「安装目录」依次加入文件夹排除项：",
    L"打开安全中心排除项",
    L"复制下载目录路径",
    L"复制安装目录路径",
    L"已复制下载目录路径到剪贴板，可直接粘贴至安全中心！",
    L"已复制安装目录路径到剪贴板，可直接粘贴至安全中心！",
    L"状态：已检测到本地离线包，将直接离线校验并部署。",
    L"状态：将从 GitHub Releases 自动下载所选组件并校验 SHA-256。",
    L"状态：已指定本地离线包 — ",

    L"选择附加任务与准备安装",
    L"请确认附加选项与安装摘要，然后单击按钮开始执行。",
    L"请确认以下卸载信息，单击“开始卸载”恢复 Windows 原生桌面。",
    L"首次安装应用推荐默认体验配置（原地更新时自动保留现有个人设置）",
    L"开机自动启动 Your Desk (YDesk)（当前用户 HKCU Run）",
    L"在桌面和开始菜单创建快捷方式（Ydesk Settings / 恢复原生桌面）",
    L"安装摘要：",
    L"卸载将停止正在运行的 Your Desk 进程，立即恢复 Windows 原生任务栏与桌面图标，并移除开机自启与快捷方式。\r\n\r\n"
    L"您的个人配置文件与日志将安全保留在 %LOCALAPPDATA%\\YDesk，以便日后重装时恢复。",

    L"正在安装",
    L"正在下载、校验并部署 Your Desk (YDesk)，请稍候…",
    L"正在卸载",
    L"正在停止 Your Desk 并恢复 Windows 原生桌面，请稍候…",

    L"Your Desk (YDesk) 安装完成",
    L"Your Desk (YDesk) 同步更新完成",
    L"Your Desk (YDesk) 已完成卸载",
    L"安装向导未能完成",
    L"Your Desk (YDesk) 已成功安装到您的电脑上，所选组件均已通过 SHA-256 校验并配置就绪。\r\n\r\n"
    L"随时可按 Ctrl+Alt+Shift+Q 或右键 Dock 退出并还原 Windows 原生任务栏。",
    L"Your Desk (YDesk) 已完成原地同步更新，您的全部个人布局、固定项与设置均已完整保留。",
    L"Your Desk 已卸载，Windows 原生任务栏与桌面已恢复。\r\n个人配置保留在 %LOCALAPPDATA%\\YDesk。",
    L"立即启动 Your Desk (YDesk)",

    L"正在连接 GitHub Releases 获取最新版本与校验清单…",
    L"正在下载：",
    L"正在校验 SHA-256：",
    L"SHA-256 校验通过：",
    L"正在平滑停止运行中的 YDesk 与后台模块宿主…",
    L"正在解压部署：",
    L"正在同步语言偏好、组件配置与默认布局…",
    L"正在配置 Windows 外壳与输入法宿主（AppContainer）只读权限…",
    L"全部步骤已完成。",
    L"无法连接 GitHub Releases 或未找到发布清单。请检查网络连接，或手动下载离线包到下载目录。",
    L"下载失败（可能因网络中断或被 Windows Defender 拦截）。请确认已将下载目录加入排除项后重试。",
    L"SHA-256 校验未通过！已自动删除异常文件并中止安装。",
    L"解压安装包失败，请检查磁盘空间或确认安装目录已加入 Windows Defender 排除项。",
    L"用户已取消操作。",
    L"未找到可用的离线包，且未能在线获取所选组件。",
    L"退出安装向导",
    L"安装尚未完成。如果现在退出，Your Desk 将不会被安装或更新。\r\n\r\n确定要退出安装程序吗？"
};

constexpr Strings kEn{
    L"Your Desk (YDesk) Setup v1.0.1",
    L"Your Desk (YDesk) v1.0.1",
    L"< &Back",
    L"&Next >",
    L"&Install",
    L"&Update",
    L"&Uninstall",
    L"&Finish",
    L"Cancel",

    L"Welcome to the Your Desk Setup Wizard",
    L"This wizard will install Your Desk (YDesk) v1.0.1 on your Windows 11 PC.\r\n\r\n"
    L"Your Desk installs per-user with no administrator rights required, never replaces Explorer, and is 100% reversible.",
    L"An existing Your Desk (YDesk) installation was detected.\r\n\r\n"
    L"You can update in place (preserving 100% of your Dock pins, Apps layout & settings), modify components, or uninstall.",
    L"Setup & Application Language:",
    L"Choose an action",
    L"Sync Update In-Place (Recommended — keeps all settings)",
    L"Install or Modify Components (Choose from 3 modules)",
    L"Uninstall Your Desk and restore Windows taskbar",
    L"Click Next to continue, or Cancel to exit Setup.",

    L"Select Components",
    L"Choose which Your Desk components to download and install (all 3 recommended).",
    L"Check the components you want to install and clear any optional ones you do not need.",
    L"Core && Glass Beautification (Required · ~10.2 MB)",
    L"Floating optical-glass Dock, fullscreen Apps, status bar, Start menu, Windows panel glass & Settings.",
    L"Curated PowerToys Suite (Optional · Recommended · ~486.9 MB)",
    L"FancyZones, Peek, Color Picker, Command Palette, Text Extractor & more (skip if PowerToys is installed).",
    L"Notice: Standalone Microsoft PowerToys was detected. Uncheck to save ~486 MB and avoid hotkey conflicts.",
    L"System Injection && Shell Enhancements (Optional · Recommended · ~6.7 MB)",
    L"Explorer folder sizes, modern folder picker, resource redirect, browser tab wheel & classic context menu.",
    L"Estimated download size: ",

    L"Download Location & Security Exclusions",
    L"Choose where to save component packages and exclude both paths in Windows Security first.",
    L"Download / Offline Cache Folder (pick any folder on any drive):",
    L"&Browse...",
    L"Local .zip...",
    L"Default Installation Directory (current user, no admin required):",
    L"Windows Defender Exclusion Guide (Recommended Before Download)",
    L"Because YDesk uses native panel glass adapters and optional Explorer injection, Defender may flag files.\r\n"
    L"Click below to open Windows Security and add BOTH folders above as Folder Exclusions:",
    L"Open Defender Exclusions",
    L"Copy Download Path",
    L"Copy Install Path",
    L"Copied download folder path to clipboard!",
    L"Copied install folder path to clipboard!",
    L"Status: Local offline archives detected — ready for verified offline install.",
    L"Status: Selected components will be downloaded from GitHub Releases & verified via SHA-256.",
    L"Status: Selected local archive — ",

    L"Additional Tasks & Ready to Install",
    L"Review your choices and click the button below to begin.",
    L"Review uninstall details below, then click Uninstall to restore Windows.",
    L"Apply curated experience defaults on fresh install (updates always preserve user settings)",
    L"Start Your Desk (YDesk) automatically when I sign in to Windows",
    L"Create Desktop && Start Menu shortcuts (Ydesk Settings / Restore Windows)",
    L"Summary:",
    L"Uninstalling will stop running Your Desk processes, immediately restore the native Windows taskbar and desktop icons, and remove autostart entries and shortcuts.\r\n\r\n"
    L"Your personal preferences and logs remain safely in %LOCALAPPDATA%\\YDesk.",

    L"Installing",
    L"Please wait while Setup downloads, verifies, and installs Your Desk (YDesk)…",
    L"Uninstalling",
    L"Please wait while Setup stops Your Desk and restores Windows…",

    L"Completing the Your Desk Setup Wizard",
    L"Your Desk In-Place Update Complete",
    L"Your Desk Uninstalled",
    L"Setup Did Not Complete",
    L"Your Desk (YDesk) has been installed and all downloaded archives passed SHA-256 verification.\r\n\r\n"
    L"You can exit anytime with Ctrl+Alt+Shift+Q or the Dock menu to restore the native taskbar.",
    L"Your Desk (YDesk) has been updated in place. All your pins, collections, and preferences were preserved.",
    L"Your Desk has been uninstalled and the native Windows taskbar is restored.\r\nYour data remains in %LOCALAPPDATA%\\YDesk.",
    L"Launch Your Desk (YDesk) now",

    L"Querying GitHub Releases for latest version & checksums…",
    L"Downloading: ",
    L"Verifying SHA-256: ",
    L"SHA-256 verified: ",
    L"Gracefully stopping running YDesk and module hosts…",
    L"Extracting: ",
    L"Applying language, component defaults & curated layout…",
    L"Configuring read-only AppContainer ACLs for Windows shell & input hosts…",
    L"All steps completed successfully.",
    L"Could not reach GitHub Releases or release manifest. Check network or place local .zip files in the folder.",
    L"Download failed (network interrupted or blocked by Windows Defender). Add the download folder to Exclusions and retry.",
    L"SHA-256 checksum mismatch! The file was removed and installation aborted.",
    L"Archive extraction failed. Check disk space or confirm the install directory is excluded in Windows Defender.",
    L"Operation cancelled by user.",
    L"No matching local archive found and online download could not complete.",
    L"Exit Setup",
    L"Setup is not complete. If you exit now, Your Desk will not be installed or updated.\r\n\r\nAre you sure you want to exit?"
};

std::wstring KnownFolder(REFKNOWNFOLDERID id) {
    PWSTR p = nullptr;
    std::wstring res;
    if (SUCCEEDED(SHGetKnownFolderPath(id, 0, nullptr, &p)) && p) res = p;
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

std::string LowerAscii(std::string s) {
    for (auto& c : s) c = static_cast<char>(tolower(static_cast<unsigned char>(c)));
    return s;
}

std::wstring LowerWide(std::wstring s) {
    for (auto& c : s) c = static_cast<wchar_t>(towlower(c));
    return s;
}

std::wstring PsQuote(std::wstring s) {
    for (size_t at = 0; (at = s.find(L'\'', at)) != std::wstring::npos; at += 2) s.insert(at, 1, L'\'');
    return L"'" + s + L"'";
}

std::wstring JsonEscape(std::wstring const& s) {
    std::wstring out;
    for (wchar_t c : s) {
        if (c == L'\\' || c == L'"') { out += L'\\'; out += c; }
        else if (c == L'\n') out += L"\\n";
        else out += c;
    }
    return out;
}

std::string ReadSmallFile(std::wstring const& path, size_t maxBytes = 4u << 20) {
    std::string out;
    HANDLE f = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f == INVALID_HANDLE_VALUE) return out;
    LARGE_INTEGER sz{};
    if (GetFileSizeEx(f, &sz) && sz.QuadPart > 0) {
        size_t cap = static_cast<size_t>(std::min<LONGLONG>(sz.QuadPart, static_cast<LONGLONG>(maxBytes)));
        out.resize(cap);
        DWORD got = 0;
        size_t at = 0;
        while (at < cap && ReadFile(f, out.data() + at, static_cast<DWORD>(std::min<size_t>(cap - at, 1u << 20)), &got, nullptr) && got)
            at += got;
        out.resize(at);
    }
    CloseHandle(f);
    return out;
}

std::string ComputeFileSha256(std::wstring const& path) {
    using OpenAlgFn = LONG(WINAPI*)(void**, LPCWSTR, LPCWSTR, ULONG);
    using GetPropFn = LONG(WINAPI*)(void*, LPCWSTR, PUCHAR, ULONG, PULONG, ULONG);
    using CreateHashFn = LONG(WINAPI*)(void*, void**, PUCHAR, ULONG, PUCHAR, ULONG, ULONG);
    using HashDataFn = LONG(WINAPI*)(void*, PUCHAR, ULONG, ULONG);
    using FinishHashFn = LONG(WINAPI*)(void*, PUCHAR, ULONG, ULONG);
    using DestroyHashFn = LONG(WINAPI*)(void*);
    using CloseAlgFn = LONG(WINAPI*)(void*, ULONG);

    static HMODULE bcrypt = LoadLibraryExW(L"bcrypt.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!bcrypt) return {};
    auto openAlg = reinterpret_cast<OpenAlgFn>(reinterpret_cast<void*>(GetProcAddress(bcrypt, "BCryptOpenAlgorithmProvider")));
    auto getProp = reinterpret_cast<GetPropFn>(reinterpret_cast<void*>(GetProcAddress(bcrypt, "BCryptGetProperty")));
    auto createHash = reinterpret_cast<CreateHashFn>(reinterpret_cast<void*>(GetProcAddress(bcrypt, "BCryptCreateHash")));
    auto hashData = reinterpret_cast<HashDataFn>(reinterpret_cast<void*>(GetProcAddress(bcrypt, "BCryptHashData")));
    auto finishHash = reinterpret_cast<FinishHashFn>(reinterpret_cast<void*>(GetProcAddress(bcrypt, "BCryptFinishHash")));
    auto destroyHash = reinterpret_cast<DestroyHashFn>(reinterpret_cast<void*>(GetProcAddress(bcrypt, "BCryptDestroyHash")));
    auto closeAlg = reinterpret_cast<CloseAlgFn>(reinterpret_cast<void*>(GetProcAddress(bcrypt, "BCryptCloseAlgorithmProvider")));
    if (!openAlg || !getProp || !createHash || !hashData || !finishHash || !destroyHash || !closeAlg) return {};

    HANDLE f = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
    if (f == INVALID_HANDLE_VALUE) return {};

    void* alg = nullptr;
    if (openAlg(&alg, L"SHA256", nullptr, 0) < 0) { CloseHandle(f); return {}; }

    DWORD objLen = 0, cbData = 0;
    if (getProp(alg, L"ObjectLength", reinterpret_cast<PUCHAR>(&objLen), sizeof(objLen), &cbData, 0) < 0 || objLen == 0) {
        closeAlg(alg, 0); CloseHandle(f); return {};
    }

    std::vector<unsigned char> hashObj(objLen);
    void* hash = nullptr;
    if (createHash(alg, &hash, hashObj.data(), objLen, nullptr, 0, 0) < 0) {
        closeAlg(alg, 0); CloseHandle(f); return {};
    }

    std::vector<unsigned char> buf(1u << 20);
    DWORD got = 0;
    bool ok = true;
    while (ReadFile(f, buf.data(), static_cast<DWORD>(buf.size()), &got, nullptr) && got > 0) {
        if (hashData(hash, buf.data(), got, 0) < 0) { ok = false; break; }
    }
    CloseHandle(f);

    unsigned char digest[32]{};
    if (ok && finishHash(hash, digest, sizeof(digest), 0) < 0) ok = false;
    destroyHash(hash);
    closeAlg(alg, 0);
    if (!ok) return {};

    static char const hex[] = "0123456789abcdef";
    std::string out;
    out.reserve(64);
    for (unsigned char b : digest) { out += hex[b >> 4]; out += hex[b & 15]; }
    return out;
}

std::map<std::string, std::string> ParseSha256Sums(std::string const& text) {
    std::map<std::string, std::string> map;
    for (size_t at = 0; at < text.size();) {
        size_t end = text.find('\n', at);
        if (end == std::string::npos) end = text.size();
        std::string line = text.substr(at, end - at);
        at = end + 1;
        if (line.size() >= 3 && static_cast<unsigned char>(line[0]) == 0xEF &&
            static_cast<unsigned char>(line[1]) == 0xBB && static_cast<unsigned char>(line[2]) == 0xBF) {
            line.erase(0, 3);
        }
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ' || line.back() == '\t')) line.pop_back();
        if (line.size() < 66) continue;
        std::string hash = LowerAscii(line.substr(0, 64));
        bool validHex = true;
        for (char c : hash) if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) { validHex = false; break; }
        if (!validHex) continue;
        size_t namePos = line.find_first_not_of(" \t*", 64);
        if (namePos == std::string::npos) continue;
        map[LowerAscii(line.substr(namePos))] = hash;
    }
    return map;
}

bool DetectStandalonePowerToys(std::wstring* outVersion = nullptr) {
    for (HKEY root : {HKEY_CURRENT_USER, HKEY_LOCAL_MACHINE}) {
        HKEY uninstall{};
        if (RegOpenKeyExW(root, L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall", 0, KEY_READ | KEY_WOW64_64KEY, &uninstall) != ERROR_SUCCESS)
            continue;
        bool found = false;
        for (DWORD i = 0; !found; ++i) {
            wchar_t name[256]{};
            DWORD len = ARRAYSIZE(name);
            if (RegEnumKeyExW(uninstall, i, name, &len, nullptr, nullptr, nullptr, nullptr) != ERROR_SUCCESS) break;
            HKEY entry{};
            if (RegOpenKeyExW(uninstall, name, 0, KEY_READ, &entry) != ERROR_SUCCESS) continue;
            wchar_t display[256]{}, where[1024]{}, ver[64]{};
            DWORD cbD = sizeof(display), cbW = sizeof(where), cbV = sizeof(ver);
            bool hasD = RegGetValueW(entry, nullptr, L"DisplayName", RRF_RT_REG_SZ, nullptr, display, &cbD) == ERROR_SUCCESS;
            bool hasW = RegGetValueW(entry, nullptr, L"InstallLocation", RRF_RT_REG_SZ, nullptr, where, &cbW) == ERROR_SUCCESS;
            RegGetValueW(entry, nullptr, L"DisplayVersion", RRF_RT_REG_SZ, nullptr, ver, &cbV);
            RegCloseKey(entry);
            if (hasD && hasW && std::wstring(display).rfind(L"PowerToys", 0) == 0) {
                std::wstring dir = where;
                if (!dir.empty() && dir.back() != L'\\') dir += L'\\';
                if (FileExists(dir + L"PowerToys.exe")) {
                    found = true;
                    if (outVersion) *outVersion = ver;
                }
            }
        }
        RegCloseKey(uninstall);
        if (found) return true;
    }
    return false;
}

class DownloadCallback final : public IBindStatusCallback {
public:
    using ProgressFn = std::function<void(ULONG current, ULONG total)>;
    DownloadCallback(ProgressFn fn, std::atomic<bool> const& cancel) : m_fn(std::move(fn)), m_cancel(cancel) {}
    STDMETHODIMP QueryInterface(REFIID riid, void** ppv) override {
        if (!ppv) return E_POINTER;
        if (riid == IID_IUnknown || riid == IID_IBindStatusCallback) { *ppv = static_cast<IBindStatusCallback*>(this); AddRef(); return S_OK; }
        *ppv = nullptr; return E_NOINTERFACE;
    }
    STDMETHODIMP_(ULONG) AddRef() override { return ++m_ref; }
    STDMETHODIMP_(ULONG) Release() override { ULONG r = --m_ref; if (r == 0) delete this; return r; }
    STDMETHODIMP OnStartBinding(DWORD, IBinding*) override { return S_OK; }
    STDMETHODIMP GetPriority(LONG*) override { return E_NOTIMPL; }
    STDMETHODIMP OnLowResource(DWORD) override { return S_OK; }
    STDMETHODIMP OnProgress(ULONG ulProgress, ULONG ulProgressMax, ULONG, LPCWSTR) override {
        if (m_cancel.load()) return E_ABORT;
        if (m_fn) m_fn(ulProgress, ulProgressMax);
        return S_OK;
    }
    STDMETHODIMP OnStopBinding(HRESULT, LPCWSTR) override { return S_OK; }
    STDMETHODIMP GetBindInfo(DWORD*, BINDINFO*) override { return E_NOTIMPL; }
    STDMETHODIMP OnDataAvailable(DWORD, DWORD, FORMATETC*, STGMEDIUM*) override { return S_OK; }
    STDMETHODIMP OnObjectAvailable(REFIID, IUnknown*) override { return S_OK; }
private:
    std::atomic<ULONG> m_ref{1};
    ProgressFn m_fn;
    std::atomic<bool> const& m_cancel;
};

bool DownloadUrlToFile(std::wstring const& url, std::wstring const& destFile, std::atomic<bool> const& cancel,
                       DownloadCallback::ProgressFn onProgress = nullptr) {
    using DownloadFn = HRESULT(WINAPI*)(IUnknown*, LPCWSTR, LPCWSTR, DWORD, IBindStatusCallback*);
    static HMODULE urlmon = LoadLibraryExW(L"urlmon.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    auto fn = urlmon ? reinterpret_cast<DownloadFn>(reinterpret_cast<void*>(GetProcAddress(urlmon, "URLDownloadToFileW"))) : nullptr;
    if (!fn) return false;
    std::wstring tmp = destFile + L".part";
    DeleteFileW(tmp.c_str());
    auto* cb = new DownloadCallback(std::move(onProgress), cancel);
    HRESULT hr = fn(nullptr, url.c_str(), tmp.c_str(), 0, cb);
    cb->Release();
    if (FAILED(hr) || cancel.load() || !FileExists(tmp)) {
        DeleteFileW(tmp.c_str());
        return false;
    }
    if (!MoveFileExW(tmp.c_str(), destFile.c_str(), MOVEFILE_REPLACE_EXISTING)) {
        DeleteFileW(tmp.c_str());
        return false;
    }
    return true;
}

std::string JsonStringAfter(std::string const& json, size_t from) {
    auto colon = json.find(':', from);
    if (colon == std::string::npos) return {};
    auto open = json.find('"', colon + 1);
    if (open == std::string::npos) return {};
    auto close = json.find('"', open + 1);
    if (close == std::string::npos) return {};
    return json.substr(open + 1, close - open - 1);
}

std::wstring SafeAssetFilename(std::wstring const& url) {
    auto slash = url.find_last_of(L'/');
    std::wstring name = slash == std::wstring::npos ? url : url.substr(slash + 1);
    if (name.empty()) return {};
    for (wchar_t ch : name) {
        if (!iswalnum(ch) && ch != L'.' && ch != L'-' && ch != L'_') return {};
    }
    return name;
}

struct DefaultKey { wchar_t const *section, *key, *value; };

constexpr DefaultKey kCoreDefaults[] = {
    {L"dock", L"fullscreen", L"shrink"},
    {L"dock", L"maximized", L"shrink"},
    {L"dock", L"middleclose", L"1"},
    {L"dock", L"middlekill", L"1"},
    {L"dock", L"volumewheel", L"1"},
    {L"glass", L"mode", L"0"},
    {L"glass", L"material", L"optical_liquid"},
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
    {L"skin", L"shellglasspreview", L"1"},
    {L"skin", L"trayglasspreview", L"1"},
    {L"skin", L"ptglass", L"0"},
    {L"skin", L"winalook", L"ydesk"},
    {L"statusbar", L"enabled", L"1"},
    {L"statusbar", L"reserve", L"1"},
    {L"statusbar", L"tray", L"1"},
    {L"statusbar", L"media", L"0"},
    {L"statusbar", L"cpu", L"1"},
    {L"start", L"own", L"1"},
    {L"desktop", L"cover", L"1"},
    {L"desktop", L"syncnew", L"1"},
    {L"desktop", L"files_on_desktop", L"0"},
    {L"desktop", L"apps_on_desktop", L"0"},
    {L"winkeys", L"space", L"1"},
    {L"winkeys", L"h", L"0"},
    {L"voice", L"nativeglass", L"1"},
    {L"input", L"adapt", L"glass"},
    {L"input", L"theme", L"light"},
    {L"apps", L"folder_material", L"clear"},
    {L"awake", L"mode", L"indefinite"},
    {L"awake", L"minutes", L"60"},
    {L"awake", L"display", L"1"},
    {L"windowarrange", L"enabled", L"1"},
    {L"productivity", L"enabled", L"0"},
};

constexpr DefaultKey kPowerToysDefaults[] = {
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
    {L"fancyzones", L"enabled", L"1"},
    {L"fancyzones", L"hotkey.0", L""},
};

constexpr DefaultKey kInjectDefaults[] = {
    {L"browser", L"tabwheel", L"1"},
    {L"browser", L"tabmiddleclose", L"1"},
    {L"classicmenu", L"enabled", L"1"},
    {L"folderpicker", L"enabled", L"1"},
    {L"filesizes", L"enabled", L"1"},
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

template <size_t N>
void SeedIniIfMissing(std::wstring const& ini, DefaultKey const (&items)[N]) {
    for (auto const& item : items) {
        wchar_t existing[64]{};
        GetPrivateProfileStringW(item.section, item.key, L"\x1", existing, 64, ini.c_str());
        if (existing[0] == L'\x1') WritePrivateProfileStringW(item.section, item.key, item.value, ini.c_str());
    }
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

bool ExtractArchive(std::wstring const& zipPath, std::wstring const& destDir) {
    std::wstring tarCmd = L"tar.exe -xf \"" + zipPath + L"\" -C \"" + destDir + L"\"";
    STARTUPINFOW si{sizeof(si)};
    si.dwFlags = STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    PROCESS_INFORMATION pi{};
    bool extracted = false;
    if (CreateProcessW(nullptr, tarCmd.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) {
        WaitForSingleObject(pi.hProcess, 600000);
        DWORD code = 1;
        GetExitCodeProcess(pi.hProcess, &code);
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
        extracted = (code == 0);
    }
    if (!extracted) {
        std::wstring psExtract = L"Expand-Archive -LiteralPath " + PsQuote(zipPath) + L" -DestinationPath " + PsQuote(destDir) + L" -Force";
        extracted = (RunHiddenPowerShell(psExtract) == 0);
    }
    return extracted;
}

void CopyTextToClipboard(HWND hwnd, std::wstring const& text) {
    if (!OpenClipboard(hwnd)) return;
    EmptyClipboard();
    size_t bytes = (text.size() + 1) * sizeof(wchar_t);
    if (HGLOBAL mem = GlobalAlloc(GMEM_MOVEABLE, bytes)) {
        if (void* ptr = GlobalLock(mem)) {
            memcpy(ptr, text.c_str(), bytes);
            GlobalUnlock(mem);
            SetClipboardData(CF_UNICODETEXT, mem);
        } else {
            GlobalFree(mem);
        }
    }
    CloseClipboard();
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
    DWORD selfPid = GetCurrentProcessId();
    auto isOwnedHelper = [&](DWORD pid, wchar_t const* exeFile) {
        if (pid == selfPid) return false;
        if (_wcsicmp(exeFile, L"ydesk-setup.exe") == 0 || _wcsicmp(exeFile, L"YDesk-Setup.exe") == 0) return false;
        if (_wcsnicmp(exeFile, L"YDesk-Setup-", 12) == 0) return false;
        HANDLE p = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
        if (!p) return false;
        wchar_t img[32768]{};
        DWORD len = 32768;
        bool inside = false;
        if (QueryFullProcessImageNameW(p, 0, img, &len)) {
            std::wstring path(img);
            inside = path.size() > installDir.size() &&
                     _wcsnicmp(path.c_str(), installDir.c_str(), installDir.size()) == 0;
        }
        CloseHandle(p);
        return inside;
    };

    for (int attempt = 0; attempt < 30; ++attempt) {
        bool anyRunning = false;
        HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
        if (snap != INVALID_HANDLE_VALUE) {
            PROCESSENTRY32W entry{sizeof(entry)};
            for (BOOL ok = Process32FirstW(snap, &entry); ok; ok = Process32NextW(snap, &entry)) {
                if (isOwnedHelper(entry.th32ProcessID, entry.szExeFile)) { anyRunning = true; break; }
            }
            CloseHandle(snap);
        }
        if (!anyRunning) break;
        Sleep(200);
    }
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap != INVALID_HANDLE_VALUE) {
        PROCESSENTRY32W entry{sizeof(entry)};
        for (BOOL ok = Process32FirstW(snap, &entry); ok; ok = Process32NextW(snap, &entry)) {
            if (!isOwnedHelper(entry.th32ProcessID, entry.szExeFile)) continue;
            HANDLE p = OpenProcess(PROCESS_TERMINATE | SYNCHRONIZE, FALSE, entry.th32ProcessID);
            if (p) {
                TerminateProcess(p, 0);
                WaitForSingleObject(p, 2000);
                CloseHandle(p);
            }
        }
        CloseHandle(snap);
    }
}

void PrepareInUseFilesForOverwrite(std::wstring const& dir) {
    if (!DirExists(dir)) return;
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
    for (auto const& sub : {L"ShellPanels", L"ShellGlass", L"Modules\\Inject"}) {
        fs::path subPath = fs::path(dir) / sub;
        if (!fs::exists(subPath, ec)) continue;
        for (auto const& entry : fs::recursive_directory_iterator(subPath, ec)) {
            if (!entry.is_regular_file(ec)) continue;
            std::wstring full = entry.path().wstring();
            HANDLE h = CreateFileW(full.c_str(), GENERIC_WRITE, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
            if (h == INVALID_HANDLE_VALUE) {
                std::wstring backup = full + L"." + std::to_wstring(GetTickCount64()) + L".old-update";
                MoveFileExW(full.c_str(), backup.c_str(), MOVEFILE_REPLACE_EXISTING);
            } else {
                CloseHandle(h);
            }
        }
    }
}

void LaunchInstalledYDesk() {
    std::wstring dest = InstallDir();
    std::wstring ydeskExe = dest + L"\\ydesk.exe";
    if (!FileExists(ydeskExe)) return;
    STARTUPINFOW si{sizeof(si)};
    PROCESS_INFORMATION pi{};
    std::wstring cmd = L"\"" + ydeskExe + L"\"";
    if (CreateProcessW(ydeskExe.c_str(), cmd.data(), nullptr, nullptr, FALSE, 0, nullptr, dest.c_str(), &si, &pi)) {
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
    }
}

struct SetupOptions {
    bool updateMode = false;
    bool uninstallMode = false;
    bool silent = false;
    bool dryRun = false;
    int previewPage = -1;
    Lang initialLang = Lang::Zh;
    bool langExplicit = false;
    bool optPowerToys = true;
    bool optInject = true;
    bool optCurated = true;
    bool optAutostart = true;
    bool optShortcuts = true;
    std::wstring explicitPkg;
    std::wstring downloadDir;
    std::wstring repo;
    std::wstring dryRunFile;
};

struct ReleaseAssets {
    std::wstring version;
    std::wstring sumsUrl;
    std::wstring coreUrl;
    std::wstring powerToysUrl;
    std::wstring injectUrl;
    std::wstring updateUrl;
    std::wstring fullUrl;
};

class NativeWizard {
public:
    NativeWizard(HINSTANCE instance, SetupOptions opts)
        : m_instance(instance), m_opts(std::move(opts)), m_lang(m_opts.initialLang),
          m_optPowerToys(m_opts.optPowerToys), m_optInject(m_opts.optInject),
          m_optCurated(m_opts.optCurated), m_optAutostart(m_opts.optAutostart),
          m_optShortcuts(m_opts.optShortcuts), m_explicitPkg(m_opts.explicitPkg),
          m_downloadDir(m_opts.downloadDir), m_repo(m_opts.repo) {
        DetectEnvironment();
    }

    ~NativeWizard() {
        if (m_fontBody) DeleteObject(m_fontBody);
        if (m_fontBold) DeleteObject(m_fontBold);
        if (m_fontHeader) DeleteObject(m_fontHeader);
        if (m_fontWelcome) DeleteObject(m_fontWelcome);
        if (m_fontMono) DeleteObject(m_fontMono);
        if (m_brushWhite) DeleteObject(m_brushWhite);
        if (m_brushFace) DeleteObject(m_brushFace);
        if (m_iconLarge) DestroyIcon(m_iconLarge);
        if (m_iconHeader) DestroyIcon(m_iconHeader);
    }

    int Run() {
        if (m_opts.dryRun) {
            PrintDryRunJson();
            return 0;
        }
        if (m_opts.silent) {
            ActionMode mode = m_opts.uninstallMode ? ActionMode::Uninstall
                            : (m_opts.updateMode ? ActionMode::SyncUpdate : ActionMode::InstallOrModify);
            bool ok = ExecuteWork(nullptr, mode);
            if (ok && mode != ActionMode::Uninstall) LaunchInstalledYDesk();
            return ok ? 0 : 1;
        }

        INITCOMMONCONTROLSEX icc{sizeof(icc), ICC_STANDARD_CLASSES | ICC_PROGRESS_CLASS | ICC_BAR_CLASSES};
        InitCommonControlsEx(&icc);

        WNDCLASSEXW wc{sizeof(wc)};
        wc.hInstance = m_instance;
        wc.lpfnWndProc = StaticProc;
        wc.lpszClassName = L"YDeskNativeSetupWizard";
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.hIcon = static_cast<HICON>(LoadImageW(m_instance, MAKEINTRESOURCEW(1), IMAGE_ICON, 32, 32, LR_DEFAULTCOLOR));
        wc.hIconSm = static_cast<HICON>(LoadImageW(m_instance, MAKEINTRESOURCEW(1), IMAGE_ICON, 16, 16, LR_DEFAULTCOLOR));
        wc.hbrBackground = GetSysColorBrush(COLOR_BTNFACE);
        RegisterClassExW(&wc);

        POINT pt{};
        GetCursorPos(&pt);
        HMONITOR mon = MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST);
        MONITORINFO mi{sizeof(mi)};
        GetMonitorInfoW(mon, &mi);
        UINT dpiX = 96, dpiY = 96;
        if (HMODULE shcore = LoadLibraryExW(L"shcore.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32)) {
            using GetDpiForMonitorFn = HRESULT(WINAPI*)(HMONITOR, int, UINT*, UINT*);
            if (auto fn = reinterpret_cast<GetDpiForMonitorFn>(reinterpret_cast<void*>(GetProcAddress(shcore, "GetDpiForMonitor"))))
                fn(mon, 0, &dpiX, &dpiY);
            FreeLibrary(shcore);
        }
        m_dpi = std::max<UINT>(96, dpiX);

        m_brushWhite = CreateSolidBrush(RGB(255, 255, 255));
        m_brushFace = CreateSolidBrush(GetSysColor(COLOR_BTNFACE));
        m_iconLarge = static_cast<HICON>(LoadImageW(m_instance, MAKEINTRESOURCEW(1), IMAGE_ICON, S(64), S(64), LR_DEFAULTCOLOR));
        m_iconHeader = static_cast<HICON>(LoadImageW(m_instance, MAKEINTRESOURCEW(1), IMAGE_ICON, S(36), S(36), LR_DEFAULTCOLOR));
        RecreateFonts();

        DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
        RECT wr{0, 0, S(kClientW), S(kClientH)};
        AdjustWindowRectExForDpi(&wr, style, FALSE, WS_EX_APPWINDOW, m_dpi);
        int w = wr.right - wr.left;
        int h = wr.bottom - wr.top;
        int x = mi.rcWork.left + std::max<int>(0, (mi.rcWork.right - mi.rcWork.left - w) / 2);
        int y = mi.rcWork.top + std::max<int>(0, (mi.rcWork.bottom - mi.rcWork.top - h) / 2);

        m_hwnd = CreateWindowExW(WS_EX_APPWINDOW | WS_EX_CONTROLPARENT, wc.lpszClassName, Text().windowTitle, style,
                                 x, y, w, h, nullptr, nullptr, m_instance, this);
        if (!m_hwnd) return 1;

        DWORD corner = 2; // DWMWCP_ROUND on Windows 11
        DwmSetWindowAttribute(m_hwnd, 33, &corner, sizeof(corner));

        CreateAllControls();
        RefreshLocalizedText();
        if (m_opts.previewPage >= 0 && m_opts.previewPage <= 5) {
            if (m_opts.previewPage == 4) {
                SendMessageW(m_progBar, PBM_SETPOS, 540, 0);
                SetWindowTextW(m_progStatus, (std::wstring(Text().stepDownload) + L"YDesk-PowerToys-v1.0.1.zip (262.4 / 486.9 MB)").c_str());
                SetWindowTextW(m_progLog, L"[1/4] Querying GitHub Releases v1.0.1...\r\n[2/4] SHA-256 verified: YDesk-Core-v1.0.1.zip\r\n[3/4] Downloading YDesk-PowerToys-v1.0.1.zip (54%)...");
            } else if (m_opts.previewPage == 5) {
                m_workSucceeded = true;
            }
            ShowPage(m_opts.previewPage);
        } else {
            ShowPage(0);
        }

        ShowWindow(m_hwnd, SW_SHOWNORMAL);
        UpdateWindow(m_hwnd);

        MSG msg{};
        while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
            if (!IsDialogMessageW(m_hwnd, &msg)) {
                TranslateMessage(&msg);
                DispatchMessageW(&msg);
            }
        }
        return 0;
    }

private:
    static constexpr int kClientW = 620;
    static constexpr int kClientH = 446;
    static constexpr int kSidebarW = 172;
    static constexpr int kHeaderH = 64;
    static constexpr int kFooterY = 394;

    HINSTANCE m_instance{};
    SetupOptions m_opts;
    HWND m_hwnd{};
    UINT m_dpi = 96;

    HFONT m_fontBody{};
    HFONT m_fontBold{};
    HFONT m_fontHeader{};
    HFONT m_fontWelcome{};
    HFONT m_fontMono{};
    HBRUSH m_brushWhite{};
    HBRUSH m_brushFace{};
    HICON m_iconLarge{};
    HICON m_iconHeader{};

    Lang m_lang = Lang::Zh;
    bool m_installed = false;
    bool m_hadPreferences = false;
    bool m_standalonePowerToys = false;
    ActionMode m_mode = ActionMode::InstallOrModify;

    bool m_optPowerToys = true;
    bool m_optInject = true;
    bool m_optCurated = true;
    bool m_optAutostart = true;
    bool m_optShortcuts = true;

    std::wstring m_explicitPkg;
    std::wstring m_downloadDir;
    std::wstring m_repo;
    std::wstring m_localCorePkg;
    std::wstring m_localPtPkg;
    std::wstring m_localInjectPkg;
    std::wstring m_localFullPkg;
    std::wstring m_localUpdatePkg;
    std::wstring m_stagedDir;

    int m_page = 0;
    bool m_busy = false;
    bool m_workSucceeded = false;
    std::atomic<bool> m_cancel{false};
    std::mutex m_uiMutex;
    int m_progressPermille = 0;
    std::wstring m_liveStatus;
    std::wstring m_liveLog;
    std::wstring m_lastError;
    ULONGLONG m_toastUntil = 0;
    std::wstring m_toastMsg;

    // Footer buttons
    HWND m_btnBack{}, m_btnNext{}, m_btnCancel{};
    // Page 0 controls
    HWND m_wTitle{}, m_wDesc{}, m_wLangLbl{}, m_wLangCombo{}, m_wModeGrp{}, m_wRadioUpdate{}, m_wRadioInstall{}, m_wRadioUninstall{}, m_wHint{};
    // Page 1 controls
    HWND m_cIntro{}, m_cChkCore{}, m_cDescCore{}, m_cChkPt{}, m_cDescPt{}, m_cPtWarn{}, m_cChkInj{}, m_cDescInj{}, m_cSizeSummary{};
    // Page 2 controls
    HWND m_dDlLbl{}, m_dDlEdit{}, m_dBtnBrowse{}, m_dBtnZip{}, m_dInstLbl{}, m_dInstEdit{};
    HWND m_dDefGrp{}, m_dDefText{}, m_dBtnDefender{}, m_dBtnCopyDl{}, m_dBtnCopyInst{}, m_dStatus{};
    // Page 3 controls
    HWND m_rChkCurated{}, m_rChkAutostart{}, m_rChkShortcuts{}, m_rSumLbl{}, m_rSumEdit{};
    // Page 4 controls
    HWND m_progStatus{}, m_progBar{}, m_progLog{};
    // Page 5 controls
    HWND m_fTitle{}, m_fDesc{}, m_fChkLaunch{};

    std::vector<HWND> m_pageControls[6];

    int S(int dips) const { return MulDiv(dips, static_cast<int>(m_dpi), 96); }
    Strings const& Text() const { return m_lang == Lang::Zh ? kZh : kEn; }

    HFONT MakeFont(int pt, int weight, wchar_t const* face) const {
        return CreateFontW(-MulDiv(pt, static_cast<int>(m_dpi), 72), 0, 0, 0, weight, FALSE, FALSE, FALSE,
                           DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                           DEFAULT_PITCH | FF_DONTCARE, face);
    }

    void RecreateFonts() {
        if (m_fontBody) DeleteObject(m_fontBody);
        if (m_fontBold) DeleteObject(m_fontBold);
        if (m_fontHeader) DeleteObject(m_fontHeader);
        if (m_fontWelcome) DeleteObject(m_fontWelcome);
        if (m_fontMono) DeleteObject(m_fontMono);
        wchar_t const* uiFont = (m_lang == Lang::Zh) ? L"Microsoft YaHei UI" : L"Segoe UI";
        m_fontBody = MakeFont(9, FW_NORMAL, uiFont);
        m_fontBold = MakeFont(9, FW_SEMIBOLD, uiFont);
        m_fontHeader = MakeFont(11, FW_SEMIBOLD, uiFont);
        m_fontWelcome = MakeFont(15, FW_SEMIBOLD, uiFont);
        m_fontMono = MakeFont(9, FW_NORMAL, L"Consolas");
    }

    std::wstring ActiveRepo() const {
        if (!m_repo.empty()) return m_repo;
        wchar_t buf[128]{};
        GetPrivateProfileStringW(L"update", L"repo", L"", buf, ARRAYSIZE(buf), SettingsIniPath().c_str());
        return buf[0] ? std::wstring(buf) : std::wstring(kDefaultRepo);
    }

    void DetectEnvironment() {
        std::wstring ini = SettingsIniPath();
        m_hadPreferences = FileExists(ini);
        if (!m_opts.langExplicit && m_hadPreferences) {
            wchar_t langBuf[32]{};
            GetPrivateProfileStringW(L"ui", L"language", L"", langBuf, ARRAYSIZE(langBuf), ini.c_str());
            if (_wcsicmp(langBuf, L"en-US") == 0) m_lang = Lang::En;
            else if (_wcsicmp(langBuf, L"zh-CN") == 0) m_lang = Lang::Zh;
        }
        m_installed = FileExists(InstallDir() + L"\\ydesk.exe");
        m_standalonePowerToys = DetectStandalonePowerToys();

        if (m_opts.uninstallMode) m_mode = ActionMode::Uninstall;
        else if (m_opts.updateMode || m_installed) m_mode = ActionMode::SyncUpdate;
        else m_mode = ActionMode::InstallOrModify;

        if (m_downloadDir.empty()) {
            std::wstring selfDir = SelfDir();
            if (_wcsicmp(selfDir.c_str(), InstallDir().c_str()) == 0) {
                wchar_t temp[MAX_PATH]{};
                GetTempPathW(MAX_PATH, temp);
                m_downloadDir = std::wstring(temp) + L"YDesk-Downloads";
            } else {
                m_downloadDir = selfDir;
            }
        }
        while (m_downloadDir.size() > 3 && (m_downloadDir.back() == L'\\' || m_downloadDir.back() == L'/'))
            m_downloadDir.pop_back();

        ScanLocalArchives();
    }

    void ScanLocalArchives() {
        m_localCorePkg.clear();
        m_localPtPkg.clear();
        m_localInjectPkg.clear();
        m_localFullPkg.clear();
        m_localUpdatePkg.clear();
        m_stagedDir.clear();

        std::vector<std::wstring> searchDirs;
        if (!m_downloadDir.empty() && DirExists(m_downloadDir)) searchDirs.push_back(m_downloadDir);
        std::wstring selfDir = SelfDir();
        if (DirExists(selfDir) && _wcsicmp(selfDir.c_str(), m_downloadDir.c_str()) != 0) searchDirs.push_back(selfDir);

        std::error_code ec;
        for (auto const& d : searchDirs) {
            if (m_stagedDir.empty() && FileExists(d + L"\\payload\\ydesk.exe")) m_stagedDir = d + L"\\payload";
            for (auto const& entry : fs::directory_iterator(d, ec)) {
                if (!entry.is_regular_file(ec)) continue;
                if (LowerWide(entry.path().extension().wstring()) != L".zip") continue;
                std::wstring lower = LowerWide(entry.path().filename().wstring());
                if (lower.find(L"ydesk-core") != std::wstring::npos && m_localCorePkg.empty()) m_localCorePkg = entry.path().wstring();
                else if (lower.find(L"ydesk-powertoys") != std::wstring::npos && m_localPtPkg.empty()) m_localPtPkg = entry.path().wstring();
                else if (lower.find(L"ydesk-inject") != std::wstring::npos && m_localInjectPkg.empty()) m_localInjectPkg = entry.path().wstring();
                else if (lower.find(L"ydesk-full") != std::wstring::npos && m_localFullPkg.empty()) m_localFullPkg = entry.path().wstring();
                else if (lower.find(L"ydesk-update") != std::wstring::npos && m_localUpdatePkg.empty()) m_localUpdatePkg = entry.path().wstring();
            }
        }
    }

    bool HasAllLocalForSelection() const {
        if (!m_explicitPkg.empty() && FileExists(m_explicitPkg)) return true;
        if (m_mode == ActionMode::SyncUpdate) return !m_localUpdatePkg.empty();
        if (!m_localFullPkg.empty() || !m_stagedDir.empty()) return true;
        return !m_localCorePkg.empty() && (!m_optPowerToys || !m_localPtPkg.empty()) && (!m_optInject || !m_localInjectPkg.empty());
    }

    void PrintDryRunJson() const {
        std::wstring json = L"{\n";
        json += L"  \"version\": \"" + std::wstring(kVersion) + L"\",\n";
        json += L"  \"repo\": \"" + JsonEscape(ActiveRepo()) + L"\",\n";
        json += L"  \"language\": \"" + std::wstring(m_lang == Lang::Zh ? L"zh-CN" : L"en-US") + L"\",\n";
        json += L"  \"installed\": " + std::wstring(m_installed ? L"true" : L"false") + L",\n";
        json += L"  \"standalonePowerToysDetected\": " + std::wstring(m_standalonePowerToys ? L"true" : L"false") + L",\n";
        json += L"  \"installDir\": \"" + JsonEscape(InstallDir()) + L"\",\n";
        json += L"  \"downloadDir\": \"" + JsonEscape(m_downloadDir) + L"\",\n";
        json += L"  \"components\": { \"core\": true, \"powertoys\": " + std::wstring(m_optPowerToys ? L"true" : L"false") +
                L", \"inject\": " + std::wstring(m_optInject ? L"true" : L"false") + L" },\n";
        json += L"  \"localReady\": " + std::wstring(HasAllLocalForSelection() ? L"true" : L"false") + L"\n";
        json += L"}\n";
        int n = WideCharToMultiByte(CP_UTF8, 0, json.c_str(), -1, nullptr, 0, nullptr, nullptr);
        std::string utf8(n > 0 ? n - 1 : 0, '\0');
        if (n > 1) WideCharToMultiByte(CP_UTF8, 0, json.c_str(), -1, utf8.data(), n, nullptr, nullptr);
        if (!m_opts.dryRunFile.empty()) {
            HANDLE f = CreateFileW(m_opts.dryRunFile.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
            if (f != INVALID_HANDLE_VALUE) { DWORD w = 0; WriteFile(f, utf8.data(), static_cast<DWORD>(utf8.size()), &w, nullptr); CloseHandle(f); }
        } else if (HANDLE out = GetStdHandle(STD_OUTPUT_HANDLE); out && out != INVALID_HANDLE_VALUE) {
            DWORD w = 0;
            WriteFile(out, utf8.data(), static_cast<DWORD>(utf8.size()), &w, nullptr);
        }
    }

    HWND AddCtrl(int page, wchar_t const* cls, wchar_t const* text, DWORD style, DWORD exStyle,
                 int x, int y, int w, int h, int id, HFONT font = nullptr) {
        if (_wcsicmp(cls, L"STATIC") == 0) style |= SS_NOPREFIX;
        HWND c = CreateWindowExW(exStyle, cls, text, WS_CHILD | style, S(x), S(y), S(w), S(h),
                                 m_hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), m_instance, nullptr);
        SendMessageW(c, WM_SETFONT, reinterpret_cast<WPARAM>(font ? font : m_fontBody), TRUE);
        if (page >= 0 && page < 6) m_pageControls[page].push_back(c);
        return c;
    }

    void CreateAllControls() {
        // Footer buttons (always visible, styled per page)
        int btnY = kFooterY + 13;
        m_btnBack = AddCtrl(-1, L"BUTTON", L"", WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON, 0, kClientW - 310, btnY, 92, 26, ID_BTN_BACK);
        m_btnNext = AddCtrl(-1, L"BUTTON", L"", WS_VISIBLE | WS_TABSTOP | BS_DEFPUSHBUTTON, 0, kClientW - 210, btnY, 96, 26, ID_BTN_NEXT);
        m_btnCancel = AddCtrl(-1, L"BUTTON", L"", WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON, 0, kClientW - 104, btnY, 88, 26, ID_BTN_CANCEL);

        // ---- Page 0: Welcome (right of sidebar x=192..600) ----
        int rx = kSidebarW + 22;
        int rw = kClientW - rx - 20;
        m_wTitle = AddCtrl(0, L"STATIC", L"", SS_LEFT, 0, rx, 22, rw, 50, ID_W_TITLE, m_fontWelcome);
        m_wDesc = AddCtrl(0, L"STATIC", L"", SS_LEFT, 0, rx, 76, rw, 78, ID_W_DESC);
        m_wLangLbl = AddCtrl(0, L"STATIC", L"", SS_LEFT, 0, rx, 162, rw, 18, ID_W_LANG_LBL, m_fontBold);
        m_wLangCombo = AddCtrl(0, L"COMBOBOX", L"", WS_TABSTOP | CBS_DROPDOWNLIST | WS_VSCROLL, 0, rx, 184, 210, 120, ID_W_LANG_COMBO);
        SendMessageW(m_wLangCombo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"简体中文 (zh-CN)"));
        SendMessageW(m_wLangCombo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"English (en-US)"));
        SendMessageW(m_wLangCombo, CB_SETCURSEL, m_lang == Lang::Zh ? 0 : 1, 0);

        m_wModeGrp = AddCtrl(0, L"BUTTON", L"", BS_GROUPBOX, 0, rx, 222, rw, 108, ID_W_MODE_GRP);
        m_wRadioUpdate = AddCtrl(0, L"BUTTON", L"", WS_TABSTOP | WS_GROUP | BS_AUTORADIOBUTTON, 0, rx + 14, 244, rw - 24, 22, ID_W_RADIO_UPDATE);
        m_wRadioInstall = AddCtrl(0, L"BUTTON", L"", WS_TABSTOP | BS_AUTORADIOBUTTON, 0, rx + 14, 270, rw - 24, 22, ID_W_RADIO_INSTALL);
        m_wRadioUninstall = AddCtrl(0, L"BUTTON", L"", WS_TABSTOP | BS_AUTORADIOBUTTON, 0, rx + 14, 296, rw - 24, 22, ID_W_RADIO_UNINSTALL);
        SendMessageW(m_mode == ActionMode::Uninstall ? m_wRadioUninstall
                     : (m_mode == ActionMode::SyncUpdate ? m_wRadioUpdate : m_wRadioInstall), BM_SETCHECK, BST_CHECKED, 0);

        m_wHint = AddCtrl(0, L"STATIC", L"", SS_LEFT, 0, rx, 356, rw, 24, ID_W_HINT);

        // ---- Page 1: Select Components ----
        int ix = 26, iw = kClientW - 52;
        m_cIntro = AddCtrl(1, L"STATIC", L"", SS_LEFT, 0, ix, kHeaderH + 16, iw, 20, ID_C_INTRO);

        m_cChkCore = AddCtrl(1, L"BUTTON", L"", WS_TABSTOP | BS_AUTOCHECKBOX | WS_DISABLED, 0, ix + 4, kHeaderH + 46, iw - 8, 22, ID_C_CHK_CORE, m_fontBold);
        SendMessageW(m_cChkCore, BM_SETCHECK, BST_CHECKED, 0);
        m_cDescCore = AddCtrl(1, L"STATIC", L"", SS_LEFT, 0, ix + 24, kHeaderH + 68, iw - 28, 34, ID_C_DESC_CORE);

        m_cChkPt = AddCtrl(1, L"BUTTON", L"", WS_TABSTOP | BS_AUTOCHECKBOX, 0, ix + 4, kHeaderH + 110, iw - 8, 22, ID_C_CHK_PT, m_fontBold);
        SendMessageW(m_cChkPt, BM_SETCHECK, m_optPowerToys ? BST_CHECKED : BST_UNCHECKED, 0);
        m_cDescPt = AddCtrl(1, L"STATIC", L"", SS_LEFT, 0, ix + 24, kHeaderH + 132, iw - 28, 34, ID_C_DESC_PT);
        m_cPtWarn = AddCtrl(1, L"STATIC", L"", SS_LEFT, 0, ix + 24, kHeaderH + 166, iw - 28, 30, ID_C_PT_WARN, m_fontBold);

        int injY = m_standalonePowerToys ? (kHeaderH + 204) : (kHeaderH + 178);
        m_cChkInj = AddCtrl(1, L"BUTTON", L"", WS_TABSTOP | BS_AUTOCHECKBOX, 0, ix + 4, injY, iw - 8, 22, ID_C_CHK_INJ, m_fontBold);
        SendMessageW(m_cChkInj, BM_SETCHECK, m_optInject ? BST_CHECKED : BST_UNCHECKED, 0);
        m_cDescInj = AddCtrl(1, L"STATIC", L"", SS_LEFT, 0, ix + 24, injY + 22, iw - 28, 34, ID_C_DESC_INJ);

        m_cSizeSummary = AddCtrl(1, L"STATIC", L"", SS_LEFT, 0, ix, kFooterY - 30, iw, 20, ID_C_SIZE_SUMMARY, m_fontBold);

        // ---- Page 2: Download Folder & Defender Exclusions ----
        m_dDlLbl = AddCtrl(2, L"STATIC", L"", SS_LEFT, 0, ix, kHeaderH + 16, iw, 18, ID_D_DL_LBL, m_fontBold);
        m_dDlEdit = AddCtrl(2, L"EDIT", m_downloadDir.c_str(), WS_TABSTOP | ES_AUTOHSCROLL | ES_READONLY, WS_EX_CLIENTEDGE, ix, kHeaderH + 38, iw - 196, 24, ID_D_DL_EDIT, m_fontMono);
        m_dBtnBrowse = AddCtrl(2, L"BUTTON", L"", WS_TABSTOP | BS_PUSHBUTTON, 0, ix + iw - 188, kHeaderH + 37, 90, 26, ID_D_BTN_BROWSE);
        m_dBtnZip = AddCtrl(2, L"BUTTON", L"", WS_TABSTOP | BS_PUSHBUTTON, 0, ix + iw - 92, kHeaderH + 37, 92, 26, ID_D_BTN_ZIP);

        m_dInstLbl = AddCtrl(2, L"STATIC", L"", SS_LEFT, 0, ix, kHeaderH + 74, iw, 18, ID_D_INST_LBL, m_fontBold);
        m_dInstEdit = AddCtrl(2, L"EDIT", InstallDir().c_str(), WS_TABSTOP | ES_AUTOHSCROLL | ES_READONLY, WS_EX_CLIENTEDGE, ix, kHeaderH + 96, iw, 24, ID_D_INST_EDIT, m_fontMono);

        m_dDefGrp = AddCtrl(2, L"STATIC", L"", SS_LEFT, 0, ix + 14, kHeaderH + 144, iw - 28, 20, ID_D_DEF_GRP, m_fontBold);
        m_dDefText = AddCtrl(2, L"STATIC", L"", SS_LEFT, 0, ix + 14, kHeaderH + 168, iw - 28, 48, ID_D_DEF_TEXT);
        m_dBtnDefender = AddCtrl(2, L"BUTTON", L"", WS_TABSTOP | BS_PUSHBUTTON, 0, ix + 14, kHeaderH + 224, 178, 28, ID_D_BTN_DEFENDER);
        m_dBtnCopyDl = AddCtrl(2, L"BUTTON", L"", WS_TABSTOP | BS_PUSHBUTTON, 0, ix + 202, kHeaderH + 224, 144, 28, ID_D_BTN_COPY_DL);
        m_dBtnCopyInst = AddCtrl(2, L"BUTTON", L"", WS_TABSTOP | BS_PUSHBUTTON, 0, ix + 356, kHeaderH + 224, 144, 28, ID_D_BTN_COPY_INST);

        m_dStatus = AddCtrl(2, L"STATIC", L"", SS_LEFT, 0, ix, kFooterY - 30, iw, 20, ID_D_STATUS);

        // ---- Page 3: Additional Tasks & Ready ----
        m_rChkCurated = AddCtrl(3, L"BUTTON", L"", WS_TABSTOP | BS_AUTOCHECKBOX, 0, ix + 4, kHeaderH + 16, iw - 8, 22, ID_R_CHK_CURATED);
        m_rChkAutostart = AddCtrl(3, L"BUTTON", L"", WS_TABSTOP | BS_AUTOCHECKBOX, 0, ix + 4, kHeaderH + 42, iw - 8, 22, ID_R_CHK_AUTOSTART);
        m_rChkShortcuts = AddCtrl(3, L"BUTTON", L"", WS_TABSTOP | BS_AUTOCHECKBOX, 0, ix + 4, kHeaderH + 68, iw - 8, 22, ID_R_CHK_SHORTCUTS);
        SendMessageW(m_rChkCurated, BM_SETCHECK, m_optCurated ? BST_CHECKED : BST_UNCHECKED, 0);
        SendMessageW(m_rChkAutostart, BM_SETCHECK, m_optAutostart ? BST_CHECKED : BST_UNCHECKED, 0);
        SendMessageW(m_rChkShortcuts, BM_SETCHECK, m_optShortcuts ? BST_CHECKED : BST_UNCHECKED, 0);

        m_rSumLbl = AddCtrl(3, L"STATIC", L"", SS_LEFT, 0, ix, kHeaderH + 102, iw, 18, ID_R_SUM_LBL, m_fontBold);
        m_rSumEdit = AddCtrl(3, L"EDIT", L"", WS_TABSTOP | ES_MULTILINE | ES_READONLY | WS_VSCROLL, WS_EX_CLIENTEDGE,
                             ix, kHeaderH + 124, iw, 186, ID_R_SUM_EDIT);

        // ---- Page 4: Progress ----
        m_progStatus = AddCtrl(4, L"STATIC", L"", SS_LEFT | SS_PATHELLIPSIS, 0, ix, kHeaderH + 20, iw, 20, ID_P_STATUS);
        m_progBar = AddCtrl(4, PROGRESS_CLASSW, L"", PBS_SMOOTH, 0, ix, kHeaderH + 46, iw, 22, ID_P_BAR);
        SendMessageW(m_progBar, PBM_SETRANGE32, 0, 1000);
        m_progLog = AddCtrl(4, L"EDIT", L"", WS_TABSTOP | ES_MULTILINE | ES_READONLY | WS_VSCROLL | ES_AUTOVSCROLL,
                            WS_EX_CLIENTEDGE, ix, kHeaderH + 80, iw, 224, ID_P_LOG, m_fontMono);

        // ---- Page 5: Finish ----
        m_fTitle = AddCtrl(5, L"STATIC", L"", SS_LEFT, 0, rx, 24, rw, 52, ID_F_TITLE, m_fontWelcome);
        m_fDesc = AddCtrl(5, L"STATIC", L"", SS_LEFT, 0, rx, 84, rw, 150, ID_F_DESC);
        m_fChkLaunch = AddCtrl(5, L"BUTTON", L"", WS_TABSTOP | BS_AUTOCHECKBOX, 0, rx, 246, rw, 24, ID_F_CHK_LAUNCH, m_fontBold);
        SendMessageW(m_fChkLaunch, BM_SETCHECK, BST_CHECKED, 0);
    }

    void ApplyFontsToAll() {
        auto setF = [](HWND h, HFONT f) { if (h) SendMessageW(h, WM_SETFONT, reinterpret_cast<WPARAM>(f), TRUE); };
        setF(m_btnBack, m_fontBody); setF(m_btnNext, m_fontBody); setF(m_btnCancel, m_fontBody);
        for (int p = 0; p < 6; ++p)
            for (HWND c : m_pageControls[p]) setF(c, m_fontBody);
        setF(m_wTitle, m_fontWelcome);
        setF(m_wLangLbl, m_fontBold);
        setF(m_cChkCore, m_fontBold); setF(m_cChkPt, m_fontBold); setF(m_cPtWarn, m_fontBold); setF(m_cChkInj, m_fontBold); setF(m_cSizeSummary, m_fontBold);
        setF(m_dDlLbl, m_fontBold); setF(m_dDlEdit, m_fontMono); setF(m_dInstLbl, m_fontBold); setF(m_dInstEdit, m_fontMono); setF(m_dDefGrp, m_fontBold);
        setF(m_rSumLbl, m_fontBold);
        setF(m_progLog, m_fontMono);
        setF(m_fTitle, m_fontWelcome); setF(m_fChkLaunch, m_fontBold);
    }

    void RefreshLocalizedText() {
        auto const& t = Text();
        SetWindowTextW(m_hwnd, t.windowTitle);
        SetWindowTextW(m_btnBack, t.btnBack);
        SetWindowTextW(m_btnCancel, t.btnCancel);

        // Page 0
        SetWindowTextW(m_wTitle, t.welcomeTitle);
        SetWindowTextW(m_wDesc, m_installed ? t.welcomeInstalled : t.welcomeFresh);
        SetWindowTextW(m_wLangLbl, t.langLabel);
        SetWindowTextW(m_wModeGrp, t.modeGroup);
        SetWindowTextW(m_wRadioUpdate, t.radioUpdate);
        SetWindowTextW(m_wRadioInstall, t.radioInstall);
        SetWindowTextW(m_wRadioUninstall, t.radioUninstall);
        SetWindowTextW(m_wHint, t.welcomeHint);

        // Page 1
        SetWindowTextW(m_cIntro, t.compIntro);
        SetWindowTextW(m_cChkCore, t.compCoreTitle);
        SetWindowTextW(m_cDescCore, t.compCoreDesc);
        SetWindowTextW(m_cChkPt, t.compPtTitle);
        SetWindowTextW(m_cDescPt, t.compPtDesc);
        SetWindowTextW(m_cPtWarn, t.compPtWarn);
        SetWindowTextW(m_cChkInj, t.compInjTitle);
        SetWindowTextW(m_cDescInj, t.compInjDesc);
        UpdateComponentSizeLabel();

        // Page 2
        SetWindowTextW(m_dDlLbl, t.dlFolderLbl);
        SetWindowTextW(m_dDlEdit, m_downloadDir.c_str());
        SetWindowTextW(m_dBtnBrowse, t.btnBrowse);
        SetWindowTextW(m_dBtnZip, t.btnLocalZip);
        SetWindowTextW(m_dInstLbl, t.instFolderLbl);
        SetWindowTextW(m_dInstEdit, InstallDir().c_str());
        SetWindowTextW(m_dDefGrp, t.defGroup);
        SetWindowTextW(m_dDefText, t.defText);
        SetWindowTextW(m_dBtnDefender, t.btnOpenDefender);
        SetWindowTextW(m_dBtnCopyDl, t.btnCopyDl);
        SetWindowTextW(m_dBtnCopyInst, t.btnCopyInst);
        UpdateDownloadStatusLabel();

        // Page 3
        SetWindowTextW(m_rChkCurated, t.optCurated);
        SetWindowTextW(m_rChkAutostart, t.optAutostart);
        SetWindowTextW(m_rChkShortcuts, t.optShortcuts);
        SetWindowTextW(m_rSumLbl, t.summaryLbl);
        UpdateReadySummary();

        // Page 5
        SetWindowTextW(m_fChkLaunch, t.chkLaunchNow);
        UpdateFinishTexts();
        UpdateFooterButtons();
        InvalidateRect(m_hwnd, nullptr, TRUE);
    }

    void UpdateComponentSizeLabel() {
        double mb = 10.19;
        if (m_optPowerToys) mb += 486.89;
        if (m_optInject) mb += 6.72;
        wchar_t buf[128]{};
        swprintf_s(buf, L"%ls%.1f MB", Text().compSizePrefix, mb);
        SetWindowTextW(m_cSizeSummary, buf);
    }

    void UpdateDownloadStatusLabel() {
        auto const& t = Text();
        if (GetTickCount64() < m_toastUntil && !m_toastMsg.empty()) {
            SetWindowTextW(m_dStatus, m_toastMsg.c_str());
            return;
        }
        if (!m_explicitPkg.empty() && FileExists(m_explicitPkg)) {
            SetWindowTextW(m_dStatus, (std::wstring(t.srcExplicitZip) + fs::path(m_explicitPkg).filename().wstring()).c_str());
        } else if (HasAllLocalForSelection()) {
            SetWindowTextW(m_dStatus, t.srcLocalReady);
        } else {
            SetWindowTextW(m_dStatus, t.srcOnlineReady);
        }
    }

    void UpdateReadySummary() {
        auto const& t = Text();
        if (m_mode == ActionMode::Uninstall) {
            SetWindowTextW(m_rSumEdit, t.uninstallWarning);
            return;
        }
        std::wstring s;
        if (m_lang == Lang::Zh) {
            s += L"操作模式：\r\n  ";
            s += (m_mode == ActionMode::SyncUpdate ? L"原地同步更新（保留个人布局与设置）\r\n\r\n" : L"安装 / 部署所选组件\r\n\r\n");
            s += L"已选组件：\r\n";
            if (m_mode == ActionMode::SyncUpdate) {
                s += L"  • YDesk 核心更新包（YDesk-Update，约 12.0 MB）\r\n\r\n";
            } else {
                s += L"  • 核心美化与桌面接管（约 10.2 MB）\r\n";
                if (m_optPowerToys) s += L"  • 精选 PowerToys 效率工具集（约 486.9 MB）\r\n";
                if (m_optInject) s += L"  • 系统注入与交互增强组件（约 6.7 MB）\r\n";
                s += L"\r\n";
            }
            s += L"下载目录：\r\n  " + m_downloadDir + L"\r\n\r\n";
            s += L"安装目标目录：\r\n  " + InstallDir() + L"\r\n";
            if (!m_explicitPkg.empty()) s += L"\r\n指定本地包：\r\n  " + m_explicitPkg + L"\r\n";
        } else {
            s += L"Action:\r\n  ";
            s += (m_mode == ActionMode::SyncUpdate ? L"In-Place Sync Update (preserves user layouts & settings)\r\n\r\n" : L"Install / Modify Selected Components\r\n\r\n");
            s += L"Components:\r\n";
            if (m_mode == ActionMode::SyncUpdate) {
                s += L"  • YDesk Update Package (YDesk-Update, ~12.0 MB)\r\n\r\n";
            } else {
                s += L"  • Core & Glass Beautification (~10.2 MB)\r\n";
                if (m_optPowerToys) s += L"  • Curated PowerToys Suite (~486.9 MB)\r\n";
                if (m_optInject) s += L"  • System Injection & Shell Enhancements (~6.7 MB)\r\n";
                s += L"\r\n";
            }
            s += L"Download / Cache Folder:\r\n  " + m_downloadDir + L"\r\n\r\n";
            s += L"Install Directory:\r\n  " + InstallDir() + L"\r\n";
            if (!m_explicitPkg.empty()) s += L"\r\nSelected Local Archive:\r\n  " + m_explicitPkg + L"\r\n";
        }
        SetWindowTextW(m_rSumEdit, s.c_str());
    }

    void UpdateFinishTexts() {
        auto const& t = Text();
        if (!m_workSucceeded) {
            SetWindowTextW(m_fTitle, t.finishTitleFail);
            SetWindowTextW(m_fDesc, m_lastError.empty() ? t.errNoPkg : m_lastError.c_str());
        } else if (m_mode == ActionMode::Uninstall) {
            SetWindowTextW(m_fTitle, t.finishTitleUninstall);
            SetWindowTextW(m_fDesc, t.finishDescUninstall);
        } else if (m_mode == ActionMode::SyncUpdate) {
            SetWindowTextW(m_fTitle, t.finishTitleUpdate);
            SetWindowTextW(m_fDesc, t.finishDescUpdate);
        } else {
            SetWindowTextW(m_fTitle, t.finishTitleOk);
            SetWindowTextW(m_fDesc, t.finishDescOk);
        }
    }

    void UpdateFooterButtons() {
        auto const& t = Text();
        int btnY = kFooterY + 13;
        if (m_page == 5) {
            MoveWindow(m_btnBack, S(kClientW - 210), S(btnY), S(92), S(26), TRUE);
            MoveWindow(m_btnNext, S(kClientW - 110), S(btnY), S(94), S(26), TRUE);
            ShowWindow(m_btnBack, m_workSucceeded ? SW_HIDE : SW_SHOW);
            EnableWindow(m_btnBack, !m_workSucceeded);
            ShowWindow(m_btnNext, SW_SHOW);
            EnableWindow(m_btnNext, TRUE);
            SetWindowTextW(m_btnNext, t.btnFinish);
            ShowWindow(m_btnCancel, SW_HIDE);
            return;
        }
        MoveWindow(m_btnBack, S(kClientW - 310), S(btnY), S(92), S(26), TRUE);
        MoveWindow(m_btnNext, S(kClientW - 210), S(btnY), S(96), S(26), TRUE);
        MoveWindow(m_btnCancel, S(kClientW - 104), S(btnY), S(88), S(26), TRUE);
        if (m_page == 0) {
            ShowWindow(m_btnBack, SW_HIDE);
            ShowWindow(m_btnNext, SW_SHOW);
            ShowWindow(m_btnCancel, SW_SHOW);
            EnableWindow(m_btnNext, TRUE);
            EnableWindow(m_btnCancel, TRUE);
            SetWindowTextW(m_btnNext, t.btnNext);
        } else if (m_page == 1 || m_page == 2) {
            ShowWindow(m_btnBack, SW_SHOW);
            ShowWindow(m_btnNext, SW_SHOW);
            ShowWindow(m_btnCancel, SW_SHOW);
            EnableWindow(m_btnBack, TRUE);
            EnableWindow(m_btnNext, TRUE);
            EnableWindow(m_btnCancel, TRUE);
            SetWindowTextW(m_btnNext, t.btnNext);
        } else if (m_page == 3) {
            ShowWindow(m_btnBack, SW_SHOW);
            ShowWindow(m_btnNext, SW_SHOW);
            ShowWindow(m_btnCancel, SW_SHOW);
            EnableWindow(m_btnBack, TRUE);
            EnableWindow(m_btnNext, TRUE);
            EnableWindow(m_btnCancel, TRUE);
            SetWindowTextW(m_btnNext, m_mode == ActionMode::Uninstall ? t.btnUninstall
                                     : (m_mode == ActionMode::SyncUpdate ? t.btnUpdate : t.btnInstall));
        } else if (m_page == 4) {
            ShowWindow(m_btnBack, SW_SHOW);
            ShowWindow(m_btnNext, SW_SHOW);
            ShowWindow(m_btnCancel, SW_SHOW);
            EnableWindow(m_btnBack, FALSE);
            EnableWindow(m_btnNext, FALSE);
            EnableWindow(m_btnCancel, TRUE);
            SetWindowTextW(m_btnNext, t.btnNext);
        }
    }

    void ShowPage(int page) {
        m_page = page;
        for (int p = 0; p < 6; ++p) {
            int cmd = (p == page) ? SW_SHOW : SW_HIDE;
            for (HWND c : m_pageControls[p]) ShowWindow(c, cmd);
        }
        // Conditional visibility inside pages
        if (page == 0 && !m_installed) {
            ShowWindow(m_wModeGrp, SW_HIDE);
            ShowWindow(m_wRadioUpdate, SW_HIDE);
            ShowWindow(m_wRadioInstall, SW_HIDE);
            ShowWindow(m_wRadioUninstall, SW_HIDE);
        }
        if (page == 1 && !m_standalonePowerToys) {
            ShowWindow(m_cPtWarn, SW_HIDE);
        }
        if (page == 2) {
            ScanLocalArchives();
            UpdateDownloadStatusLabel();
        }
        if (page == 3) {
            bool isUninst = (m_mode == ActionMode::Uninstall);
            ShowWindow(m_rChkCurated, isUninst ? SW_HIDE : SW_SHOW);
            ShowWindow(m_rChkAutostart, isUninst ? SW_HIDE : SW_SHOW);
            ShowWindow(m_rChkShortcuts, isUninst ? SW_HIDE : SW_SHOW);
            if (isUninst) {
                MoveWindow(m_rSumLbl, S(26), S(kHeaderH + 16), S(kClientW - 52), S(18), TRUE);
                MoveWindow(m_rSumEdit, S(26), S(kHeaderH + 40), S(kClientW - 52), S(264), TRUE);
            } else {
                MoveWindow(m_rSumLbl, S(26), S(kHeaderH + 102), S(kClientW - 52), S(18), TRUE);
                MoveWindow(m_rSumEdit, S(26), S(kHeaderH + 124), S(kClientW - 52), S(186), TRUE);
            }
            UpdateReadySummary();
        }
        if (page == 5) {
            UpdateFinishTexts();
            bool canLaunch = m_workSucceeded && m_mode != ActionMode::Uninstall && FileExists(InstallDir() + L"\\ydesk.exe");
            ShowWindow(m_fChkLaunch, canLaunch ? SW_SHOW : SW_HIDE);
        }
        UpdateFooterButtons();
        InvalidateRect(m_hwnd, nullptr, TRUE);
    }

    void PaintWizardChrome(HDC hdc) {
        RECT rc{};
        GetClientRect(m_hwnd, &rc);

        // Fill base dialog background
        FillRect(hdc, &rc, m_brushFace);

        if (m_page == 0 || m_page == 5) {
            // Left branded graphic sidebar (refined deep calm blue gradient)
            TRIVERTEX v[2]{};
            v[0].x = 0; v[0].y = 0;
            v[0].Red = 0x1D00; v[0].Green = 0x3D00; v[0].Blue = 0x7200; v[0].Alpha = 0xFF00;
            v[1].x = S(kSidebarW); v[1].y = S(kFooterY);
            v[1].Red = 0x0E00; v[1].Green = 0x2200; v[1].Blue = 0x4400; v[1].Alpha = 0xFF00;
            GRADIENT_RECT gr{0, 1};
            GradientFill(hdc, v, 2, &gr, 1, GRADIENT_FILL_RECT_V);

            // Subtle decorative frosted-accent strip & icon in sidebar
            if (m_iconLarge) {
                DrawIconEx(hdc, S((kSidebarW - 64) / 2), S(54), m_iconLarge, S(64), S(64), 0, nullptr, DI_NORMAL);
            }
            SetBkMode(hdc, TRANSPARENT);
            SetTextColor(hdc, RGB(255, 255, 255));
            HGDIOBJ oldFont = SelectObject(hdc, m_fontHeader);
            RECT tRc{S(12), S(132), S(kSidebarW - 12), S(158)};
            DrawTextW(hdc, L"Your Desk", -1, &tRc, DT_CENTER | DT_SINGLELINE);
            SelectObject(hdc, m_fontBody);
            SetTextColor(hdc, RGB(182, 204, 236));
            RECT vRc{S(12), S(158), S(kSidebarW - 12), S(180)};
            DrawTextW(hdc, L"YDesk v1.0.1", -1, &vRc, DT_CENTER | DT_SINGLELINE);
            RECT tagRc{S(14), S(kFooterY - 46), S(kSidebarW - 14), S(kFooterY - 14)};
            SetTextColor(hdc, RGB(145, 174, 214));
            DrawTextW(hdc, L"Windows 11\nOptical Glass", -1, &tagRc, DT_CENTER | DT_WORDBREAK);
            SelectObject(hdc, oldFont);

            // Pure white right content canvas
            RECT rightPanel{S(kSidebarW), 0, rc.right, S(kFooterY)};
            FillRect(hdc, &rightPanel, m_brushWhite);
        } else {
            // Classic white wizard header banner
            RECT hdr{0, 0, rc.right, S(kHeaderH)};
            FillRect(hdc, &hdr, m_brushWhite);

            auto const& t = Text();
            wchar_t const* hTitle = L"";
            wchar_t const* hSub = L"";
            if (m_page == 1) { hTitle = t.compHeader; hSub = t.compSub; }
            else if (m_page == 2) { hTitle = t.dlHeader; hSub = t.dlSub; }
            else if (m_page == 3) { hTitle = t.readyHeader; hSub = m_mode == ActionMode::Uninstall ? t.readySubUninstall : t.readySub; }
            else if (m_page == 4) {
                hTitle = m_mode == ActionMode::Uninstall ? t.progHeaderUninstall : t.progHeader;
                hSub = m_mode == ActionMode::Uninstall ? t.progSubUninstall : t.progSub;
            }

            SetBkMode(hdc, TRANSPARENT);
            HGDIOBJ oldFont = SelectObject(hdc, m_fontHeader);
            SetTextColor(hdc, RGB(24, 24, 24));
            RECT tr{S(24), S(11), S(kClientW - 76), S(33)};
            DrawTextW(hdc, hTitle, -1, &tr, DT_LEFT | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
            SelectObject(hdc, m_fontBody);
            SetTextColor(hdc, RGB(96, 96, 96));
            RECT sr{S(32), S(35), S(kClientW - 76), S(56)};
            DrawTextW(hdc, hSub, -1, &sr, DT_LEFT | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
            SelectObject(hdc, oldFont);

            if (m_iconHeader) {
                DrawIconEx(hdc, S(kClientW - 56), S(14), m_iconHeader, S(36), S(36), 0, nullptr, DI_NORMAL);
            }

            // Header bottom divider
            HPEN pen = CreatePen(PS_SOLID, 1, RGB(217, 217, 217));
            HGDIOBJ oldPen = SelectObject(hdc, pen);
            MoveToEx(hdc, 0, S(kHeaderH), nullptr);
            LineTo(hdc, rc.right, S(kHeaderH));

            // Crisp native white inset card for Defender Exclusion Guide on Page 2
            if (m_page == 2) {
                HGDIOBJ oldBrush = SelectObject(hdc, m_brushWhite);
                Rectangle(hdc, S(26), S(kHeaderH + 134), S(kClientW - 26), S(kHeaderH + 270));
                SelectObject(hdc, oldBrush);
            }
            SelectObject(hdc, oldPen);
            DeleteObject(pen);
        }

        // Standard Windows Wizard bottom footer divider + subtle watermark
        HPEN pen = CreatePen(PS_SOLID, 1, RGB(217, 217, 217));
        HGDIOBJ oldPen = SelectObject(hdc, pen);
        MoveToEx(hdc, 0, S(kFooterY), nullptr);
        LineTo(hdc, rc.right, S(kFooterY));
        SelectObject(hdc, oldPen);
        DeleteObject(pen);

        SetBkMode(hdc, TRANSPARENT);
        SetTextColor(hdc, RGB(128, 128, 128));
        HGDIOBJ oldFont = SelectObject(hdc, m_fontBody);
        RECT wm{S(16), S(kFooterY + 17), S(260), S(kFooterY + 37)};
        DrawTextW(hdc, Text().footerBrand, -1, &wm, DT_LEFT | DT_SINGLELINE);
        SelectObject(hdc, oldFont);
    }

    void PickDownloadFolder() {
        IFileOpenDialog* dlg = nullptr;
        if (SUCCEEDED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dlg))) && dlg) {
            DWORD opts = 0;
            dlg->GetOptions(&opts);
            dlg->SetOptions(opts | FOS_PICKFOLDERS | FOS_PATHMUSTEXIST | FOS_FORCEFILESYSTEM);
            dlg->SetTitle(m_lang == Lang::Zh ? L"选择下载与离线包目录" : L"Choose Download & Cache Folder");
            if (!m_downloadDir.empty() && DirExists(m_downloadDir)) {
                IShellItem* init = nullptr;
                if (SUCCEEDED(SHCreateItemFromParsingName(m_downloadDir.c_str(), nullptr, IID_PPV_ARGS(&init))) && init) {
                    dlg->SetFolder(init);
                    init->Release();
                }
            }
            if (SUCCEEDED(dlg->Show(m_hwnd))) {
                IShellItem* item = nullptr;
                if (SUCCEEDED(dlg->GetResult(&item)) && item) {
                    PWSTR path = nullptr;
                    if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path)) && path) {
                        m_downloadDir = path;
                        CoTaskMemFree(path);
                        m_explicitPkg.clear();
                        SetWindowTextW(m_dDlEdit, m_downloadDir.c_str());
                        ScanLocalArchives();
                        UpdateDownloadStatusLabel();
                    }
                    item->Release();
                }
            }
            dlg->Release();
        }
    }

    void PickLocalZip() {
        wchar_t file[MAX_PATH]{};
        OPENFILENAMEW ofn{sizeof(ofn)};
        ofn.hwndOwner = m_hwnd;
        ofn.lpstrFilter = L"YDesk Package (*.zip)\0*.zip\0All Files (*.*)\0*.*\0";
        ofn.lpstrFile = file;
        ofn.nMaxFile = MAX_PATH;
        ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST;
        ofn.lpstrTitle = m_lang == Lang::Zh ? L"选择本地 YDesk 安装包或更新包 (.zip)" : L"Select Local YDesk Archive (.zip)";
        if (GetOpenFileNameW(&ofn)) {
            m_explicitPkg = file;
            UpdateDownloadStatusLabel();
        }
    }

    void PushProgress(HWND notifyHwnd, int permille, std::wstring const& status, std::wstring const& logLine = L"") {
        {
            std::lock_guard lock(m_uiMutex);
            m_progressPermille = std::clamp(permille, 0, 1000);
            m_liveStatus = status;
            if (!logLine.empty()) {
                if (!m_liveLog.empty()) m_liveLog += L"\r\n";
                m_liveLog += logLine;
            }
        }
        if (notifyHwnd) PostMessageW(notifyHwnd, WM_SETUP_PROGRESS, 0, 0);
    }

    bool QueryLatestRelease(ReleaseAssets& out, std::wstring const& cacheDir) {
        std::wstring api = L"https://api.github.com/repos/" + ActiveRepo() + L"/releases/latest?t=" + std::to_wstring(GetTickCount64());
        std::wstring jsonPath = cacheDir + L"\\ydesk-latest.json";
        if (!DownloadUrlToFile(api, jsonPath, m_cancel)) return false;
        std::string json = ReadSmallFile(jsonPath);
        DeleteFileW(jsonPath.c_str());
        if (json.empty()) return false;

        if (auto tagAt = json.find("\"tag_name\""); tagAt != std::string::npos) {
            std::string tag = JsonStringAfter(json, tagAt);
            while (!tag.empty() && (tag.front() == 'v' || tag.front() == 'V')) tag.erase(tag.begin());
            out.version.assign(tag.begin(), tag.end());
        }
        for (size_t at = json.find("\"browser_download_url\""); at != std::string::npos; at = json.find("\"browser_download_url\"", at + 1)) {
            std::string url = JsonStringAfter(json, at);
            std::string lower = LowerAscii(url);
            std::wstring wurl(url.begin(), url.end());
            if (lower.size() >= 15 && lower.compare(lower.size() - 15, 15, "/sha256sums.txt") == 0) {
                if (out.sumsUrl.empty()) out.sumsUrl = wurl;
                continue;
            }
            if (lower.size() < 4 || lower.compare(lower.size() - 4, 4, ".zip") != 0) continue;
            if (lower.find("ydesk-core") != std::string::npos && out.coreUrl.empty()) out.coreUrl = wurl;
            else if (lower.find("ydesk-powertoys") != std::string::npos && out.powerToysUrl.empty()) out.powerToysUrl = wurl;
            else if (lower.find("ydesk-inject") != std::string::npos && out.injectUrl.empty()) out.injectUrl = wurl;
            else if (lower.find("ydesk-update") != std::string::npos && out.updateUrl.empty()) out.updateUrl = wurl;
            else if (lower.find("ydesk-full") != std::string::npos && out.fullUrl.empty()) out.fullUrl = wurl;
        }
        return !out.coreUrl.empty() || !out.updateUrl.empty() || !out.fullUrl.empty();
    }

    bool VerifyOrDownloadAsset(HWND notifyHwnd, std::wstring const& url, std::wstring const& dir,
                               std::map<std::string, std::string> const& sums,
                               int pmStart, int pmSpan, std::wstring& outPath) {
        auto const& t = Text();
        std::wstring name = SafeAssetFilename(url);
        if (name.empty()) return false;
        std::wstring dest = dir + L"\\" + name;
        std::string lowerName = LowerAscii(std::string(name.begin(), name.end()));
        auto sumIt = sums.find(lowerName);

        if (FileExists(dest) && sumIt != sums.end()) {
            PushProgress(notifyHwnd, pmStart, std::wstring(t.stepVerify) + name);
            if (ComputeFileSha256(dest) == sumIt->second) {
                PushProgress(notifyHwnd, pmStart + pmSpan, std::wstring(t.stepVerifiedOk) + name, std::wstring(t.stepVerifiedOk) + name);
                outPath = dest;
                return true;
            }
            DeleteFileW(dest.c_str());
        }

        PushProgress(notifyHwnd, pmStart, std::wstring(t.stepDownload) + name, std::wstring(t.stepDownload) + name);
        ULONGLONG lastUi = 0;
        bool ok = DownloadUrlToFile(url, dest, m_cancel, [&](ULONG cur, ULONG total) {
            ULONGLONG now = GetTickCount64();
            if (now - lastUi < 120 && cur < total) return;
            lastUi = now;
            int pm = pmStart + (total > 0 ? static_cast<int>((static_cast<double>(cur) / total) * pmSpan) : 0);
            wchar_t extra[96]{};
            if (total > 0) swprintf_s(extra, L" (%.1f / %.1f MB)", cur / 1048576.0, total / 1048576.0);
            else if (cur > 0) swprintf_s(extra, L" (%.1f MB)", cur / 1048576.0);
            PushProgress(notifyHwnd, pm, std::wstring(t.stepDownload) + name + extra);
        });
        if (!ok) return false;

        if (sumIt != sums.end()) {
            PushProgress(notifyHwnd, pmStart + pmSpan, std::wstring(t.stepVerify) + name);
            if (ComputeFileSha256(dest) != sumIt->second) {
                DeleteFileW(dest.c_str());
                m_lastError = t.errVerify;
                PushProgress(notifyHwnd, pmStart + pmSpan, t.errVerify, t.errVerify);
                return false;
            }
            PushProgress(notifyHwnd, pmStart + pmSpan, std::wstring(t.stepVerifiedOk) + name, std::wstring(t.stepVerifiedOk) + name);
        }
        outPath = dest;
        return true;
    }

    bool ExecuteWork(HWND notifyHwnd, ActionMode mode) {
        auto const& t = Text();
        std::wstring dest = InstallDir();
        std::wstring data = DataDir();
        m_lastError.clear();

        if (mode == ActionMode::Uninstall) {
            PushProgress(notifyHwnd, 150, t.stepStop, t.stepStop);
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
            PushProgress(notifyHwnd, 650, t.stepConfig, t.stepConfig);
            std::wstring ps = L"$ErrorActionPreference='SilentlyContinue'; "
                              L"Remove-ItemProperty -Path 'HKCU:\\Software\\Microsoft\\Windows\\CurrentVersion\\Run' -Name 'YDesk'; "
                              L"$taskName = 'YDesk-Startup-' + [Security.Principal.WindowsIdentity]::GetCurrent().User.Value; "
                              L"if (Get-ScheduledTask -TaskName $taskName -ErrorAction SilentlyContinue) { Unregister-ScheduledTask -TaskName $taskName -Confirm:$false }; "
                              L"$menu = Join-Path $env:APPDATA 'Microsoft\\Windows\\Start Menu\\Programs\\YDesk'; "
                              L"if (Test-Path $menu) { Remove-Item $menu -Recurse -Force }; "
                              L"$desk = Join-Path ([Environment]::GetFolderPath('Desktop')) 'Ydesk Settings.lnk'; "
                              L"if (Test-Path $desk) { Remove-Item $desk -Force };";
            RunHiddenPowerShell(ps);
            m_installed = false;
            PushProgress(notifyHwnd, 1000, t.stepDone, t.stepDone);
            return true;
        }

        bool syncUpdateOnly = (mode == ActionMode::SyncUpdate);
        std::vector<std::wstring> archives;
        bool useStagedCopy = false;

        if (!m_explicitPkg.empty() && FileExists(m_explicitPkg)) {
            archives.push_back(m_explicitPkg);
        } else {
            ScanLocalArchives();
            std::error_code ec;
            fs::create_directories(m_downloadDir, ec);

            if (syncUpdateOnly && !m_localUpdatePkg.empty()) {
                archives.push_back(m_localUpdatePkg);
            } else if (!syncUpdateOnly && !m_localFullPkg.empty() && m_optPowerToys && m_optInject) {
                archives.push_back(m_localFullPkg);
            } else if (!syncUpdateOnly && !m_stagedDir.empty()) {
                useStagedCopy = true;
            } else {
                bool needCore = true;
                bool needPt = !syncUpdateOnly && m_optPowerToys;
                bool needInj = (!syncUpdateOnly && m_optInject) || (syncUpdateOnly && DirExists(dest + L"\\Modules\\Inject"));
                std::wstring coreZip = m_localCorePkg;
                std::wstring ptZip = needPt ? m_localPtPkg : L"";
                std::wstring injZip = needInj ? m_localInjectPkg : L"";
                std::wstring updZip = syncUpdateOnly ? m_localUpdatePkg : L"";

                bool needRemote = syncUpdateOnly ? updZip.empty()
                                                 : (coreZip.empty() || (needPt && ptZip.empty()) || (needInj && injZip.empty()));
                if (needRemote) {
                    PushProgress(notifyHwnd, 40, t.stepQuery, t.stepQuery);
                    ReleaseAssets assets;
                    if (!QueryLatestRelease(assets, m_downloadDir)) {
                        m_lastError = m_cancel.load() ? t.errCancel : t.errNoRelease;
                        return false;
                    }
                    std::map<std::string, std::string> sums;
                    if (!assets.sumsUrl.empty()) {
                        std::wstring sumsPath = m_downloadDir + L"\\SHA256SUMS.txt";
                        if (DownloadUrlToFile(assets.sumsUrl, sumsPath, m_cancel)) {
                            sums = ParseSha256Sums(ReadSmallFile(sumsPath));
                        }
                    }
                    if (m_cancel.load()) { m_lastError = t.errCancel; return false; }

                    if (syncUpdateOnly) {
                        std::wstring url = !assets.updateUrl.empty() ? assets.updateUrl : assets.coreUrl;
                        if (url.empty() || !VerifyOrDownloadAsset(notifyHwnd, url, m_downloadDir, sums, 80, 460, updZip)) {
                            if (m_lastError.empty()) m_lastError = m_cancel.load() ? t.errCancel : t.errDownload;
                            return false;
                        }
                    } else {
                        if (coreZip.empty()) {
                            std::wstring url = !assets.coreUrl.empty() ? assets.coreUrl : (!assets.fullUrl.empty() ? assets.fullUrl : assets.updateUrl);
                            if (url.empty() || !VerifyOrDownloadAsset(notifyHwnd, url, m_downloadDir, sums, 80, 140, coreZip)) {
                                if (m_lastError.empty()) m_lastError = m_cancel.load() ? t.errCancel : t.errDownload;
                                return false;
                            }
                        }
                        if (needPt && ptZip.empty() && !assets.powerToysUrl.empty()) {
                            if (!VerifyOrDownloadAsset(notifyHwnd, assets.powerToysUrl, m_downloadDir, sums, 220, 260, ptZip)) {
                                if (m_lastError.empty()) m_lastError = m_cancel.load() ? t.errCancel : t.errDownload;
                                return false;
                            }
                        }
                        if (needInj && injZip.empty() && !assets.injectUrl.empty()) {
                            if (!VerifyOrDownloadAsset(notifyHwnd, assets.injectUrl, m_downloadDir, sums, 480, 70, injZip)) {
                                if (m_lastError.empty()) m_lastError = m_cancel.load() ? t.errCancel : t.errDownload;
                                return false;
                            }
                        }
                    }
                }
                if (syncUpdateOnly && !updZip.empty()) archives.push_back(updZip);
                else {
                    if (needCore && !coreZip.empty()) archives.push_back(coreZip);
                    if (needPt && !ptZip.empty()) archives.push_back(ptZip);
                    if (needInj && !injZip.empty()) archives.push_back(injZip);
                }
            }
        }

        bool hasSelfCopy = FileExists(SelfDir() + L"\\ydesk.exe") && (_wcsicmp(SelfDir().c_str(), dest.c_str()) != 0);
        if (archives.empty() && !useStagedCopy && !hasSelfCopy && !m_installed) {
            m_lastError = t.errNoPkg;
            return false;
        }
        if (m_cancel.load()) { m_lastError = t.errCancel; return false; }

        PushProgress(notifyHwnd, 580, t.stepStop, t.stepStop);
        StopRunningYDeskProcesses(dest);

        bool hadPtBefore = DirExists(dest + L"\\Modules\\PowerToys");
        bool hadInjBefore = DirExists(dest + L"\\Modules\\Inject");

        fs::create_directories(dest);
        PrepareInUseFilesForOverwrite(dest);

        if (!archives.empty()) {
            int span = 220 / static_cast<int>(archives.size());
            for (size_t i = 0; i < archives.size(); ++i) {
                std::wstring fn = fs::path(archives[i]).filename().wstring();
                PushProgress(notifyHwnd, 610 + span * static_cast<int>(i), std::wstring(t.stepExtract) + fn, std::wstring(t.stepExtract) + fn);
                if (!ExtractArchive(archives[i], dest)) {
                    m_lastError = t.errExtract;
                    return false;
                }
            }
        } else if (useStagedCopy) {
            RunHiddenPowerShell(L"robocopy " + PsQuote(m_stagedDir) + L" " + PsQuote(dest) + L" /E /R:1 /W:1 /NFL /NDL /NJH /NJS /NP | Out-Null; exit 0");
        } else if (hasSelfCopy) {
            RunHiddenPowerShell(L"robocopy " + PsQuote(SelfDir()) + L" " + PsQuote(dest) + L" /E /R:1 /W:1 /NFL /NDL /NJH /NJS /NP | Out-Null; exit 0");
        }

        std::wstring installedSetup = dest + L"\\ydesk-setup.exe";
        if (_wcsicmp(SelfPath().c_str(), installedSetup.c_str()) != 0) {
            CopyFileW(SelfPath().c_str(), installedSetup.c_str(), FALSE);
        }

        PushProgress(notifyHwnd, 850, t.stepConfig, t.stepConfig);
        bool freshSeed = m_optCurated && !m_installed && !m_hadPreferences;
        bool seedPt = !syncUpdateOnly && m_optPowerToys && (freshSeed || (m_optCurated && !hadPtBefore && DirExists(dest + L"\\Modules\\PowerToys")));
        bool seedInj = !syncUpdateOnly && m_optInject && (freshSeed || (m_optCurated && !hadInjBefore && DirExists(dest + L"\\Modules\\Inject")));
        {
            std::wstring ini = SettingsIniPath();
            EnsureIniFile(ini);
            WritePrivateProfileStringW(L"ui", L"language", m_lang == Lang::Zh ? L"zh-CN" : L"en-US", ini.c_str());
            if (freshSeed) SeedIniIfMissing(ini, kCoreDefaults);
            if (seedPt) SeedIniIfMissing(ini, kPowerToysDefaults);
            if (seedInj) SeedIniIfMissing(ini, kInjectDefaults);
            WritePrivateProfileStringW(nullptr, nullptr, nullptr, ini.c_str());
        }

        std::wstring seedDir = dest + L"\\DefaultProfile";
        if (DirExists(seedDir)) {
            fs::create_directories(data);
            std::error_code ec;
            for (auto const& name : {L"dock.tsv", L"launcher-layout.tsv", L"start-pins.txt", L"statusbar-layout.ini"}) {
                fs::path srcFile = fs::path(seedDir) / name;
                fs::path dstFile = fs::path(data) / name;
                if (fs::exists(srcFile, ec) && !fs::exists(dstFile, ec)) fs::copy_file(srcFile, dstFile, fs::copy_options::none, ec);
            }
            if (m_optInject || DirExists(dest + L"\\Modules\\Inject")) {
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
        }

        PushProgress(notifyHwnd, 920, t.stepAcl, t.stepAcl);
        std::wstring ptFlag = DirExists(dest + L"\\Modules\\PowerToys") ? L"$true" : L"$false";
        std::wstring injFlag = DirExists(dest + L"\\Modules\\Inject") ? L"$true" : L"$false";
        std::wstring psSetup = L"$ErrorActionPreference='Stop'; "
                               L"$dest = " + PsQuote(dest) + L"; "
                               L"$data = " + PsQuote(data) + L"; "
                               L"New-Item -ItemType Directory -Force -Path $data | Out-Null; "
                               L"if (Test-Path (Join-Path $dest 'Grant-ShellPanelsAccess.ps1')) { & (Join-Path $dest 'Grant-ShellPanelsAccess.ps1') -InstallDirectory $dest }; ";
        if (m_optShortcuts) {
            psSetup += L"$menu = Join-Path $env:APPDATA 'Microsoft\\Windows\\Start Menu\\Programs\\YDesk'; "
                       L"New-Item -ItemType Directory -Force -Path $menu | Out-Null; "
                       L"$sh = New-Object -ComObject WScript.Shell; "
                       L"$lnk1 = $sh.CreateShortcut((Join-Path $menu 'YDesk.lnk')); $lnk1.TargetPath = (Join-Path $dest 'ydesk.exe'); $lnk1.WorkingDirectory = $dest; $lnk1.Save(); "
                       L"$lnk2 = $sh.CreateShortcut((Join-Path $menu 'Ydesk Settings.lnk')); $lnk2.TargetPath = (Join-Path $dest 'ydesk-settings.exe'); $lnk2.WorkingDirectory = $dest; $lnk2.Save(); "
                       L"$lnk3 = $sh.CreateShortcut((Join-Path $menu 'YDesk Setup & Updater.lnk')); $lnk3.TargetPath = (Join-Path $dest 'ydesk-setup.exe'); $lnk3.Arguments = '--update'; $lnk3.WorkingDirectory = $dest; $lnk3.Save(); "
                       L"$lnk4 = $sh.CreateShortcut((Join-Path $menu 'Restore Windows taskbar and desktop.lnk')); $lnk4.TargetPath = (Join-Path $dest 'ydesk.exe'); $lnk4.Arguments = '--quit'; $lnk4.WorkingDirectory = $dest; $lnk4.Save(); "
                       L"$lnkDesk = $sh.CreateShortcut((Join-Path ([Environment]::GetFolderPath('Desktop')) 'Ydesk Settings.lnk')); $lnkDesk.TargetPath = (Join-Path $dest 'ydesk-settings.exe'); $lnkDesk.WorkingDirectory = $dest; $lnkDesk.Save(); ";
        }
        if (m_optAutostart) {
            psSetup += L"$exe = Join-Path $dest 'ydesk.exe'; "
                       L"Set-ItemProperty -Path 'HKCU:\\Software\\Microsoft\\Windows\\CurrentVersion\\Run' -Name 'YDesk' -Value \"`\"$exe`\"\"; ";
        }
        psSetup += L"$exe = Join-Path $dest 'ydesk.exe'; "
                   L"if (Test-Path $exe) { "
                   L"  $journal = Join-Path $data 'install.json'; "
                   L"  $version = '" + std::wstring(kVersion) + L"'; $versionFile = Join-Path $dest 'version.txt'; "
                   L"  if (Test-Path -LiteralPath $versionFile) { $value = (Get-Content -LiteralPath $versionFile -Raw).Trim(); if ($value -match '^[0-9]+[.][0-9]+[.][0-9]+$') { $version = $value } }; "
                   L"  [ordered]@{ version = $version; installedAt = (Get-Date).ToString('s'); language = '" + std::wstring(m_lang == Lang::Zh ? L"zh-CN" : L"en-US") + L"'; program = $dest; downloadDir = " + PsQuote(m_downloadDir) + L"; components = [ordered]@{ core = $true; powertoys = " + ptFlag + L"; inject = " + injFlag + L" }; sha256 = (Get-FileHash $exe).Hash } | ConvertTo-Json -Depth 4 | Out-File -LiteralPath $journal -Encoding utf8 "
                   L"};";
        RunHiddenPowerShell(psSetup);

        m_installed = FileExists(dest + L"\\ydesk.exe");
        PushProgress(notifyHwnd, 1000, t.stepDone, t.stepDone);
        return true;
    }

    void StartWorker() {
        if (m_busy) return;
        m_busy = true;
        m_workSucceeded = false;
        m_cancel = false;
        {
            std::lock_guard lock(m_uiMutex);
            m_progressPermille = 15;
            m_liveStatus.clear();
            m_liveLog.clear();
        }
        SendMessageW(m_progBar, PBM_SETPOS, 15, 0);
        SetWindowTextW(m_progStatus, L"");
        SetWindowTextW(m_progLog, L"");
        ShowPage(4);

        HWND hwnd = m_hwnd;
        ActionMode mode = m_mode;
        std::thread([this, hwnd, mode] {
            bool com = SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED));
            bool ok = ExecuteWork(hwnd, mode);
            if (com) CoUninitialize();
            PostMessageW(hwnd, WM_SETUP_DONE, ok ? 1 : 0, 0);
        }).detach();
    }

    void OnNext() {
        if (m_page == 0) {
            if (m_mode == ActionMode::Uninstall) ShowPage(3);
            else if (m_mode == ActionMode::SyncUpdate) ShowPage(2);
            else ShowPage(1);
        } else if (m_page == 1) {
            ShowPage(2);
        } else if (m_page == 2) {
            ShowPage(3);
        } else if (m_page == 3) {
            StartWorker();
        } else if (m_page == 5) {
            if (m_workSucceeded && m_mode != ActionMode::Uninstall &&
                SendMessageW(m_fChkLaunch, BM_GETCHECK, 0, 0) == BST_CHECKED) {
                LaunchInstalledYDesk();
            }
            DestroyWindow(m_hwnd);
        }
    }

    void OnBack() {
        if (m_page == 1) ShowPage(0);
        else if (m_page == 2) ShowPage(m_mode == ActionMode::SyncUpdate ? 0 : 1);
        else if (m_page == 3) ShowPage(m_mode == ActionMode::Uninstall ? 0 : 2);
        else if (m_page == 5 && !m_workSucceeded) ShowPage(3);
    }

    void OnCancelRequest() {
        if (m_busy) {
            m_cancel = true;
            EnableWindow(m_btnCancel, FALSE);
            return;
        }
        if (m_page == 5) {
            DestroyWindow(m_hwnd);
            return;
        }
        if (MessageBoxW(m_hwnd, Text().confirmCancelMsg, Text().confirmCancelTitle, MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2) == IDYES) {
            DestroyWindow(m_hwnd);
        }
    }

    void OnCommand(WORD id, WORD code) {
        switch (id) {
        case ID_BTN_NEXT:
        case IDOK:
            OnNext();
            break;
        case ID_BTN_BACK:
            OnBack();
            break;
        case ID_BTN_CANCEL:
        case IDCANCEL:
            OnCancelRequest();
            break;
        case ID_W_LANG_COMBO:
            if (code == CBN_SELCHANGE) {
                int sel = static_cast<int>(SendMessageW(m_wLangCombo, CB_GETCURSEL, 0, 0));
                m_lang = (sel == 1) ? Lang::En : Lang::Zh;
                RecreateFonts();
                ApplyFontsToAll();
                RefreshLocalizedText();
            }
            break;
        case ID_W_RADIO_UPDATE:
            m_mode = ActionMode::SyncUpdate;
            break;
        case ID_W_RADIO_INSTALL:
            m_mode = ActionMode::InstallOrModify;
            break;
        case ID_W_RADIO_UNINSTALL:
            m_mode = ActionMode::Uninstall;
            break;
        case ID_C_CHK_PT:
            m_optPowerToys = (SendMessageW(m_cChkPt, BM_GETCHECK, 0, 0) == BST_CHECKED);
            UpdateComponentSizeLabel();
            break;
        case ID_C_CHK_INJ:
            m_optInject = (SendMessageW(m_cChkInj, BM_GETCHECK, 0, 0) == BST_CHECKED);
            UpdateComponentSizeLabel();
            break;
        case ID_D_BTN_BROWSE:
            PickDownloadFolder();
            break;
        case ID_D_BTN_ZIP:
            PickLocalZip();
            break;
        case ID_D_BTN_DEFENDER: {
            auto r = reinterpret_cast<INT_PTR>(ShellExecuteW(m_hwnd, L"open", L"windowsdefender://threatsettings", nullptr, nullptr, SW_SHOWNORMAL));
            if (r <= 32) ShellExecuteW(m_hwnd, L"open", L"ms-settings:windowsdefender", nullptr, nullptr, SW_SHOWNORMAL);
            break;
        }
        case ID_D_BTN_COPY_DL:
            CopyTextToClipboard(m_hwnd, m_downloadDir);
            m_toastMsg = Text().copiedDlToast;
            m_toastUntil = GetTickCount64() + 3500;
            SetTimer(m_hwnd, kToastTimerId, 3600, nullptr);
            UpdateDownloadStatusLabel();
            break;
        case ID_D_BTN_COPY_INST:
            CopyTextToClipboard(m_hwnd, InstallDir());
            m_toastMsg = Text().copiedInstToast;
            m_toastUntil = GetTickCount64() + 3500;
            SetTimer(m_hwnd, kToastTimerId, 3600, nullptr);
            UpdateDownloadStatusLabel();
            break;
        case ID_R_CHK_CURATED:
            m_optCurated = (SendMessageW(m_rChkCurated, BM_GETCHECK, 0, 0) == BST_CHECKED);
            break;
        case ID_R_CHK_AUTOSTART:
            m_optAutostart = (SendMessageW(m_rChkAutostart, BM_GETCHECK, 0, 0) == BST_CHECKED);
            break;
        case ID_R_CHK_SHORTCUTS:
            m_optShortcuts = (SendMessageW(m_rChkShortcuts, BM_GETCHECK, 0, 0) == BST_CHECKED);
            break;
        }
    }

    static LRESULT CALLBACK StaticProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
        auto* self = reinterpret_cast<NativeWizard*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        if (msg == WM_NCCREATE) {
            self = static_cast<NativeWizard*>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams);
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        }
        return self ? self->Proc(hwnd, msg, wp, lp) : DefWindowProcW(hwnd, msg, wp, lp);
    }

    LRESULT Proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
        switch (msg) {
        case WM_PAINT: {
            PAINTSTRUCT ps{};
            HDC hdc = BeginPaint(hwnd, &ps);
            PaintWizardChrome(hdc);
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_CTLCOLORSTATIC:
        case WM_CTLCOLORBTN: {
            HDC hdc = reinterpret_cast<HDC>(wp);
            HWND ctrl = reinterpret_cast<HWND>(lp);
            int id = GetDlgCtrlID(ctrl);
            bool whiteSurface = ((m_page == 0 || m_page == 5) &&
                                id != ID_BTN_BACK && id != ID_BTN_NEXT && id != ID_BTN_CANCEL) ||
                                id == ID_D_DEF_GRP || id == ID_D_DEF_TEXT ||
                                id == ID_D_BTN_DEFENDER || id == ID_D_BTN_COPY_DL || id == ID_D_BTN_COPY_INST;
            if (id == ID_C_DESC_CORE || id == ID_C_DESC_PT || id == ID_C_DESC_INJ || id == ID_W_HINT || id == ID_D_DEF_TEXT) {
                SetTextColor(hdc, RGB(90, 90, 90));
            } else if (id == ID_C_PT_WARN) {
                SetTextColor(hdc, RGB(154, 85, 0));
            } else if (id == ID_D_STATUS && GetTickCount64() < m_toastUntil) {
                SetTextColor(hdc, RGB(16, 124, 16));
            } else {
                SetTextColor(hdc, RGB(24, 24, 24));
            }
            if (whiteSurface) {
                SetBkColor(hdc, RGB(255, 255, 255));
                return reinterpret_cast<LRESULT>(m_brushWhite);
            }
            SetBkColor(hdc, GetSysColor(COLOR_BTNFACE));
            return reinterpret_cast<LRESULT>(m_brushFace);
        }
        case WM_COMMAND:
            OnCommand(LOWORD(wp), HIWORD(wp));
            return 0;
        case WM_TIMER:
            if (wp == kToastTimerId) {
                KillTimer(hwnd, kToastTimerId);
                UpdateDownloadStatusLabel();
            }
            return 0;
        case WM_SETUP_PROGRESS: {
            int pm = 0;
            std::wstring st, lg;
            {
                std::lock_guard lock(m_uiMutex);
                pm = m_progressPermille;
                st = m_liveStatus;
                lg = m_liveLog;
            }
            SendMessageW(m_progBar, PBM_SETPOS, pm, 0);
            SetWindowTextW(m_progStatus, st.c_str());
            SetWindowTextW(m_progLog, lg.c_str());
            int len = GetWindowTextLengthW(m_progLog);
            SendMessageW(m_progLog, EM_SETSEL, len, len);
            SendMessageW(m_progLog, EM_SCROLLCARET, 0, 0);
            return 0;
        }
        case WM_SETUP_DONE:
            m_busy = false;
            m_workSucceeded = (wp != 0);
            ShowPage(5);
            return 0;
        case WM_CLOSE:
            OnCancelRequest();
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
    SetupOptions opts;

    for (int i = 1; i < argc; ++i) {
        if (_wcsicmp(argv[i], L"--update") == 0) opts.updateMode = true;
        else if (_wcsicmp(argv[i], L"--uninstall") == 0) opts.uninstallMode = true;
        else if (_wcsicmp(argv[i], L"--silent") == 0) opts.silent = true;
        else if (_wcsicmp(argv[i], L"--no-powertoys") == 0) opts.optPowerToys = false;
        else if (_wcsicmp(argv[i], L"--no-inject") == 0) opts.optInject = false;
        else if (_wcsicmp(argv[i], L"--no-curated") == 0) opts.optCurated = false;
        else if (_wcsicmp(argv[i], L"--no-autostart") == 0) opts.optAutostart = false;
        else if (_wcsicmp(argv[i], L"--no-shortcuts") == 0) opts.optShortcuts = false;
        else if (_wcsicmp(argv[i], L"--dry-run") == 0) {
            opts.dryRun = true;
            if (i + 1 < argc && argv[i + 1][0] != L'-') opts.dryRunFile = argv[++i];
        } else if (_wcsicmp(argv[i], L"--preview-page") == 0 && i + 1 < argc) {
            opts.previewPage = _wtoi(argv[++i]);
        } else if (_wcsicmp(argv[i], L"--lang") == 0 && i + 1 < argc) {
            ++i;
            opts.initialLang = (_wcsnicmp(argv[i], L"zh", 2) == 0) ? Lang::Zh : Lang::En;
            opts.langExplicit = true;
        } else if (_wcsicmp(argv[i], L"--download-dir") == 0 && i + 1 < argc) {
            opts.downloadDir = argv[++i];
        } else if (_wcsicmp(argv[i], L"--repo") == 0 && i + 1 < argc) {
            opts.repo = argv[++i];
        } else if (_wcsicmp(argv[i], L"--package") == 0 && i + 1 < argc) {
            opts.explicitPkg = argv[++i];
        } else if (argv[i][0] != L'-' && FileExists(argv[i])) {
            opts.explicitPkg = argv[i];
        }
    }
    LocalFree(argv);

    NativeWizard wizard(instance, std::move(opts));
    int code = wizard.Run();
    CoUninitialize();
    return code;
}
