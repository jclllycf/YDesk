// User-visible text. English by default; set [ui] language=zh-CN in
// %LOCALAPPDATA%\YDesk\settings.ini for Simplified Chinese.
#pragma once

#include <windows.h>
#include <shlobj.h>

#include <string>

namespace ydesk {

inline constexpr int kAppGroupCount = 10;
inline constexpr int kDesktopGroupCount = 8;

inline constexpr int kWinXCount = 17;

struct UiStrings {
    wchar_t const* start;
    wchar_t const* apps;
    wchar_t const* quickSettings;
    wchar_t const* notifications;
    wchar_t const* search;
    wchar_t const* tabApps;
    wchar_t const* tabDesktop;
    wchar_t const* noMatches;
    wchar_t const* lock;
    wchar_t const* sleep;
    wchar_t const* signOut;
    wchar_t const* restart;
    wchar_t const* shutDown;
    wchar_t const* power;
    // Dock
    wchar_t const* keepInDock;
    wchar_t const* remove;
    wchar_t const* open;
    wchar_t const* newWindow;
    wchar_t const* closeWindow;
    wchar_t const* closeAllWindows;
    wchar_t const* quitYDesk;
    wchar_t const* maximizedApps;
    wchar_t const* shrinkDock;
    wchar_t const* keepDockSize;
    // Menu bar
    wchar_t const* fileExplorer;
    wchar_t const* aboutThisPC;
    wchar_t const* systemSettings;
    wchar_t const* taskbarSettings;
    wchar_t const* taskManager;
    wchar_t const* confirmRestart;
    wchar_t const* confirmShutDown;
    wchar_t const* confirmSignOut;
    // Win+X (Windows' quick link menu), in display order (see WinXItem in dock.h)
    wchar_t const* winX[kWinXCount];
    wchar_t const* shutDownOrSignOut;
    // Apps sections, in display order (see AppGroup in apps_catalog.h)
    wchar_t const* appGroups[kAppGroupCount];
    // Desktop sections, in display order (see DesktopGroup)
    wchar_t const* desktopGroups[kDesktopGroupCount];
    // The menu bar's right-click menu: which tray apps it shows
    wchar_t const* menuBarItems;
    // The menu bar's glass button: how light or dark the glass shows what is behind it
    wchar_t const* glassLook;
    wchar_t const* glassModes[3];  // automatic, light, dark (see GlassMode in adaptive_material.h)
    wchar_t const* hibernate;      // Win+X > Shut down or sign out, when Windows shows it
    // The dock's right end (Downloads, the Recycle Bin, minimized windows)
    wchar_t const* openInExplorer;
    wchar_t const* emptyTrash;
    wchar_t const* restoreWindow;
    // An app's menu: what Windows' taskbar lists for it (its jump list)
    wchar_t const* recentItems;
    wchar_t const* frequentItems;
    wchar_t const* pinnedItems;
    wchar_t const* appTasks;
};

// The material lab (--material-lab) points this at its own, empty settings
// file, so it never reads or writes the installed product's settings.
inline std::wstring& LabSettingsPath() {
    static std::wstring path;
    return path;
}

inline std::wstring SettingsPath() {
    if (!LabSettingsPath().empty()) return LabSettingsPath();
    wchar_t* base = nullptr;
    std::wstring path;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &base))) path = std::wstring(base) + L"\\YDesk\\settings.ini";
    CoTaskMemFree(base);
    return path;
}

// [text] color=white (default) | black: the words and symbols of every YDesk surface (Settings > Appearance).
inline bool BlackInk() {
    static thread_local int cached = -1;
    static thread_local ULONGLONG readAt = 0;
    ULONGLONG now = GetTickCount64();
    if (cached < 0 || now - readAt > 400) {
        wchar_t value[16]{};
        GetPrivateProfileStringW(L"text", L"color", L"white", value, 16, SettingsPath().c_str());
        cached = !wcscmp(value, L"black");
        readAt = now;
    }
    return cached == 1;
}

