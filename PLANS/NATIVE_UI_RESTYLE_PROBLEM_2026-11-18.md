# YDesk：统一 Windows 原生界面风格 —— 问题梳理（2026-11-18）

给其他 AI / 协作者看的说明。目标：把 Windows 11 里还没有统一风格的系统界面，做成和 YDesk 现有的「果冻玻璃」（Dock 同款 liquid glass）一致的外观。请重点看第 4、5 节的具体卡点，并给出可行的技术路线。

## 1. 环境

- Windows 11 Pro build 26200（笔记本，联想机型，装有联想 `FnHotkeyUtility.exe`），屏幕 2560x1600，缩放 150%。
- YDesk：原生 C++23 项目（header-only，clang 20 / llvm-mingw），位置 `D:\Users\JCLXJ\Documents\AI Project\Y Windows Desktop Customization`，安装在 `%LOCALAPPDATA%\Programs\YDesk\ydesk.exe`。
- YDesk 自己在系统外壳之上画界面：Dock、顶部状态栏、Start/Apps、通知中心、控制中心、Win+X 菜单，全部是 YDesk 自己的窗口（Windows.UI.Composition + Direct2D + 自制 LiquidGlass 材质，见 `native/ydesk/src/liquid_glass.h`、`glass_tip.h`、`glass_osd.h`）。
- 另有独立的注入控制器 `ydesk-inject.exe`（`native/inject/`，MinHook 加 mod DLL），按 `%LOCALAPPDATA%\YDesk\inject\mods.ini` 把 mod 加载进指定进程。YDesk 主程序本身从不注入。
- 已有 Windhawk 1.7.3 装在这台机器上，源码在 `C:\ProgramData\Windhawk\ModsSource\`（只当参考，不依赖它）。

## 2. 总目标与当前进度

整体目标：所有系统级弹出界面都统一成 YDesk 的玻璃风格。

| 项目 | 状态 |
|---|---|
| Win+A（快速设置 / 控制中心） | 已完成：YDesk 自己的控制中心取代原生 |
| Win+N（通知中心 / 日历） | 已完成 |
| Win 键（开始菜单） | 已完成 |
| Win+X（高级用户菜单） | 已完成 |
| Win+Space（输入法切换浮窗） | 有，但风格未统一 |
| 音量 / 亮度 按键弹出的小面板（OSD） | 未解决（本文重点） |
| Win+H（语音输入） | 未做 |
| Win+V（剪贴板历史） | 未做（Win+V 现在还原给 Windows 原生） |
| 输入法整体界面（候选窗口、输入法状态） | 未做 |

## 3. 已经做的（音量 / 亮度）

- 我们做了 YDesk 自己的玻璃提示条 `native/ydesk/src/glass_osd.h`：图标 + 进度条 + 数字，Dock 同款材质，按背景亮度自适应。音量变化（Dock 上滚轮、键盘音量键、面板滑块）和笔记本屏幕亮度变化（每 0.3 秒用 `DeviceIoControl(\\.\LCD, IOCTL_VIDEO_QUERY_DISPLAY_BRIGHTNESS = 0x230498)` 读取）都会弹它。
- 问题：按键时，**Windows 原生的小面板仍然同时出现**，屏幕上有两个提示条。见证据视频 `D:\Users\JCLXJ\Documents\ShareX\Screenshots\2026-11\chrome_MtmMDZEvT2.mp4`（上面是 YDesk 的玻璃条，下面更小的深色圆角矩形是原生的，带喇叭图标、细滑块和数字）。

用户想要的不是「隐藏原生再重画」，而是**直接把原生控件改成 YDesk 风格**（或者让只有一个提示条、风格统一）。

## 4. 「快速设置」到底是哪个部分（回答用户问题）

我之前说的「先改快速设置里的音量和亮度滑块」指的是 **Win+A 打开的 Windows 11 原生快速设置面板**里的两个滑块和相关按钮。它们是真正的 XAML 控件，我已经实测读到：

- 所在进程：`ShellHost.exe`（Windows 11 24H2 起的系统外壳 XAML 宿主，加载 `Windows.UI.Xaml.dll` 与 `Microsoft.UI.Xaml.dll`）。
- 控件树关键节点：`ControlCenter.ControlCenterPage` → `ControlCenterView` → `SlidersGroup`（`ContentControl`）→ `ControlCenter.AsyncSlider`（音量、亮度各一个，内部有 `SliderContainer`、`HorizontalThumb`、`SliderInnerThumb`、`HorizontalTrackRect`、`HorizontalDecreaseRect`）；`Button#VolumeL2Button`（选择声音输出）；`Microsoft.UI.Xaml.Controls.AnimatedIcon#BrightnessPlayer`；`ControlCenter.MediaTransportControls`；`ControlCenter.PaginatedToggleButton#ToggleButton`、`SplitL2Button`、`L2Frame`。
- Windhawk 的 `windows-11-notification-center-styler`（`@include ShellExperienceHost.exe`、`ShellHost.exe`）就是用同样的 XAML 方式改这些控件，源码里有大量针对 `VolumeL2Button`、`BrightnessPlayer`、`SlidersGroup` 的样式规则，可以直接参考。

