// Your Desk (YDesk) Setup & Modular Sync Updater (ydesk-setup.exe / YDesk-Setup-v1.0.1.exe)
// Standalone per-user Windows GUI installer & in-place sync updater:
//  1. Bilingual UI: 简体中文 (zh-CN) / English (en-US), persisted to settings.ini.
//  2. Modular 3-component selection (all 3 recommended & checked by default):
//       - Core & Glass Beautification (~10 MB, required)
//       - Curated PowerToys Suite (~486 MB, optional; auto-detects standalone PowerToys)
//       - System Injection & Shell Enhancements (~7 MB, optional)
//  3. Custom download folder selector on any drive + Windows Defender dual-path exclusion guide
//     (user-chosen download folder + C:\Users\<User>\AppData\Local\Programs\YDesk).
//  4. Automatic download from GitHub Releases (with live progress & streaming SHA-256 verification
//     against SHA256SUMS.txt) or local offline .zip archives.
//  5. In-place sync update preserving 100% of user settings, Dock pins, Apps layout & Start pins.
//  6. Automation / AI Agent CLI flags: --silent, --update, --uninstall, --lang, --download-dir,
//     --no-powertoys, --no-inject, --no-autostart, --no-shortcuts, --package, --repo, --dry-run.
#include <windows.h>
#include <commctrl.h>
#include <commdlg.h>
#include <d2d1.h>
#include <dwrite.h>
#include <dwmapi.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <tlhelp32.h>
#include <urlmon.h>
#include <windowsx.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <string>
#include <thread>
#include <vector>

namespace fs = std::filesystem;