inline bool ReadToolLanguageChinese() {
    wchar_t language[32]{};
    GetPrivateProfileStringW(L"ui", L"language", L"en-US", language, ARRAYSIZE(language), SettingsPath().c_str());
    return _wcsnicmp(language, L"zh", 2) == 0;
}

// All labels in one render share a language. Outside a render the current setting is read on demand.
class ToolTextLanguageScope {
public:
    ToolTextLanguageScope() : m_previous(s_language) {
        if (s_language < 0) s_language = ReadToolLanguageChinese();
    }
    ~ToolTextLanguageScope() { s_language = m_previous; }
    ToolTextLanguageScope(ToolTextLanguageScope const&) = delete;
    ToolTextLanguageScope& operator=(ToolTextLanguageScope const&) = delete;
    static bool Chinese() { return s_language < 0 ? ReadToolLanguageChinese() : s_language != 0; }
private:
    inline static thread_local int s_language = -1;
    int m_previous;
};

inline wchar_t const* ToolText(wchar_t const* en, wchar_t const* zh) {
    return ToolTextLanguageScope::Chinese() ? zh : en;
}

// Whether YDesk's Start replaces Windows Start ([start] own=1, the default).
inline bool OwnStartEnabled() { return GetPrivateProfileIntW(L"start", L"own", 1, SettingsPath().c_str()) != 0; }

inline UiStrings const& Ui() {
    static UiStrings const english{
        L"Start", L"Apps", L"Quick Settings", L"Notifications", L"Search", L"Apps", L"Desktop", L"No matching items",
        L"Lock", L"Sleep", L"Sign out", L"Restart", L"Shut down", L"Power",
        L"Keep in Dock", L"Remove", L"Open", L"New Window", L"Close Window", L"Close All Windows", L"Quit YDesk",
        L"When an App Is Maximized", L"Shrink the Dock", L"Keep the Dock Size",
        L"File Explorer", L"About This PC", L"Settings", L"Taskbar Settings", L"Task Manager",
        L"Restart the computer now? Unsaved work in open apps may be lost.",
        L"Shut down the computer now? Unsaved work in open apps may be lost.",
        L"Sign out now? Unsaved work in open apps may be lost.",
        {L"Installed apps", L"Mobility Center", L"Power Options", L"Event Viewer", L"System", L"Device Manager", L"Network Connections",
         L"Disk Management", L"Computer Management", L"Terminal", L"Terminal (Admin)", L"Task Manager", L"Settings", L"File Explorer",
         L"Search", L"Run", L"Desktop"},
        L"Shut down or sign out",
        {L"Productivity", L"Internet & Social", L"AI", L"Developer Tools", L"Creative", L"Music & Video", L"Games", L"Utilities",
         L"System", L"Other"},
        {L"Apps & Shortcuts", L"Folders", L"Documents", L"Pictures & Media", L"Archives & Disk Images", L"Scripts", L"Other Files",
         L"System"},
        L"Menu Bar Items",
        L"Glass", {L"Automatic (follows the background)", L"Light", L"Dark"}, L"Hibernate",
        L"Open in File Explorer", L"Empty Recycle Bin", L"Restore", L"Recent", L"Frequent", L"Pinned", L"Tasks"};
    static UiStrings const chinese{
        L"开始", L"应用", L"快速设置", L"通知", L"搜索", L"应用", L"桌面", L"没有找到匹配的项目",
        L"锁定", L"睡眠", L"注销", L"重启", L"关机", L"电源",
        L"在程序坞中保留", L"移除", L"打开", L"新建窗口", L"关闭窗口", L"关闭所有窗口", L"退出 YDesk",
        L"应用最大化时", L"缩小程序坞", L"保持程序坞大小",
        L"文件资源管理器", L"关于本机", L"设置", L"任务栏设置", L"任务管理器",
        L"现在重启电脑吗？打开的应用中未保存的内容可能会丢失。",
        L"现在关机吗？打开的应用中未保存的内容可能会丢失。",
        L"现在注销吗？打开的应用中未保存的内容可能会丢失。",
        {L"已安装的应用", L"移动中心", L"电源选项", L"事件查看器", L"系统", L"设备管理器", L"网络连接", L"磁盘管理", L"计算机管理", L"终端",
         L"终端管理员", L"任务管理器", L"设置", L"文件资源管理器", L"搜索", L"运行", L"桌面"},
        L"关机或注销",
        {L"效率办公", L"网络与社交", L"AI", L"开发工具", L"创意设计", L"音乐与视频", L"游戏", L"实用工具", L"系统", L"其他"},
        {L"应用与快捷方式", L"文件夹", L"文档", L"图片与媒体", L"压缩包与镜像", L"脚本", L"其他文件", L"系统"},
        L"菜单栏项目",
        L"玻璃明暗", {L"自动（随背景）", L"亮", L"暗"}, L"休眠",
        L"在文件资源管理器中打开", L"清空回收站", L"还原", L"最近", L"常用", L"已固定", L"任务"};
    static UiStrings const* chosen = [] {
        wchar_t language[32]{};
        GetPrivateProfileStringW(L"ui", L"language", L"en-US", language, 32, SettingsPath().c_str());
        return _wcsicmp(language, L"zh-CN") == 0 ? &chinese : &english;
    }();
    return *chosen;
}