**但要注意**：Win+A 在 YDesk 里已经由 YDesk 自己的控制中心取代，所以改原生快速设置对我们的实际效果很有限，它**不是**用户想改的「按键弹出的音量 / 亮度提示条」。真正没解决的是第 5 节那个小面板。

## 5. 核心卡点：按键弹出的原生音量 / 亮度小面板找不到宿主

现象：按键盘 Fn 的音量 / 亮度键时，出现一个深色圆角矩形小面板（视频里可见，约 290x70 物理像素，屏幕底部中央、Dock 图标上方）。要找到谁画的，才能改它的外观。

已经排除 / 观察到的：

1. **不是普通可枚举的顶层窗口。** 用 `EnumWindows`（含不可见、被 cloak 的）在小面板位置周围连续 5 分钟轮询（含真实 Fn 键按下期间），除了 YDesk 自己的 `YDeskGlassOsd`，没有其他窗口出现或改变可见性 / 位置。
2. **不在已探测的 XAML 里。** 在 `ShellHost.exe`（运行快速设置的那个实例）和 `explorer.exe` 里挂了 XAML 诊断 TAP，按键期间没有新元素出现。（`explorer` 里只看到任务栏托盘图标元素 `SystemTray.IconView` 等，与小面板无关。）
3. **UI Automation 根节点下也没有它。**
4. **合成键盘事件不触发它。** 用 `keybd_event(VK_VOLUME_UP)` 模拟按键，YDesk 的提示条会出现，但原生小面板不出现；真实 Fn 键才会出现。说明原生小面板可能由 **联想的热键驱动 / 工具链**触发，而不是标准 Windows 媒体键路径。
5. 联想 `FnHotkeyUtility.exe`（`C:\Windows\System32\DriverStore\FileRepository\lenovofnandfunctionkeys.inf_amd64_...\`）有一个 `#32770` 对话框窗口，`WS_EX_LAYERED | TOPMOST | TOOLWINDOW | NOACTIVATE`，位置约 `1110,1040,1430,1360`（320x320），**恰好覆盖小面板的位置**，但整个观测期间 `IsWindowVisible` 始终为 False。是否它画的，**未确认**。
6. 同机还有 `Soundpad.exe` 的一个 `#32770`（位置不在面板处），无关。

悬而未决的问题（希望其他 AI 能给出思路）：

- Win11 按键音量 / 亮度提示条在 24H2/25H2 里到底由哪个进程、用什么技术画的？有没有办法在运行时拿到它（例如 DirectComposition / `Windows.UI.Composition` 的 `CompositionTarget` 不对应可枚举窗口、`CreateWindowInBand` 的特殊 band 窗口、被 `EnumWindows` 过滤掉的 band 窗口，等）？
- 如果是联想 `FnHotkeyUtility` / Lenovo Vantage / UDC 的 OSD，如何确认？（hook `ShowWindow` / `UpdateLayeredWindow` / `SetLayeredWindowAttributes` 观察？ETW？`NtUserBuildHwndList` 枚举所有 band？）
- 能否不注入第三方，直接用系统设置关闭或替换这个小面板？已知的一个线索：注册表 `HKLM\SOFTWARE\Microsoft\Windows NT\CurrentVersion\MTCUVC` 的 `EnableMtcUvc`（DWORD，0 关闭 Win10/Win11 的媒体 / 音量 OSD），需要管理员权限，我们没在这台机器上试过，也不确定对亮度有没有效。
- 如果必须改外观，最稳妥且不被杀毒拦截的路线是什么？

