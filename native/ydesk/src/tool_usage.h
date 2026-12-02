// How to use every tool, with its default shortcut (shown on the Tools cards and at the top of each tool's page).
// Shortcuts are the originals' defaults; the ones that can be changed are changed on the tool's page.
#pragma once
#include <cwchar>
#include <string>
#include <utility>

namespace ydesk {

struct ToolUsage {
    wchar_t const* id;
    wchar_t const* chord;  // the default shortcut or trigger, short
    wchar_t const* en;
    wchar_t const* zh;
};

inline constexpr ToolUsage kToolUsage[] = {
    {L"awake", L"", L"Open the tool's page and choose a mode: Passive (nothing held), Indefinite (keep the PC awake until you switch it off), Timed (for a number of minutes) or Until a time. The screen can be kept on or allowed to sleep.",
     L"在此页选择模式：被动（不占用任何资源）、长期（一直保持唤醒，直到你关闭）、限时（持续若干分钟）或直到指定时间。屏幕可以保持常亮，也可以允许熄屏。"},
    {L"colorpicker", L"Win+Shift+C", L"Press the shortcut, move the pointer over any pixel and click to pick it; the color is copied in your chosen format. Scroll the wheel to zoom the preview. Open the editor from the tool's page for history and formats.",
     L"按下快捷键，把鼠标移到任意像素上单击即可取色，颜色会按你选择的格式复制。滚轮可缩放预览。历史记录和格式在取色器的编辑器里。"},
    {L"peek", L"Ctrl+Space  ·  Space in Explorer", L"In Explorer, select a file and press Ctrl+Space (or just Space) for a quick preview of images, documents, video and code; press the shortcut or Space again, or Esc, to close it.",
     L"在资源管理器里选中文件，按 Ctrl+Space（或直接按 Space）即可快速预览图片、文档、视频和代码；再按一次快捷键或空格，或按 Esc 关闭。"},
    {L"fancyzones", L"Shift while dragging  ·  Win+Shift+`", L"Hold Shift while dragging a window and drop it into a zone of the active layout. Press Win+Shift+` to open the layout editor and create or pick layouts.",
     L"拖动窗口时按住 Shift，把窗口放进当前布局的某个分区。按 Win+Shift+` 打开布局编辑器，创建或选择布局。"},
    {L"alwaysontop", L"Win+Ctrl+T", L"Focus a window and press the shortcut to pin it above every other window (a colored border shows it is pinned); press it again to unpin. The opacity shortcuts make the pinned window more or less transparent.",
     L"选中一个窗口按下快捷键，它会置于所有窗口之上（出现彩色边框表示已置顶）；再按一次取消。透明度快捷键可调整置顶窗口的透明度。"},
    {L"cropandlock", L"Win+Ctrl+Shift+R / T", L"Focus a window, press the shortcut for Reparent (Win+Ctrl+Shift+R, a cropped live window) or Thumbnail (Win+Ctrl+Shift+T, a small mirror), then drag a rectangle over the part you want to keep.",
     L"选中一个窗口，按快捷键选择“重新设置父窗口”（Win+Ctrl+Shift+R，裁剪后的实时窗口）或“缩略图”（Win+Ctrl+Shift+T，小型镜像），然后拖出要保留的矩形区域。"},
    {L"grabandmove", L"Hold Alt and drag", L"Hold the modifier (Alt) and drag with the left button anywhere inside a window to move it; with the right button to resize it. No shortcut is needed.",
     L"按住修饰键（Alt），在窗口内任意位置按住左键拖动即可移动窗口，按住右键拖动可调整大小，不需要快捷键。"},
    {L"findmymouse", L"Ctrl twice", L"Press the Ctrl key twice quickly; the screen dims and a spotlight shows where the pointer is. Move the mouse or press Esc to dismiss it.",
     L"快速连按两次 Ctrl，屏幕变暗并用聚光圈标出鼠标位置；移动鼠标或按 Esc 即可退出。"},
    {L"mousehighlighter", L"Win+Shift+H", L"Press the shortcut to switch the highlighter on; clicks then show a colored circle (left and right in different colors). Press it again to switch off.",
     L"按下快捷键开启荧光笔，单击时会出现彩色圆圈（左右键颜色不同）；再按一次关闭。"},
    {L"quickaccent", L"Hold a letter + Space / arrows", L"Hold a letter key (for example e), then press Space or the Left/Right arrow keys to pick an accented version (é, è, ê…), and release to type it.",
     L"按住一个字母键（例如 e），再按空格或左右方向键选择带重音的版本（é、è、ê…），松开即输入。"},
    {L"textextractor", L"Win+Shift+T", L"Press the shortcut, drag a rectangle over any text on screen (even in images or videos) and release; the recognized text is copied to the clipboard.",
     L"按下快捷键，在屏幕上拖出一个矩形框住任意文字（图片或视频里的也行），松开后识别出的文字会复制到剪贴板。"},
    {L"advancedpaste", L"Win+Ctrl+Alt+V  ·  Win+Shift+V", L"Copy something, then press Win+Ctrl+Alt+V to paste it as plain text, or Win+Shift+V to open Advanced Paste and choose how to paste (markdown, JSON, an AI rewrite…).",
     L"先复制内容，按 Win+Ctrl+Alt+V 粘贴为纯文本；或按 Win+Shift+V 打开高级粘贴，选择粘贴方式（Markdown、JSON、AI 改写等）。"},
    {L"shortcutguide", L"Win+Shift+/", L"Press the shortcut to see a card of the Windows shortcuts, then press it again or Esc to close it.",
     L"按下快捷键显示 Windows 快捷键速查卡，再按一次或按 Esc 关闭。"},
    {L"measure", L"Win+Ctrl+Shift+M", L"Press the shortcut and choose Bounds, Spacing, Horizontal or Vertical; drag on screen to measure pixels. Click to copy the measurement.",
     L"按下快捷键，选择区域、间距、水平或垂直模式，在屏幕上拖动即可测量像素；单击可复制测量结果。"},
    {L"envvars", L"Command Palette / Start", L"Open it from the Start menu or the Command Palette: edit the user and system environment variables and profiles in one window.",
     L"从开始菜单或命令面板打开：在同一个窗口里编辑用户和系统环境变量及其配置。"},
    {L"registrypreview", L"Right-click a .reg file", L"Right-click a .reg file and choose Preview to see the changes it would make, as a tree, before merging it.",
     L"右键 .reg 文件选择“预览”，在合并前以树状视图查看它将做出的更改。"},
    {L"filelocksmith", L"Right-click a file", L"Right-click a file or folder in Explorer and choose What's using this file? to see which programs hold it, and end them from there.",
     L"在资源管理器里右键文件或文件夹，选择“正在使用此文件的程序”，查看占用它的程序并可从这里结束它们。"},
    {L"imageresizer", L"Right-click pictures", L"Select one or more pictures, right-click and choose Resize pictures; choose a size preset (or a custom one) and resize them, optionally as copies.",
     L"选中一张或多张图片，右键选择“调整图片大小”，选择预设（或自定义）尺寸，可另存为副本。"},
    {L"powerrename", L"Right-click files", L"Select files or folders, right-click and choose PowerRename; type a search and a replacement (regular expressions work) and watch the preview, then apply.",
     L"选中文件或文件夹，右键选择 PowerRename，输入查找和替换内容（支持正则表达式），先看预览再应用。"},
    {L"newplus", L"Right-click > New", L"Right-click an empty place in a folder, open New and pick from your own template folder, which can hold files and whole folder structures.",
     L"在文件夹空白处右键，打开“新建”，从你自己的模板文件夹里选择，模板可以是文件，也可以是整套文件夹结构。"},
    {L"cmdpal", L"Win+Alt+Space", L"Press the shortcut and type: launch apps, find files, run commands, open settings, calculate and more. Enter runs the top result; Esc closes it.",
     L"按下快捷键后直接输入：启动应用、查找文件、运行命令、打开设置、计算等。回车执行第一项，Esc 关闭。"},
    {L"classicmenu", L"Right-click", L"Right-click in Explorer or on the desktop and the full classic menu is there, without \"Show more options\". Open Explorer windows need a restart of Explorer after switching it on or off.",
     L"在资源管理器或桌面右键，直接显示完整的经典菜单，无需点“显示更多选项”。开关后已打开的资源管理器窗口需要重启资源管理器。"},
    {L"windowarrange", L"Drag a window", L"Drag a window as usual: let go while moving and it glides a short way; a screen edge within 25 px catches it; pulling it through an edge takes a little force. Hold Alt when you let go to skip the edge catch.",
     L"照常拖动窗口：边移动边松手，窗口会再滑行一小段；25 像素内的屏幕边缘会吸住它；把窗口拖出边缘需要用一点力。松手时按住 Alt 可跳过边缘吸附。"},
    {L"folderpicker", L"Browse For Folder dialogs", L"Nothing to press: programs that show the old folder tree get the modern folder picker. The list of programs is in the file mentioned on this page.",
     L"无需操作：仍使用旧版文件夹树窗口的程序会自动改用现代文件夹选择器。适用程序名单在本页提到的文件里。"},
    {L"resredirect", L"Automatic", L"Nothing to press: set a theme folder as described on this page and Explorer loads its icons from the theme's files instead of the system's.",
     L"无需操作：按本页说明设置主题文件夹后，资源管理器会改从主题文件加载图标，而不是系统文件。"},
    {L"filesizes", L"Explorer, Details view", L"Nothing to press: in a Details view the Size column shows each folder's total size a moment after the folder opens.",
     L"无需操作：在“详细信息”视图里，打开文件夹片刻后，“大小”列就会显示每个文件夹的总大小。"},
};

inline ToolUsage const* FindToolUsage(wchar_t const* id) {
    for (auto const& u : kToolUsage) if (!wcscmp(u.id, id)) return &u;
    return nullptr;
}

// A trigger in Chinese: the words translated, the key names (Ctrl, Win+Shift+C...) as they are.
inline std::wstring ChordZh(std::wstring chord) {
    static constexpr std::pair<wchar_t const*, wchar_t const*> kWords[] = {  // (longer phrases first)
        {L"Hold a letter + Space / arrows", L"按住字母 + 空格 / 方向键"}, {L"Shift while dragging", L"拖动时按住 Shift"},
        {L"Space in Explorer", L"资源管理器中按空格"}, {L"Hold Alt and drag", L"按住 Alt 拖动"}, {L"Ctrl twice", L"连按两次 Ctrl"},
        {L"Command Palette / Start", L"命令面板 / 开始菜单"}, {L"Right-click a .reg file", L"右键 .reg 文件"},
        {L"Right-click a file", L"右键文件"}, {L"Right-click pictures", L"右键图片"}, {L"Right-click files", L"右键文件"},
        {L"Right-click > New", L"右键 > 新建"}, {L"Right-click", L"右键"}, {L"Drag a window", L"拖动窗口"},
        {L"Browse For Folder dialogs", L"“浏览文件夹”对话框"}, {L"Explorer, Details view", L"资源管理器“详细信息”视图"}, {L"Automatic", L"自动"},
    };
    for (auto const& [en, zh] : kWords)
        for (size_t at; (at = chord.find(en)) != std::wstring::npos;) chord.replace(at, wcslen(en), zh);
    return chord;
}

}  // namespace ydesk