namespace {

constexpr wchar_t kVersion[] = L"1.0.1";
constexpr wchar_t kDefaultRepo[] = L"jclllycf/YDesk";
constexpr UINT WM_SETUP_PROGRESS = WM_APP + 101;
constexpr UINT WM_SETUP_DONE = WM_APP + 102;

enum class Lang { Zh, En };

struct Strings {
    wchar_t const* windowTitle;
    wchar_t const* subtitle;
    wchar_t const* statusDetectedInstalled;
    wchar_t const* statusFreshInstall;
    wchar_t const* ptDetectedTag;
    wchar_t const* compHeader;
    wchar_t const* compCoreTitle;
    wchar_t const* compCoreDesc;
    wchar_t const* compPtTitle;
    wchar_t const* compPtDesc;
    wchar_t const* compPtDescDetected;
    wchar_t const* compInjectTitle;
    wchar_t const* compInjectDesc;
    wchar_t const* downloadDirLabel;
    wchar_t const* btnBrowseDir;
    wchar_t const* btnPickPackage;
    wchar_t const* defenderTitle;
    wchar_t const* defenderPath1Label;
    wchar_t const* defenderPath2Label;
    wchar_t const* btnOpenDefender;
    wchar_t const* btnCopyDownloadPath;
    wchar_t const* btnCopyInstallPath;
    wchar_t const* copiedDownloadToast;
    wchar_t const* copiedInstallToast;
    wchar_t const* srcLocalReady;
    wchar_t const* srcOnlineReady;
    wchar_t const* srcExplicitPkg;
    wchar_t const* optDefaultExperience;
    wchar_t const* optAutostart;
    wchar_t const* optDesktopShortcut;
    wchar_t const* btnInstallSelected;
    wchar_t const* btnReinstallSelected;
    wchar_t const* btnSyncUpdate;
    wchar_t const* btnUninstall;
    wchar_t const* btnClose;
    wchar_t const* btnCancel;
    wchar_t const* notePreserve;
    wchar_t const* stepQueryRelease;
    wchar_t const* stepDownloading;
    wchar_t const* stepVerifying;
    wchar_t const* stepStopping;
    wchar_t const* stepExtracting;
    wchar_t const* stepConfiguring;
    wchar_t const* stepPermissions;
    wchar_t const* stepStarting;
    wchar_t const* stepDoneInstall;
    wchar_t const* stepDoneUpdate;
    wchar_t const* stepDoneUninstall;
    wchar_t const* errNoRelease;
    wchar_t const* errDownloadFailed;
    wchar_t const* errVerifyFailed;
    wchar_t const* errExtractFailed;
    wchar_t const* errCancelled;
    wchar_t const* errNoPackage;
};

constexpr Strings kZh{
    L"Your Desk (YDesk) 安装与更新程序 v1.0.1",
    L"光学液态玻璃 · 悬浮程序坞 · 全屏启动台 · 状态栏 · 模块化组件按需下载",
    L"已检测到本机已安装 YDesk — 支持原地同步更新，保留全部个人布局与设置",
    L"全新安装 — 可自由勾选所需组件，默认推荐全部勾选以获得完整体验",
    L"检测到本机已装 PowerToys",
    L"步骤 1：选择要下载并安装的组件（默认推荐全选）",
    L"核心美化与桌面接管（必选 · 约 10 MB）",
    L"悬浮玻璃 Dock、全屏 Apps 启动台、状态栏、开始菜单、桌面收纳、系统面板玻璃化与设置中心",
    L"精选 PowerToys 效率工具集（可选 · 推荐 · 约 486 MB）",
    L"FancyZones、Peek 预览、取色器、命令面板、文本提取、高级粘贴等（已有原版可取消勾选）",
    L"提示：本机已装 Microsoft PowerToys，如想保留原版请取消勾选以节省空间并避免热键冲突",
    L"系统注入与交互增强组件（可选 · 推荐 · 约 7 MB）",
    L"资源管理器显示文件夹大小、现代文件夹选择器、资源重定向、浏览器滚轮切标签与经典右键菜单",
    L"下载 / 离线包目录：",
    L"选择目录…",
    L"本地 .zip…",
    L"步骤 2：Windows Defender 排除项建议（涉及玻璃挂载与注入，下载前请将以下两目录加入排除项）",
    L"① 下载目录：",
    L"② 安装目录：",
    L"打开安全中心排除项",
    L"复制①下载路径",
    L"复制②安装路径",
    L"已复制①下载目录路径！",
    L"已复制②安装目录路径！",
    L"已检测到本地离线包，将离线部署",
    L"将自动从 GitHub Releases 下载所选组件并校验 SHA-256",
    L"已指定本地包：",
    L"首次安装应用推荐默认配置（更新时自动保留现有个人设置与布局）",
    L"开机自动启动 YDesk（当前用户）",
    L"创建桌面与开始菜单快捷方式",
    L"开始下载并安装所选组件",
    L"安装 / 补充所选组件",
    L"原地同步更新",
    L"卸载并恢复原生桌面",
    L"关闭",
    L"取消",
    L"原地更新说明：无需卸载旧版。程序会自动平滑退出运行中的宿主、仅更新文件，100% 保留你的 Dock 固定项、Apps 收纳布局与个性化设置。",
    L"正在连接 GitHub Releases 获取最新版本与校验清单…",
    L"正在下载组件：",
    L"正在校验 SHA-256 文件完整性：",
    L"正在平滑停止运行中的 YDesk 与后台模块宿主…",
    L"正在解压并部署所选组件到安装目录…",
    L"正在同步语言偏好、组件配置与默认布局…",
    L"正在配置 Windows 外壳与输入法宿主（AppContainer）只读访问权限…",
    L"正在启动 Your Desk (YDesk)…",
    L"安装完成！Your Desk (YDesk) 已启动并应用你的语言与组件选择。",
    L"同步更新完成！个人布局与设置均已保留，新版 YDesk 已启动。",
    L"YDesk 已卸载，Windows 原生任务栏与桌面已恢复（个人数据保留在 %LOCALAPPDATA%\\YDesk）。",
    L"无法连接 GitHub Releases 或未找到发布清单。请检查网络，或手动下载离线包放到下载目录。",
    L"组件下载失败（可能被网络中断或 Windows Defender 拦截）。请确认已将下载目录加入排除项后重试。",
    L"SHA-256 校验未通过，已自动删除损坏文件并中止安装。",
    L"解压安装包失败，请检查磁盘空间或确认安装目录未被杀毒软件拦截。",
    L"已取消当前操作。",
    L"未找到可用的离线包，且未能从 GitHub 拉取所选组件。"
};

constexpr Strings kEn{
    L"Your Desk (YDesk) Setup & Sync Updater v1.0.1",
    L"Optical Liquid Glass · Floating Dock · Fullscreen Apps · Status Bar · Modular Suite",
    L"Existing YDesk detected — supports in-place sync updates preserving all layouts & settings",
    L"Fresh install — pick the components you need (all 3 recommended & checked by default)",
    L"PowerToys Detected",
    L"Step 1: Choose Components to Download & Install (All 3 Recommended)",
    L"Core & Glass Beautification (Required · ~10 MB)",
    L"Floating glass Dock, fullscreen Apps, status bar, Start menu, desktop shelf, Windows glass & Settings",
    L"Curated PowerToys Suite (Optional · Recommended · ~486 MB)",
    L"FancyZones, Peek, Color Picker, Command Palette, Text Extractor, Advanced Paste (skip if installed)",
    L"Standalone PowerToys detected — uncheck to keep your existing install & avoid hotkey conflicts",
    L"System Injection & Shell Enhancements (Optional · Recommended · ~7 MB)",
    L"Explorer folder sizes, modern folder picker, resource redirect, browser tab wheel & classic menu",
    L"Download / Cache Folder:",
    L"Browse…",
    L"Local .zip…",
    L"Step 2: Windows Defender Exclusions (Glass & injection may trigger alerts; add both paths first)",
    L"1. Download folder: ",
    L"2. Install folder:  ",
    L"Open Defender Exclusions",
    L"Copy Download Path",
    L"Copy Install Path",
    L"Copied download folder path!",
    L"Copied install folder path!",
    L"Local archives ready (offline mode)",
    L"Will download selected components from GitHub Releases & verify SHA-256",
    L"Selected local archive: ",
    L"Apply curated experience defaults on fresh install (existing user settings are always preserved)",
    L"Start YDesk at Windows sign-in (HKCU)",
    L"Create Desktop & Start Menu shortcuts",
    L"Download & Install Selected",
    L"Install / Repair Selected",
    L"Sync Update In-Place",
    L"Uninstall & Restore Windows",
    L"Close",
    L"Cancel",
    L"In-Place Update: No need to uninstall previous versions. Setup stops active hosts cleanly, updates binaries in place, and preserves 100% of your Dock pins, Apps collections, and preferences.",
    L"Querying GitHub Releases for latest version & checksums…",
    L"Downloading component: ",
    L"Verifying SHA-256 checksum: ",
    L"Gracefully stopping running YDesk and module hosts…",
    L"Extracting selected components to install directory…",
    L"Applying language, component defaults & curated layout…",
    L"Configuring read-only AppContainer ACLs for Windows shell & input hosts…",
    L"Launching Your Desk (YDesk)…",
    L"Installation complete! Your Desk (YDesk) is now running with your selected components.",
    L"In-place sync update complete! Your layouts & settings were preserved and YDesk is running.",
    L"YDesk uninstalled and native Windows taskbar restored (user data kept in %LOCALAPPDATA%\\YDesk).",
    L"Could not reach GitHub Releases or release manifest. Check network or place local .zip files in the folder.",
    L"Download failed (network error or blocked by Windows Defender). Add the download folder to Exclusions and retry.",
    L"SHA-256 verification failed. The file was removed and installation was aborted for safety.",
    L"Archive extraction failed. Check disk space or verify the install folder is excluded in Windows Defender.",
    L"Operation cancelled.",
    L"No matching local archive found and online download could not complete."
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

// Streaming SHA-256 via bcrypt.dll (safe for 500+ MB files without allocating full file in RAM).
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
        std::string name = LowerAscii(line.substr(namePos));
        map[name] = hash;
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

// Component 1 (Core & Glass Beautification) curated defaults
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

// Component 2 (Curated PowerToys Suite) defaults — ONLY applied if user selected PowerToys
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

// Component 3 (System Injection & Shell Enhancements) defaults — ONLY applied if user selected Inject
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
        if (existing[0] == L'\x1') {
            WritePrivateProfileStringW(item.section, item.key, item.value, ini.c_str());
        }
    }
}