## 6. XAML TAP 工具与经验（给想复现的人）

代码在 `native/inject/tools/`（`xaml_tap.cpp`、`xamldump.cpp`），已提交。关键经验：

- `InitializeXamlDiagnosticsEx` 在 `Windows.UI.Xaml.dll` 导出。连接名必须是 **`VisualDiagConnection1`、`VisualDiagConnection2` …**（不是 `VisualDiagnostics_N`），第二个参数传 `L""`，TAP DLL 路径传第四个参数，TAP 的 CLSID 传第五个，最后一个传 `nullptr`。这是从 Windhawk 的 `windows-11-notification-center-styler.wh.cpp` 里 `InjectWindhawkTAP()` 学来的（它在进程内调用，我们是从外部进程调用，也成功了）。
- TAP 是一个 COM DLL：导出 `DllGetClassObject`，对象实现 `IObjectWithSite::SetSite`；`SetSite` 里 `QueryInterface(IID_IVisualTreeService)`（`a593b11a-d17f-48bb-8f66-83910731c8a5`），再 `AdviseVisualTreeChange(callback)`，回调接口 IID 是 `aa7a8931-80e4-4fec-8f3b-553f87b4966e`。在 llvm-mingw 下 `__uuidof` 对这些接口不可用，要手写 GUID。
- `ShellHost.exe` 里的 TAP DLL 不能写 `%LOCALAPPDATA%`（受限令牌），只能写 `C:\Users\Public`。
- 一个 `ShellHost.exe` 实例的 XAML 树按需生成：快速设置打开时才有控件，空闲时几乎为空。

## 7. 仍待办的其他项（没开始研究的）

- **Win+H（语音输入）**：宿主 / 窗口技术未调查。
- **Win+V（剪贴板历史）**：现在还给了 Windows 原生（之前被 PowerToys Advanced Paste 占用，用户要求恢复）。要统一风格需要决定：自己做一个剪贴板面板（YDesk 已有 `clipboard` 面板雏形，见 `status_panels.h` / `m_clipboard`），还是改原生面板。
- **输入法整体界面**：包括任务栏 / 状态栏里的输入法指示、输入法候选窗口、Win+Space 切换浮窗。原生候选窗口属于输入法本身（搜狗 / 微软拼音等），能改到什么程度有待调查；Win+Space 浮窗是 `TextInputHost.exe`（XAML，`Windows.UI.Core.CoreWindow`，标题 "Windows Input Experience"）。

## 8. 约束

- 不得依赖用户自己开发的 MCP / agent / skill / plugin；不使用 Codex CLI。
- 对生产外壳（Explorer、系统设置、注入）的改动需要用户明确批准并可回滚；不得静默重启 Explorer。
- **杀毒风险已发生过一次**：2026-11-18 07:24 Microsoft Defender 把 `ydesk.exe` 判为严重木马并隔离（同时删掉了它的 Run 键、开始菜单快捷方式和启动计划任务），时间上紧接在 `ydesk-inject.exe` 往 `explorer.exe` 注入 `filesizes` mod 之后，此前 11/3、11/6 也有记录。用户随后把 `%LOCALAPPDATA%\Programs\YDesk` 加了排除。所以任何新的注入方案都要考虑 Defender 行为检测，尽量用最小、最透明的做法。
- 项目有记忆文件和规则，按这些执行，见 `CLAUDE.md`。

## 9. 相关文件

- `native/ydesk/src/glass_osd.h` — YDesk 的音量 / 亮度玻璃提示条
- `native/ydesk/src/status_bar.h`、`status_services.h` — 状态栏与音量 / 电量等服务
- `native/ydesk/src/glass_tip.h`、`liquid_glass.h`、`adaptive_material.h` — 玻璃材质与自适应
- `native/inject/ydesk_inject.cpp`、`mod_runtime.h`、`mods/*.cpp` — 注入控制器与 mod 运行时
- `native/inject/tools/xaml_tap.cpp`、`xamldump.cpp` — XAML 诊断 TAP 与加载器
- `C:\ProgramData\Windhawk\ModsSource\windows-11-notification-center-styler.wh.cpp` — Windhawk 对 ShellHost XAML 的样式修改，可参考
- `PLANS/POWERTOYS_MIGRATION_STATUS.md`、`CURRENT_STATE.md` — 项目总状态
