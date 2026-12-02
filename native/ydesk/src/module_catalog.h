// The PowerToys modules YDesk runs through ydesk-pt-host.exe (original module DLLs), with the
// names and shortcut slots shown on their settings pages. Slot numbers are the module's own
// hotkey indexes (as reported by get_hotkeys); "ex" is its extended hotkey.
#pragma once
#include <string>

namespace ydesk {
struct CatalogSlot { wchar_t const* slot; wchar_t const* en; wchar_t const* zh; wchar_t const* defaultChord = L""; };
struct CatalogModule {
    wchar_t const* id;
    wchar_t const* dll;      // relative to Modules\PowerToys
    wchar_t const* en; wchar_t const* zh;
    wchar_t const* groupEn; wchar_t const* groupZh;
    wchar_t const* noteEn; wchar_t const* noteZh;
    CatalogSlot slots[4];
    bool lazy = false;                  // start on first use, release when idle
    wchar_t const* lazyDefaults = L"";  // "slot=Chord;slot=Chord" (module defaults, used when lazy)
    wchar_t const* openEvent = L"";     // original named event that opens the tool (used by the settings page "Open" button)
};
inline constexpr CatalogModule kCatalog[] = {
    {L"fancyzones", L"PowerToys.FancyZonesModuleInterface.dll", L"FancyZones (layouts)", L"FancyZones 布局", L"Windows & layout", L"窗口和布局",
     L"The PowerToys window layouts: hold Shift while dragging a window to drop it into a zone of the active layout; the shortcut opens the layout editor. Runs the original module.", L"PowerToys 窗口布局：拖动窗口时按住 Shift，把窗口放入当前布局的分区；快捷键打开布局编辑器。运行原版模块。",
     {{L"0", L"Open the layout editor", L"打开布局编辑器", L"Win+Shift+`"}, {}, {}, {}}},
    {L"alwaysontop", L"PowerToys.AlwaysOnTopModuleInterface.dll", L"Always On Top", L"置顶窗口", L"Windows & layout", L"窗口和布局",
     L"Pin any window above others with a shortcut. Runs the original module.", L"用快捷键将任意窗口置于最前。运行原版模块。",
     {{L"0", L"Pin / unpin window", L"置顶 / 取消置顶", L"Win+Ctrl+T"}, {L"1", L"Increase opacity", L"增加不透明度", L"Win+Ctrl+Plus"},
      {L"2", L"Decrease opacity", L"降低不透明度", L"Win+Ctrl+Minus"}, {}}},
    {L"cropandlock", L"PowerToys.CropAndLockModuleInterface.dll", L"Crop And Lock", L"窗口裁剪器", L"Windows & layout", L"窗口和布局",
     L"Crop a window into a smaller live window or a thumbnail.", L"将窗口裁剪为更小的实时窗口或缩略图。",
     {{L"0", L"Reparent", L"重新设置父窗口", L"Win+Ctrl+Shift+R"}, {L"1", L"Thumbnail", L"缩略图", L"Win+Ctrl+Shift+T"},
      {L"2", L"Screenshot", L"截图", L"Win+Ctrl+Shift+S"}, {}}},
    {L"grabandmove", L"PowerToys.GrabAndMoveModuleInterface.dll", L"Grab And Move", L"抓取并移动", L"Windows & layout", L"窗口和布局",
     L"Move and resize windows by dragging anywhere inside them with the modifier held. No shortcut: it is a mouse feature of the original module.", L"按住修饰键在窗口任意位置拖动即可移动和调整窗口。原版模块为鼠标功能，无快捷键。", {}},
    {L"findmymouse", L"PowerToys.FindMyMouse.dll", L"Find My Mouse", L"查找我的鼠标", L"Input & output", L"输入和输出",
     L"Highlights the pointer when you press Ctrl twice (original activation).", L"连按两次 Ctrl 时突出显示鼠标指针（原版触发方式）。", {}},
    {L"mousehighlighter", L"PowerToys.MouseHighlighter.dll", L"Mouse Highlighter", L"鼠标荧光笔", L"Input & output", L"输入和输出",
     L"Highlights mouse clicks.", L"突出显示鼠标单击。",
     {{L"ex", L"Toggle highlighter", L"开启 / 关闭荧光笔", L"Win+Shift+H"}, {}, {}, {}}},
    {L"quickaccent", L"PowerToys.PowerAccentModuleInterface.dll", L"Quick Accent", L"快速重音", L"Input & output", L"输入和输出",
     L"Hold a letter and press the activation key to pick an accented character. Keyboard behavior is the original module's.", L"按住字母并按激活键选择带重音的字符，行为与原版模块一致。", {}},
    {L"textextractor", L"PowerToys.PowerOCRModuleInterface.dll", L"Text Extractor", L"文本提取器", L"System tools", L"系统工具",
     L"Select an area of the screen and copy its text.", L"框选屏幕区域并复制其中的文字。",
     {{L"0", L"Capture text", L"提取文字"}, {}, {}, {}}, true, L"0=Win+Shift+T"},
    {L"advancedpaste", L"PowerToys.AdvancedPasteModuleInterface.dll", L"Advanced Paste", L"高级粘贴", L"System tools", L"系统工具",
     L"Paste as plain text and other formats.", L"以纯文本等格式粘贴。",
     {{L"0", L"Paste as plain text", L"粘贴为纯文本"}, {L"1", L"Open Advanced Paste", L"打开高级粘贴"}, {}, {}}, true, L"0=Win+Ctrl+Alt+V;1=Win+Shift+V"},
    {L"shortcutguide", L"WinUI3Apps\\PowerToys.ShortcutGuideModuleInterface.dll", L"Shortcut Guide", L"快捷键指南", L"System tools", L"系统工具",
     L"Shows the shortcuts of Windows and the foreground app.", L"显示 Windows 与当前应用的快捷键。",
     {{L"ex", L"Show guide", L"显示指南"}, {}, {}, {}}, true, L"ex=Win+Shift+VK191"},
    {L"measure", L"WinUI3Apps\\PowerToys.MeasureToolModuleInterface.dll", L"Screen Ruler", L"屏幕标尺", L"System tools", L"系统工具",
     L"Measure pixels on the screen.", L"测量屏幕上的像素。",
     {{L"0", L"Open Screen Ruler", L"打开屏幕标尺"}, {}, {}, {}}, true, L"0=Win+Ctrl+Shift+M"},
    {L"fileexplorer", L"PowerToys.powerpreview.dll", L"File Explorer add-ons", L"文件资源管理器加载项", L"File management", L"文件管理",
     L"Preview-pane and thumbnail handlers for SVG, Markdown, code, PDF, G-code, STL and QOI files. Switching it on registers them for your account (no admin); switching it off removes them. Restarting YDesk leaves them as they are.", L"为 SVG、Markdown、代码、PDF、G-code、STL、QOI 文件提供预览窗格和缩略图。启用时为当前账户注册（无需管理员权限），关闭时移除。重启 YDesk 不会改变其状态。", {}},
    {L"envvars", L"WinUI3Apps\\PowerToys.EnvironmentVariablesModuleInterface.dll", L"Environment Variables", L"环境变量", L"Advanced", L"高级",
     L"Edit user and system environment variables. The original module has no shortcut.", L"编辑用户和系统环境变量。原版模块没有快捷键。", {}, false, L"", L"Local\\PowerToysEnvironmentVariables-ShowEnvironmentVariablesEvent-1021f616-e951-4d64-b231-a8f972159978"},
    {L"registrypreview", L"WinUI3Apps\\PowerToys.RegistryPreviewExt.dll", L"Registry Preview", L"注册表预览", L"Advanced", L"高级",
     L"Preview and edit .reg files. The original module has no shortcut.", L"预览和编辑 .reg 文件。原版模块没有快捷键。", {}, false, L"", L"Local\\RegistryPreviewEvent-4C559468-F75A-4E7F-BC4F-9C9688316687"},
};
inline CatalogModule const* FindCatalog(std::wstring const& id) { for (auto const& m : kCatalog) if (id == m.id) return &m; return nullptr; }
inline std::wstring CatalogShortcutDefault(CatalogModule const& module, std::wstring const& slot) {
    if (!module.lazy) {
        for (auto const& entry : module.slots) if (entry.slot && slot == entry.slot) return entry.defaultChord;
        return {};
    }
    std::wstring list = module.lazyDefaults;
    for (size_t at = 0; at < list.size();) {
        size_t end = list.find(L';', at);
        if (end == std::wstring::npos) end = list.size();
        auto entry = list.substr(at, end - at);
        size_t equals = entry.find(L'=');
        if (equals != std::wstring::npos && entry.substr(0, equals) == slot) return entry.substr(equals + 1);
        at = end + 1;
    }
    return {};
}
} // namespace ydesk