struct LauncherStrings {
    wchar_t const *desktopApps, *installedApps, *newFolder, *renameFolder, *dissolveFolder,
        *moveOut, *moveInto, *moveEarlier, *moveLater, *renameHint, *saveFailed, *pin, *unpin, *files, *edit, *done, *editHint,
        *sizeShape, *square, *wide, *tall, *large, *sortApps, *nameAscending, *nameDescending, *newest, *oldest, *iconPlates,
        *runAsAdmin, *openLocation, *editLayout;
};
inline LauncherStrings const& LauncherText() {
    static LauncherStrings en{L"Desktop", L"All Apps", L"New collection", L"Rename collection", L"Dissolve collection",
        L"Move to launcher", L"Move into collection", L"Move earlier", L"Move later", L"Collection name (Enter to save, Esc to cancel)",
        L"Could not save this layout. Please try again.", L"Pin to Dock", L"Unpin from Dock", L"Files", L"Edit", L"Done",
        L"Shift-click to select apps. Drag to move them together.",
        L"Size & shape", L"Square · 1 × 1", L"Wide · 2 × 1", L"Tall · 1 × 2", L"Large · 2 × 2",
        L"Sort", L"Name A–Z", L"Name Z–A", L"Date added · newest", L"Date added · oldest", L"Dock-style icon frames",
        L"Run as administrator", L"Show in folder", L"Edit layout"};
    static LauncherStrings zh{L"桌面应用", L"全部软件", L"新建收纳盒", L"重命名收纳盒", L"解散收纳盒",
        L"移出到启动台", L"移入收纳盒", L"向前移动", L"向后移动", L"收纳盒名称（回车保存，Esc 取消）",
        L"布局保存失败，请重试。", L"固定到程序坞", L"从程序坞取消固定", L"Files", L"编辑", L"完成",
        L"按住 Shift 点击可多选应用，拖动可一起移动。",
        L"大小与形状", L"方形 · 1 × 1", L"横向 · 2 × 1", L"纵向 · 1 × 2", L"大方形 · 2 × 2",
        L"排序", L"名称升序", L"名称降序", L"添加时间 · 最新优先", L"添加时间 · 最早优先", L"Dock 样式图标外框",
        L"以管理员身份运行", L"打开所在位置", L"编辑布局"};
    wchar_t language[32]{};
    GetPrivateProfileStringW(L"ui", L"language", L"en-US", language, 32, SettingsPath().c_str());
    return !_wcsicmp(language, L"zh-CN") ? zh : en;
}
}  // namespace ydesk