void ApplyLanguageAndPreset(Lang lang, bool applyCurated, bool withPowerToys, bool withInject) {
    std::wstring ini = SettingsIniPath();
    EnsureIniFile(ini);
    WritePrivateProfileStringW(L"ui", L"language", lang == Lang::Zh ? L"zh-CN" : L"en-US", ini.c_str());
    if (applyCurated) {
        SeedIniIfMissing(ini, kCoreDefaults);
        if (withPowerToys) SeedIniIfMissing(ini, kPowerToysDefaults);
        if (withInject) SeedIniIfMissing(ini, kInjectDefaults);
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

struct SetupOptions {
    bool updateMode = false;
    bool uninstallMode = false;
    bool silent = false;
    bool dryRun = false;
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

class SetupWindow {
public:
    SetupWindow(HINSTANCE instance, SetupOptions opts)
        : m_instance(instance), m_opts(std::move(opts)), m_lang(m_opts.initialLang),
          m_optPowerToys(m_opts.optPowerToys), m_optInject(m_opts.optInject),
          m_optCurated(m_opts.optCurated), m_optAutostart(m_opts.optAutostart),
          m_optShortcuts(m_opts.optShortcuts), m_explicitPkg(m_opts.explicitPkg),
          m_downloadDir(m_opts.downloadDir), m_repo(m_opts.repo) {
        DetectEnvironment();
    }

    int Run() {
        if (m_opts.dryRun) {
            PrintDryRunJson();
            return 0;
        }
        if (m_opts.silent) {
            bool ok = ExecuteWork(nullptr, m_opts.uninstallMode, m_opts.updateMode && !m_explicitPkg.empty());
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
            if (auto fn = reinterpret_cast<GetDpiForMonitorFn>(reinterpret_cast<void*>(GetProcAddress(shcore, "GetDpiForMonitor"))))
                fn(mon, 0, &dpiX, &dpiY);
            FreeLibrary(shcore);
        }
        m_scale = std::max(1.0f, dpiX / 96.0f);
        DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
        RECT wr{0, 0, static_cast<LONG>(std::round(780 * m_scale)), static_cast<LONG>(std::round(620 * m_scale))};
        AdjustWindowRectEx(&wr, style, FALSE, WS_EX_APPWINDOW);
        int w = wr.right - wr.left;
        int h = wr.bottom - wr.top;
        int x = mi.rcWork.left + std::max<int>(0, (mi.rcWork.right - mi.rcWork.left - w) / 2);
        int y = mi.rcWork.top + std::max<int>(0, (mi.rcWork.bottom - mi.rcWork.top - h) / 2);

        m_hwnd = CreateWindowExW(WS_EX_APPWINDOW, wc.lpszClassName, Text().windowTitle, style,
                                 x, y, w, h, nullptr, nullptr, m_instance, this);
        if (!m_hwnd) return 1;

        BOOL dark = TRUE;
        DwmSetWindowAttribute(m_hwnd, 20, &dark, sizeof(dark));
        DWORD corner = 2;
        DwmSetWindowAttribute(m_hwnd, 33, &corner, sizeof(corner));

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
    SetupOptions m_opts;
    HWND m_hwnd{};
    ID2D1Factory* m_d2d{};
    IDWriteFactory* m_dwrite{};
    ID2D1HwndRenderTarget* m_rt{};
    float m_scale = 1.0f;

    Lang m_lang = Lang::Zh;
    bool m_installed = false;
    bool m_hadPreferences = false;
    bool m_standalonePowerToys = false;
    std::wstring m_standalonePtVersion;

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

    bool m_busy = false;
    bool m_finished = false;
    bool m_failed = false;
    std::atomic<bool> m_cancel{false};
    float m_progress = 0.0f;
    std::wstring m_statusLine;
    ULONGLONG m_copiedUntil = 0;
    std::wstring m_copiedMsg;
    int m_hoverId = 0;
    std::vector<ButtonHit> m_hits;

    Strings const& Text() const { return m_lang == Lang::Zh ? kZh : kEn; }

    std::wstring ActiveRepo() const {
        if (!m_repo.empty()) return m_repo;
        wchar_t buf[128]{};
        GetPrivateProfileStringW(L"update", L"repo", L"", buf, ARRAYSIZE(buf), SettingsIniPath().c_str());
        if (buf[0]) return buf;
        return kDefaultRepo;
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
        m_standalonePowerToys = DetectStandalonePowerToys(&m_standalonePtVersion);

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
                std::wstring ext = LowerWide(entry.path().extension().wstring());
                if (ext != L".zip") continue;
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
        if (!m_localFullPkg.empty()) return true;
        if (!m_stagedDir.empty()) return true;
        bool coreOk = !m_localCorePkg.empty();
        bool ptOk = !m_optPowerToys || !m_localPtPkg.empty();
        bool injOk = !m_optInject || !m_localInjectPkg.empty();
        return coreOk && ptOk && injOk;
    }

    std::wstring PackageSourceSummary() const {
        auto const& t = Text();
        if (!m_explicitPkg.empty() && FileExists(m_explicitPkg))
            return std::wstring(t.srcExplicitPkg) + fs::path(m_explicitPkg).filename().wstring();
        if (HasAllLocalForSelection()) return t.srcLocalReady;
        return t.srcOnlineReady;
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

    void PickDownloadFolderDialog() {
        IFileOpenDialog* dlg = nullptr;
        if (SUCCEEDED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dlg))) && dlg) {
            DWORD opts = 0;
            dlg->GetOptions(&opts);
            dlg->SetOptions(opts | FOS_PICKFOLDERS | FOS_PATHMUSTEXIST | FOS_FORCEFILESYSTEM);
            dlg->SetTitle(m_lang == Lang::Zh ? L"选择下载与离线包保存目录（建议已加入 Defender 排除项的目录）"
                                             : L"Choose Download & Cache Folder (recommended: Defender-excluded folder)");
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
                        ScanLocalArchives();
                        InvalidateRect(m_hwnd, nullptr, FALSE);
                    }
                    item->Release();
                }
            }
            dlg->Release();
        }
    }

    void PickPackageDialog() {
        wchar_t file[MAX_PATH]{};
        OPENFILENAMEW ofn{sizeof(ofn)};
        ofn.hwndOwner = m_hwnd;
        ofn.lpstrFilter = L"YDesk Package (*.zip)\0*.zip\0All Files (*.*)\0*.*\0";
        ofn.lpstrFile = file;
        ofn.nMaxFile = MAX_PATH;
        ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST;
        ofn.lpstrTitle = m_lang == Lang::Zh ? L"选择本地 YDesk 安装包或更新包 (.zip)" : L"Select Local YDesk Setup or Update Package (.zip)";
        if (GetOpenFileNameW(&ofn)) {
            m_explicitPkg = file;
            InvalidateRect(m_hwnd, nullptr, FALSE);
        }
    }

    bool QueryLatestRelease(ReleaseAssets& out, std::wstring const& cacheDir) {
        std::wstring api = L"https://api.github.com/repos/" + ActiveRepo() + L"/releases/latest?t=" + std::to_wstring(GetTickCount64());
        std::wstring jsonPath = cacheDir + L"\\ydesk-latest.json";
        if (!DownloadUrlToFile(api, jsonPath, m_cancel)) return false;
        std::string json = ReadSmallFile(jsonPath);
        DeleteFileW(jsonPath.c_str());
        if (json.empty()) return false;

        auto tagAt = json.find("\"tag_name\"");
        if (tagAt != std::string::npos) {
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
                               float pctStart, float pctSpan, std::wstring& outPath) {
        auto const& t = Text();
        std::wstring name = SafeAssetFilename(url);
        if (name.empty()) return false;
        std::wstring dest = dir + L"\\" + name;
        std::string lowerName = LowerAscii(std::string(name.begin(), name.end()));
        auto sumIt = sums.find(lowerName);

        // Reuse already-downloaded file in user's download folder if its SHA-256 matches!
        if (FileExists(dest) && sumIt != sums.end()) {
            m_statusLine = std::wstring(t.stepVerifying) + name;
            m_progress = pctStart;
            if (notifyHwnd) PostMessageW(notifyHwnd, WM_SETUP_PROGRESS, 0, 0);
            if (ComputeFileSha256(dest) == sumIt->second) {
                outPath = dest;
                return true;
            }
            DeleteFileW(dest.c_str());
        }

        ULONGLONG lastUi = 0;
        bool ok = DownloadUrlToFile(url, dest, m_cancel, [&](ULONG cur, ULONG total) {
            ULONGLONG now = GetTickCount64();
            if (now - lastUi < 120 && cur < total) return;
            lastUi = now;
            float frac = (total > 0) ? std::clamp(static_cast<float>(cur) / static_cast<float>(total), 0.0f, 1.0f) : 0.0f;
            m_progress = pctStart + pctSpan * frac;
            wchar_t extra[96]{};
            if (total > 0) {
                swprintf_s(extra, L" (%.1f / %.1f MB)", cur / 1048576.0, total / 1048576.0);
            } else if (cur > 0) {
                swprintf_s(extra, L" (%.1f MB)", cur / 1048576.0);
            }
            m_statusLine = std::wstring(t.stepDownloading) + name + extra;
            if (notifyHwnd) PostMessageW(notifyHwnd, WM_SETUP_PROGRESS, 0, 0);
        });
        if (!ok) return false;

        if (sumIt != sums.end()) {
            m_statusLine = std::wstring(t.stepVerifying) + name;
            m_progress = pctStart + pctSpan;
            if (notifyHwnd) PostMessageW(notifyHwnd, WM_SETUP_PROGRESS, 0, 0);
            std::string got = ComputeFileSha256(dest);
            if (got != sumIt->second) {
                DeleteFileW(dest.c_str());
                m_statusLine = t.errVerifyFailed;
                m_failed = true;
                if (notifyHwnd) PostMessageW(notifyHwnd, WM_SETUP_PROGRESS, 0, 0);
                return false;
            }
        }
        outPath = dest;
        return true;
    }

    bool ExecuteWork(HWND notifyHwnd, bool uninstall, bool syncUpdateOnly) {
        auto report = [&](float frac, std::wstring const& msg) {
            m_progress = std::clamp(frac, 0.0f, 1.0f);
            m_statusLine = msg;
            if (notifyHwnd) PostMessageW(notifyHwnd, WM_SETUP_PROGRESS, 0, 0);
        };

        std::wstring dest = InstallDir();
        std::wstring data = DataDir();
        auto const& t = Text();
        m_failed = false;

        if (uninstall) {
            report(0.15f, t.stepStopping);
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
            report(0.60f, t.stepConfiguring);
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
            report(1.0f, t.stepDoneUninstall);
            return true;
        }

        // Resolve archives to deploy (explicit local zip, local modular zips, or GitHub Releases download)
        std::vector<std::wstring> archivesToExtract;
        bool useStagedCopy = false;

        if (!m_explicitPkg.empty() && FileExists(m_explicitPkg)) {
            archivesToExtract.push_back(m_explicitPkg);
        } else {
            ScanLocalArchives();
            std::wstring dlDir = m_downloadDir;
            std::error_code ec;
            fs::create_directories(dlDir, ec);

            if (syncUpdateOnly && !m_localUpdatePkg.empty()) {
                archivesToExtract.push_back(m_localUpdatePkg);
            } else if (!syncUpdateOnly && !m_localFullPkg.empty() && m_optPowerToys && m_optInject) {
                archivesToExtract.push_back(m_localFullPkg);
            } else if (!syncUpdateOnly && !m_stagedDir.empty()) {
                useStagedCopy = true;
            } else {
                // Modular mode: gather local zips first, download missing ones from GitHub Releases
                bool needCore = true;
                bool needPt = !syncUpdateOnly && m_optPowerToys;
                bool needInject = (!syncUpdateOnly && m_optInject) || (syncUpdateOnly && DirExists(dest + L"\\Modules\\Inject"));

                std::wstring coreZip = m_localCorePkg;
                std::wstring ptZip = needPt ? m_localPtPkg : L"";
                std::wstring injZip = needInject ? m_localInjectPkg : L"";
                std::wstring updZip = syncUpdateOnly ? m_localUpdatePkg : L"";

                bool needRemote = syncUpdateOnly ? updZip.empty()
                                                 : (coreZip.empty() || (needPt && ptZip.empty()) || (needInject && injZip.empty()));
                if (needRemote) {
                    report(0.05f, t.stepQueryRelease);
                    ReleaseAssets assets;
                    if (!QueryLatestRelease(assets, dlDir)) {
                        if (m_cancel.load()) { report(0.0f, t.errCancelled); m_failed = true; return false; }
                        report(0.0f, t.errNoRelease);
                        m_failed = true;
                        return false;
                    }
                    std::map<std::string, std::string> sums;
                    if (!assets.sumsUrl.empty()) {
                        std::wstring sumsPath = dlDir + L"\\SHA256SUMS.txt";
                        if (DownloadUrlToFile(assets.sumsUrl, sumsPath, m_cancel)) {
                            sums = ParseSha256Sums(ReadSmallFile(sumsPath));
                        }
                    }
                    if (m_cancel.load()) { report(0.0f, t.errCancelled); m_failed = true; return false; }

                    if (syncUpdateOnly) {
                        std::wstring targetUrl = !assets.updateUrl.empty() ? assets.updateUrl : assets.coreUrl;
                        if (targetUrl.empty() || !VerifyOrDownloadAsset(notifyHwnd, targetUrl, dlDir, sums, 0.08f, 0.44f, updZip)) {
                            if (!m_failed) report(0.0f, m_cancel.load() ? t.errCancelled : t.errDownloadFailed);
                            m_failed = true;
                            return false;
                        }
                    } else {
                        if (coreZip.empty()) {
                            std::wstring url = !assets.coreUrl.empty() ? assets.coreUrl : (!assets.fullUrl.empty() ? assets.fullUrl : assets.updateUrl);
                            if (url.empty() || !VerifyOrDownloadAsset(notifyHwnd, url, dlDir, sums, 0.08f, 0.14f, coreZip)) {
                                if (!m_failed) report(0.0f, m_cancel.load() ? t.errCancelled : t.errDownloadFailed);
                                m_failed = true;
                                return false;
                            }
                        }
                        if (needPt && ptZip.empty() && !assets.powerToysUrl.empty()) {
                            if (!VerifyOrDownloadAsset(notifyHwnd, assets.powerToysUrl, dlDir, sums, 0.22f, 0.24f, ptZip)) {
                                if (!m_failed) report(0.0f, m_cancel.load() ? t.errCancelled : t.errDownloadFailed);
                                m_failed = true;
                                return false;
                            }
                        }
                        if (needInject && injZip.empty() && !assets.injectUrl.empty()) {
                            if (!VerifyOrDownloadAsset(notifyHwnd, assets.injectUrl, dlDir, sums, 0.46f, 0.08f, injZip)) {
                                if (!m_failed) report(0.0f, m_cancel.load() ? t.errCancelled : t.errDownloadFailed);
                                m_failed = true;
                                return false;
                            }
                        }
                    }
                }

                if (syncUpdateOnly && !updZip.empty()) {
                    archivesToExtract.push_back(updZip);
                } else {
                    if (needCore && !coreZip.empty()) archivesToExtract.push_back(coreZip);
                    if (needPt && !ptZip.empty()) archivesToExtract.push_back(ptZip);
                    if (needInject && !injZip.empty()) archivesToExtract.push_back(injZip);
                }
            }
        }

        bool hasSelfCopy = FileExists(SelfDir() + L"\\ydesk.exe") && (_wcsicmp(SelfDir().c_str(), dest.c_str()) != 0);
        if (archivesToExtract.empty() && !useStagedCopy && !hasSelfCopy && !m_installed) {
            report(0.0f, t.errNoPackage);
            m_failed = true;
            return false;
        }
        if (m_cancel.load()) { report(0.0f, t.errCancelled); m_failed = true; return false; }

        report(0.56f, t.stepStopping);
        StopRunningYDeskProcesses(dest);

        bool hadPtBefore = DirExists(dest + L"\\Modules\\PowerToys");
        bool hadInjBefore = DirExists(dest + L"\\Modules\\Inject");

        report(0.62f, t.stepExtracting);
        fs::create_directories(dest);
        PrepareInUseFilesForOverwrite(dest);

        if (!archivesToExtract.empty()) {
            float step = 0.20f / static_cast<float>(archivesToExtract.size());
            for (size_t i = 0; i < archivesToExtract.size(); ++i) {
                auto const& zip = archivesToExtract[i];
                report(0.62f + step * static_cast<float>(i), std::wstring(t.stepExtracting) + L" " + fs::path(zip).filename().wstring());
                if (!ExtractArchive(zip, dest)) {
                    report(0.0f, t.errExtractFailed);
                    m_failed = true;
                    return false;
                }
            }
        } else if (useStagedCopy) {
            std::wstring psCopy = L"robocopy " + PsQuote(m_stagedDir) + L" " + PsQuote(dest) + L" /E /R:1 /W:1 /NFL /NDL /NJH /NJS /NP | Out-Null; exit 0";
            RunHiddenPowerShell(psCopy);
        } else if (hasSelfCopy) {
            std::wstring psCopy = L"robocopy " + PsQuote(SelfDir()) + L" " + PsQuote(dest) + L" /E /R:1 /W:1 /NFL /NDL /NJH /NJS /NP | Out-Null; exit 0";
            RunHiddenPowerShell(psCopy);
        }

        // Keep installed ydesk-setup.exe current so Ydesk Settings can call it for in-place updates
        std::wstring installedSetup = dest + L"\\ydesk-setup.exe";
        if (_wcsicmp(SelfPath().c_str(), installedSetup.c_str()) != 0) {
            CopyFileW(SelfPath().c_str(), installedSetup.c_str(), FALSE);
        }

        report(0.84f, t.stepConfiguring);
        bool freshSeed = m_optCurated && !m_installed && !m_hadPreferences;
        bool seedPt = m_optPowerToys && (freshSeed || (m_optCurated && !hadPtBefore && DirExists(dest + L"\\Modules\\PowerToys")));
        bool seedInj = m_optInject && (freshSeed || (m_optCurated && !hadInjBefore && DirExists(dest + L"\\Modules\\Inject")));
        {
            std::wstring ini = SettingsIniPath();
            EnsureIniFile(ini);
            WritePrivateProfileStringW(L"ui", L"language", m_lang == Lang::Zh ? L"zh-CN" : L"en-US", ini.c_str());
            if (freshSeed) SeedIniIfMissing(ini, kCoreDefaults);
            if (seedPt) SeedIniIfMissing(ini, kPowerToysDefaults);
            if (seedInj) SeedIniIfMissing(ini, kInjectDefaults);
            WritePrivateProfileStringW(nullptr, nullptr, nullptr, ini.c_str());
        }

        // Seed DefaultProfile files ONLY if the user does not already have them in %LOCALAPPDATA%\YDesk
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

        report(0.90f, t.stepPermissions);
        std::wstring ptInstalledFlag = DirExists(dest + L"\\Modules\\PowerToys") ? L"$true" : L"$false";
        std::wstring injInstalledFlag = DirExists(dest + L"\\Modules\\Inject") ? L"$true" : L"$false";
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
                   L"  [ordered]@{ version = $version; installedAt = (Get-Date).ToString('s'); language = '" + std::wstring(m_lang == Lang::Zh ? L"zh-CN" : L"en-US") + L"'; program = $dest; downloadDir = " + PsQuote(m_downloadDir) + L"; components = [ordered]@{ core = $true; powertoys = " + ptInstalledFlag + L"; inject = " + injInstalledFlag + L" }; sha256 = (Get-FileHash $exe).Hash } | ConvertTo-Json -Depth 4 | Out-File -LiteralPath $journal -Encoding utf8 "
                   L"};";
        RunHiddenPowerShell(psSetup);

        std::wstring ydeskExe = dest + L"\\ydesk.exe";
        if (FileExists(ydeskExe)) {
            report(0.96f, t.stepStarting);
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
        report(1.0f, wasInstalled ? t.stepDoneUpdate : t.stepDoneInstall);
        return true;
    }

    void StartWorker(bool uninstall, bool syncUpdateOnly) {
        if (m_busy) return;
        m_busy = true;
        m_finished = false;
        m_failed = false;
        m_cancel = false;
        m_progress = 0.03f;
        InvalidateRect(m_hwnd, nullptr, FALSE);
        HWND hwnd = m_hwnd;
        std::thread([this, hwnd, uninstall, syncUpdateOnly] {
            bool com = SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED));
            bool ok = ExecuteWork(hwnd, uninstall, syncUpdateOnly);
            if (com) CoUninitialize();
            PostMessageW(hwnd, WM_SETUP_DONE, ok ? 1 : 0, 0);
        }).detach();
    }

    void DrawTextBlock(std::wstring const& text, D2D1_RECT_F rect, float size, D2D1_COLOR_F color, bool bold = false,
                       DWRITE_TEXT_ALIGNMENT align = DWRITE_TEXT_ALIGNMENT_LEADING, bool monospace = false) {
        if (!m_rt || !m_dwrite || text.empty()) return;
        wchar_t const* font = monospace ? L"Consolas" : ((m_lang == Lang::Zh) ? L"Microsoft YaHei UI" : L"Segoe UI Variable Text");
        IDWriteTextFormat* fmt = nullptr;
        if (FAILED(m_dwrite->CreateTextFormat(font, nullptr, bold ? DWRITE_FONT_WEIGHT_SEMI_BOLD : DWRITE_FONT_WEIGHT_NORMAL,
                                              DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, size, L"", &fmt)))
            return;
        fmt->SetTextAlignment(align);
        fmt->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        DWRITE_TRIMMING trim{DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0};
        IDWriteInlineObject* ellipsis = nullptr;
        if (SUCCEEDED(m_dwrite->CreateEllipsisTrimmingSign(fmt, &ellipsis)) && ellipsis) {
            fmt->SetTrimming(&trim, ellipsis);
        }
        ID2D1SolidColorBrush* brush = nullptr;
        m_rt->CreateSolidColorBrush(color, &brush);
        if (brush) {
            m_rt->DrawTextW(text.c_str(), static_cast<UINT32>(text.size()), fmt, rect, brush, D2D1_DRAW_TEXT_OPTIONS_CLIP);
            brush->Release();
        }
        if (ellipsis) ellipsis->Release();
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
        m_rt->Clear(D2D1::ColorF(0x0D121B));

        auto const& t = Text();
        float W = (rc.right - rc.left) / m_scale;

        auto drawPill = [&](int id, wchar_t const* label, float l, float top, float r, float b,
                            bool selected, bool accent = false, bool enabled = true, bool warn = false) {
            bool hot = (m_hoverId == id) && enabled;
            D2D1_COLOR_F fill = !enabled ? D2D1::ColorF(0x1B2330, 0.50f)
                              : selected ? D2D1::ColorF(0x0A84FF, 0.95f)
                              : accent   ? D2D1::ColorF(0x0A84FF, hot ? 1.0f : 0.90f)
                              : warn     ? D2D1::ColorF(0x3A2D18, hot ? 0.95f : 0.80f)
                                         : D2D1::ColorF(0x232F43, hot ? 0.96f : 0.78f);
            D2D1_COLOR_F border = (selected || accent) ? D2D1::ColorF(0x66B2FF, 0.48f)
                                : warn                 ? D2D1::ColorF(0xF5B841, 0.45f)
                                                       : D2D1::ColorF(0xFFFFFF, hot ? 0.28f : 0.12f);
            FillRounded({l, top, r, b}, 9, fill, border);
            DrawTextBlock(label, {l + 6, top, r - 6, b}, 12.2f,
                          D2D1::ColorF(warn ? 0xFFD98A : 0xFFFFFF, enabled ? 0.98f : 0.42f),
                          selected || accent, DWRITE_TEXT_ALIGNMENT_CENTER);
            m_hits.push_back({{l, top, r, b}, id, enabled});
        };

        // 1. Header Card + Language Switcher
        FillRounded({16, 12, W - 16, 68}, 14, D2D1::ColorF(0x162030, 0.96f), D2D1::ColorF(0xFFFFFF, 0.12f));
        FillRounded({28, 22, 64, 58}, 10, D2D1::ColorF(0x0A84FF, 0.92f));
        DrawTextBlock(L"Y", {28, 22, 64, 58}, 21, D2D1::ColorF(0xFFFFFF), true, DWRITE_TEXT_ALIGNMENT_CENTER);
        DrawTextBlock(t.windowTitle, {76, 17, W - 260, 41}, 16.0f, D2D1::ColorF(0xFFFFFF), true);
        DrawTextBlock(t.subtitle, {76, 41, W - 260, 62}, 11.3f, D2D1::ColorF(0xA8B9D4));
        drawPill(1, L"简体中文", W - 240, 24, W - 138, 54, m_lang == Lang::Zh, false, !m_busy);
        drawPill(2, L"English", W - 130, 24, W - 28, 54, m_lang == Lang::En, false, !m_busy);

        // 2. Environment Status Strip
        FillRounded({16, 74, W - 16, 102}, 10, D2D1::ColorF(0x131B28, 0.95f), D2D1::ColorF(0xFFFFFF, 0.08f));
        float statusRight = m_standalonePowerToys ? (W - 188) : (W - 28);
        DrawTextBlock(m_installed ? t.statusDetectedInstalled : t.statusFreshInstall,
                      {28, 75, statusRight, 101}, 11.8f,
                      m_installed ? D2D1::ColorF(0x5CE0A0) : D2D1::ColorF(0x7AB8FF), true);
        if (m_standalonePowerToys) {
            FillRounded({W - 182, 78, W - 24, 98}, 8, D2D1::ColorF(0x3D2E14, 0.92f), D2D1::ColorF(0xF5B841, 0.45f));
            DrawTextBlock(t.ptDetectedTag, {W - 178, 78, W - 28, 98}, 10.8f, D2D1::ColorF(0xFFD98A), true, DWRITE_TEXT_ALIGNMENT_CENTER);
        }

        // 3. Card 1: Modular 3-Component Selection
        FillRounded({16, 108, W - 16, 264}, 14, D2D1::ColorF(0x141C29, 0.96f), D2D1::ColorF(0xFFFFFF, 0.10f));
        DrawTextBlock(t.compHeader, {28, 113, W - 28, 132}, 12.2f, D2D1::ColorF(0xE8F0FC), true);

        auto drawComponent = [&](int id, float y, bool checked, bool locked, wchar_t const* title, wchar_t const* desc, bool amberDesc = false) {
            bool hot = !locked && (m_hoverId == id) && !m_busy;
            D2D1_COLOR_F rowFill = checked ? D2D1::ColorF(0x1A273B, hot ? 0.98f : 0.80f) : D2D1::ColorF(0x121824, hot ? 0.95f : 0.70f);
            D2D1_COLOR_F rowBorder = checked ? D2D1::ColorF(0x0A84FF, hot ? 0.50f : 0.25f) : D2D1::ColorF(0xFFFFFF, hot ? 0.20f : 0.08f);
            FillRounded({26, y, W - 26, y + 39}, 9, rowFill, rowBorder);
            D2D1_COLOR_F boxFill = locked ? D2D1::ColorF(0x2D7A56) : (checked ? D2D1::ColorF(0x0A84FF) : D2D1::ColorF(0x243044));
            FillRounded({36, y + 10, 54, y + 28}, 5, boxFill, D2D1::ColorF(0xFFFFFF, 0.25f));
            if (checked) DrawTextBlock(L"✓", {36, y + 9, 54, y + 28}, 12.5f, D2D1::ColorF(0xFFFFFF), true, DWRITE_TEXT_ALIGNMENT_CENTER);
            DrawTextBlock(title, {64, y + 2, W - 36, y + 20}, 12.2f, D2D1::ColorF(0xF2F6FC), true);
            DrawTextBlock(desc, {64, y + 19, W - 36, y + 37}, 10.9f, amberDesc ? D2D1::ColorF(0xFFD27A) : D2D1::ColorF(0x9EB0CC));
            if (!locked) m_hits.push_back({{26, y, W - 26, y + 39}, id, !m_busy});
        };

        drawComponent(100, 134, true, true, t.compCoreTitle, t.compCoreDesc);
        drawComponent(101, 177, m_optPowerToys, false, t.compPtTitle,
                      m_standalonePowerToys ? t.compPtDescDetected : t.compPtDesc, m_standalonePowerToys);
        drawComponent(102, 220, m_optInject, false, t.compInjectTitle, t.compInjectDesc);

        // 4. Card 2: Download Folder & Windows Defender Exclusion Guide
        FillRounded({16, 272, W - 16, 418}, 14, D2D1::ColorF(0x141C29, 0.96f), D2D1::ColorF(0xFFFFFF, 0.10f));
        DrawTextBlock(t.downloadDirLabel, {28, 280, 160, 306}, 12.0f, D2D1::ColorF(0xDCE6F7), true);
        FillRounded({162, 280, W - 216, 306}, 7, D2D1::ColorF(0x0D131D), D2D1::ColorF(0xFFFFFF, 0.14f));
        DrawTextBlock(m_downloadDir, {170, 280, W - 224, 306}, 11.2f, D2D1::ColorF(0xCFE0FA), false, DWRITE_TEXT_ALIGNMENT_LEADING, true);
        drawPill(30, t.btnBrowseDir, W - 208, 280, W - 120, 306, false, false, !m_busy);
        drawPill(3, t.btnPickPackage, W - 112, 280, W - 26, 306, false, false, !m_busy);

        DrawTextBlock(t.defenderTitle, {28, 312, W - 28, 330}, 11.4f, D2D1::ColorF(0xF7C96B), true);
        FillRounded({26, 333, W - 26, 374}, 8, D2D1::ColorF(0x0C1119), D2D1::ColorF(0xF5B841, 0.25f));
        DrawTextBlock(std::wstring(t.defenderPath1Label) + m_downloadDir, {34, 335, W - 34, 353}, 11.0f, D2D1::ColorF(0xD8E6FA), false, DWRITE_TEXT_ALIGNMENT_LEADING, true);
        DrawTextBlock(std::wstring(t.defenderPath2Label) + InstallDir(), {34, 354, W - 34, 372}, 11.0f, D2D1::ColorF(0xD8E6FA), false, DWRITE_TEXT_ALIGNMENT_LEADING, true);

        drawPill(31, t.btnOpenDefender, 26, 381, 208, 409, false, false, true, true);
        drawPill(32, t.btnCopyDownloadPath, 216, 381, 362, 409, false, false, true);
        drawPill(33, t.btnCopyInstallPath, 370, 381, 508, 409, false, false, true);
        bool showCopied = GetTickCount64() < m_copiedUntil;
        DrawTextBlock(showCopied ? m_copiedMsg : PackageSourceSummary(),
                      {518, 381, W - 26, 409}, 10.8f,
                      showCopied ? D2D1::ColorF(0x5CE0A0) : D2D1::ColorF(0x9BB1CF), showCopied);

        // 5. Card 3: Install Preferences
        FillRounded({16, 426, W - 16, 502}, 14, D2D1::ColorF(0x141C29, 0.96f), D2D1::ColorF(0xFFFFFF, 0.10f));
        auto drawCheck = [&](int id, float l, float y, float r, bool checked, wchar_t const* text) {
            bool hot = (m_hoverId == id) && !m_busy;
            FillRounded({l, y + 4, l + 18, y + 22}, 5, checked ? D2D1::ColorF(0x0A84FF) : D2D1::ColorF(0x243044),
                        D2D1::ColorF(0xFFFFFF, hot ? 0.35f : 0.18f));
            if (checked) DrawTextBlock(L"✓", {l, y + 3, l + 18, y + 22}, 12.0f, D2D1::ColorF(0xFFFFFF), true, DWRITE_TEXT_ALIGNMENT_CENTER);
            DrawTextBlock(text, {l + 26, y, r, y + 26}, 11.8f, D2D1::ColorF(0xDCE4F2));
            m_hits.push_back({{l, y, r, y + 26}, id, !m_busy});
        };
        drawCheck(10, 28, 434, W - 28, m_optCurated, t.optDefaultExperience);
        drawCheck(11, 28, 466, W * 0.50f, m_optAutostart, t.optAutostart);
        drawCheck(12, W * 0.52f, 466, W - 28, m_optShortcuts, t.optDesktopShortcut);

        // 6. Progress / Info Bar
        FillRounded({16, 510, W - 16, 562}, 12, D2D1::ColorF(0x111722, 0.96f), D2D1::ColorF(0xFFFFFF, 0.08f));
        if (m_busy || m_finished || !m_statusLine.empty()) {
            float barW = (W - 60) * std::clamp(m_progress, 0.0f, 1.0f);
            FillRounded({30, 519, W - 30, 529}, 5, D2D1::ColorF(0x212D40));
            D2D1_COLOR_F barCol = m_failed ? D2D1::ColorF(0xE85A5A) : (m_finished ? D2D1::ColorF(0x34C759) : D2D1::ColorF(0x0A84FF));
            if (barW > 4) FillRounded({30, 519, 30 + barW, 529}, 5, barCol);
            DrawTextBlock(m_statusLine, {30, 533, W - 30, 557}, 11.8f,
                          m_failed ? D2D1::ColorF(0xFF9A9A) : D2D1::ColorF(0xE4ECF8));
        } else {
            DrawTextBlock(t.notePreserve, {28, 514, W - 28, 558}, 11.2f, D2D1::ColorF(0x98AAC6));
        }

        // 7. Bottom Actions
        if (m_busy) {
            drawPill(24, t.btnCancel, W - 140, 572, W - 16, 608, false, false, true);
        } else if (m_installed) {
            drawPill(22, t.btnUninstall, 16, 572, 194, 608, false, false, true);
            drawPill(21, t.btnReinstallSelected, W - 374, 572, W - 196, 608, false, false, true);
            drawPill(20, t.btnSyncUpdate, W - 186, 572, W - 16, 608, false, true, true);
        } else {
            drawPill(23, t.btnClose, 16, 572, 118, 608, false, false, true);
            drawPill(21, t.btnInstallSelected, W - 238, 572, W - 16, 608, false, true, true);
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
            ApplyLanguageAndPreset(m_lang, false, m_optPowerToys, m_optInject);
            InvalidateRect(m_hwnd, nullptr, FALSE);
            break;
        case 2:
            m_lang = Lang::En;
            SetWindowTextW(m_hwnd, Text().windowTitle);
            ApplyLanguageAndPreset(m_lang, false, m_optPowerToys, m_optInject);
            InvalidateRect(m_hwnd, nullptr, FALSE);
            break;
        case 3:
            PickPackageDialog();
            break;
        case 30:
            PickDownloadFolderDialog();
            break;
        case 31: {
            // Open Windows Security → Virus & threat protection settings (where Exclusions live)
            auto r = reinterpret_cast<INT_PTR>(ShellExecuteW(m_hwnd, L"open", L"windowsdefender://threatsettings", nullptr, nullptr, SW_SHOWNORMAL));
            if (r <= 32) ShellExecuteW(m_hwnd, L"open", L"ms-settings:windowsdefender", nullptr, nullptr, SW_SHOWNORMAL);
            break;
        }
        case 32: {
            CopyTextToClipboard(m_hwnd, m_downloadDir);
            m_copiedMsg = Text().copiedDownloadToast;
            m_copiedUntil = GetTickCount64() + 3500;
            SetTimer(m_hwnd, 9, 3600, nullptr);
            InvalidateRect(m_hwnd, nullptr, FALSE);
            break;
        }
        case 33: {
            CopyTextToClipboard(m_hwnd, InstallDir());
            m_copiedMsg = Text().copiedInstallToast;
            m_copiedUntil = GetTickCount64() + 3500;
            SetTimer(m_hwnd, 9, 3600, nullptr);
            InvalidateRect(m_hwnd, nullptr, FALSE);
            break;
        }
        case 101:
            m_optPowerToys = !m_optPowerToys;
            InvalidateRect(m_hwnd, nullptr, FALSE);
            break;
        case 102:
            m_optInject = !m_optInject;
            InvalidateRect(m_hwnd, nullptr, FALSE);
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
            StartWorker(false, true);
            break;
        case 21: // Install / Repair Selected Components
            StartWorker(false, false);
            break;
        case 22: // Uninstall
            StartWorker(true, false);
            break;
        case 23:
            PostQuitMessage(0);
            break;
        case 24:
            m_cancel = true;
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
        case WM_TIMER:
            if (wp == 9) { KillTimer(hwnd, 9); InvalidateRect(hwnd, nullptr, FALSE); }
            return 0;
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
            if (!m_finished) m_failed = true;
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        case WM_CLOSE:
            if (m_busy) { m_cancel = true; return 0; }
            DestroyWindow(hwnd);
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
        else if (_wcsicmp(argv[i], L"--dry-run") == 0) {
            opts.dryRun = true;
            if (i + 1 < argc && argv[i + 1][0] != L'-') opts.dryRunFile = argv[++i];
        }
        else if (_wcsicmp(argv[i], L"--no-powertoys") == 0) opts.optPowerToys = false;
        else if (_wcsicmp(argv[i], L"--no-inject") == 0) opts.optInject = false;
        else if (_wcsicmp(argv[i], L"--no-curated") == 0) opts.optCurated = false;
        else if (_wcsicmp(argv[i], L"--no-autostart") == 0) opts.optAutostart = false;
        else if (_wcsicmp(argv[i], L"--no-shortcuts") == 0) opts.optShortcuts = false;
        else if (_wcsicmp(argv[i], L"--lang") == 0 && i + 1 < argc) {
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

    SetupWindow app(instance, std::move(opts));
    int code = app.Run();
    CoUninitialize();
    return code;
}
