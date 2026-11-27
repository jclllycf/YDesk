# YDesk 退出 Windhawk 迁移

本轮以 2026-11-20 的用户决定为准。目标是 YDesk 的日常功能、构建和安装都能在没有 Windhawk 的机器上运行。迁移保留 Windows 原生控件的操作语义。Win+A 的壁纸透底在迁移后的 YDesk 绘制路径里修。

## 实机依赖

Windows 11 25H2，版本 26200.9974。通过 `HKLM\SOFTWARE\Windhawk\Engine\Mods` 读回以下启用状态。模块已启用与它对某个入口实际生效是两个独立的验收项。

| 现有模块 | 观察到的作用 | 迁移 |
| --- | --- | --- |
| `chrome-wheel-scroll-tabs` | 指定 Chromium 浏览器的标签栏滚轮。原 YDesk 设置入口切换此模块 | YDesk 在前台浏览器进程之外识别鼠标下方的标签，使用浏览器标签切换快捷键。原模块仍加载时由它处理滚轮。新打包清单已移出该模块 |
| `windows-11-start-menu-styler` | 当前规则命中 Cortana/Windows Search 的 XAML 和网页内容，原生备用搜索因此带主题 | 保留 YDesk Start 和常用搜索路由。逐项测试原生备用搜索和安全恢复入口后退役该模块 |
| `windows-11-taskbar-styler` | Explorer 中输入切换器的背景、选中态和边框，另有原生托盘溢出底材及任务栏穿透设置 | Win+Space 保留原生输入列表、焦点、鼠标和按键释放行为。YDesk 绘制玻璃，细粒度原生适配仅管理输入切换器和溢出区域的视觉属性。验证任务栏恢复和 Win+B 后退役该模块 |
| `taskbar-on-top` | 含 Explorer 和多个系统面板宿主，当前 `useNativeTaskbar=1`。影响任务栏和面板的摆放基线 | YDesk 状态栏提供锚点与工作区，已有面板定位作为起点。用 AppBar 和原生面板定位能力拆分验证工作区保留与面板位置 |
| `local@ydesk-control-center` | Win+A、Win+N 的原生结构外观与玻璃交接，ShellHost 也承载 Win+K／Win+P 页面 | 重新实现范围明确的原生视觉适配。YDesk 持有捕获和玻璃绘制。Windows 保留快速设置、媒体、通知、日历、焦点、网络、投影等功能 |

Dock 开始按钮和单独 Win 进入 `StartPanel`。默认 `[start] own=1`，Windows Search 的备用入口和 `own=0` 的恢复路线保留。当前设置中没有覆盖 `own`，生效的是自绘 Start。实际跟踪点为 `native/ydesk/src/main.cpp` 的 `dock.onStart`、`dock.onWindowsStart` 和 `dock.onWinKey`，以及 `native/ydesk/src/dock.h` 的 `WinKeyHook` 路由。开始菜单、Dock 和备用搜索应分别验收。

## 实现和放行顺序

1. 在 YDesk 候选中验证标签栏滚轮。快速滚动、方向、网页正文、地址栏、已有修饰键、两个浏览器窗口、前台更换和被遮挡区域都要有结果。切换只涉及原滚轮模块和 YDesk 用户设置。保留可恢复的原模块状态。依据 [Microsoft UI Automation 线程模型](https://learn.microsoft.com/en-us/windows/win32/winauto/uiauto-threading) 和 [Chrome 标签快捷键](https://support.google.com/chrome/answer/157179?hl=en)。
2. 单独隔离 Start/Search 模组。确认 Dock 点按、单 Win、Win+S 和退出 YDesk 后的原生 Start。原生备用搜索允许使用 Windows 自身样式。该实验同时检查原模块退役后 YDesk 仍能正常启动。
3. 完成 Win+Space 与托盘溢出。已有 `NativeInputAnchor` 负责锚点，`NativeInputGlass` 仍是玻璃下层实验。它的上层原生底材若不透明，玻璃会被覆盖。独立视觉适配需由原生控件和已呈现玻璃共同确认交接，退出或渲染失败时恢复原画刷。首测当前 25H2，再覆盖混合 DPI、远程桌面、系统关闭透明效果、多种输入配置和 Win+B 的点击、拖动与固定。远程或捕获不可用时保留原生界面。依据 [Windows XAML Diagnostics](https://learn.microsoft.com/en-us/windows/win32/api/_xaml_diagnostics/)。
4. 迁移 Quick Settings/Notification Center。已有 `NativeCover` 和面板锚点用于隔离工作区与面板布局问题。Win+A 的独立路径从首开测量得到的区域选取实际窗口，在应用后到达或遮挡变化时更新。可用窗口尚无画面时只覆盖对应区域，裸桌面仍可采样壁纸。窗口图像到达后完成交接。这一过程在本次打开内结束。保持 Win+N 当前认可的配色，避免在两个线程/进程分别播放同一层动画。需验证启动后第一次打开、闲置后第一次打开、Win+A/Win+N 相互切换和 Win+K/Win+P 的功能。依据 [Windows AppBar](https://learn.microsoft.com/en-us/windows/win32/api/shellapi/nf-shellapi-shappbarmessage) 和 [Windows Graphics Capture 帧池](https://learn.microsoft.com/en-us/uwp/api/windows.graphics.capture.direct3d11captureframepool?view=winrt-26100)。
5. 用 Windows 自身任务栏和面板作退出回退。五个模块停用且候选在无 Windhawk 环境通过上述验收后，移除安装与构建中对服务、运行时、模块、注册表和编译器路径的依赖。机器上的卸载作为最终独立阶段，先保存当前配置和回滚材料，再用 Windhawk 自带卸载器，复核重启后服务、进程、已加载的模块及安装工件。

新代码按 Windows 接口与实机行为独立编写。现有控制中心派生模块留在旧版基线，GPL-3.0 溯源记录保留在 `modules/control-center/upstream/UPSTREAM.md`。如需分发任何保留的派生二进制，按适用许可准备对应源码与声明。依据 [GPL-3.0 原文](https://www.gnu.org/licenses/gpl-3.0.html)。

## 当前交付

- Win+A／Win+N 已有可构建的独立候选。`ShellGlass` 用同一个 YDesk 渲染器绘制两个原生面板，适配器使用 XAML Diagnostics 和 Window Properties 交换布局及呈现状态。Win+A 的覆盖区会先填好，再逐个启动实时捕获，避免已知窗口区域透出壁纸。通过测试进程交接、遮底像素及 WGC 生命周期测试。真实 Windows 外壳联调需验证 AppContainer 可达性和所有实际底材。
- 沙盒配置位于 `.local/shell-glass-standalone-2026-11-20/YDesk-ShellGlass.wsb`。该配置以空白设置启动 YDesk，只在客体加载适配器，不读取或更改宿主 Windhawk 配置。联调验证面板首次打开、两个方向切换、用户原生功能以及 YDesk 退出后恢复原生画刷。
- 标签栏滚轮已接入候选源码和工具开关。隔离测试覆盖标签命中、输入框放行、浏览器只返回顶层窗口时的回查。实机只读 Chrome 测试找到六个标签，其中一个没有被遮挡，候选正确命中。实际滚动方向和切换仍要在原模组停用后验证。
- 新打包的适配列表移除旧浏览器滚轮及旧文件夹大小模块。Windows 开发构建使用项目自己的 LLVM；旧 Shell 模块的历史编译脚本仍随基线保留。切换候选、独立源代码和备份位于 `.local/windhawk-exit-2026-11-20/`。
- 同一工作区内另有可选的自绘 Win+Space 输入菜单工作。代码当前按语言 ID 匹配活动布局，并通过 `WM_INPUTLANGCHANGEREQUEST` 请求切换，仍需验证同语言多 IME/TSF 配置、未提交的输入和原生回退。该进行中的改动独立于本轮的滚轮切换候选。依据 [Windows TSF Profile API](https://learn.microsoft.com/en-us/windows/win32/api/msctf/nf-msctf-itfinputprocessorprofilemgr-activateprofile)。
- 上一次本机切换时两个面板仍显示原生底材，已回退。新候选在 `.local/windhawk-free-candidate-2026-11-20/app/`。Win+A 使用窗口事件和前台 HWND 查找面板，玻璃成功绘制后才回报交接。首次捕获待命时按实际窗口区域铺底。Win+N 与托盘溢出沿用同一绘制器。依据 [Windows WinEvent](https://learn.microsoft.com/en-us/windows/win32/api/winuser/nf-winuser-setwineventhook)。
- 新安装流程随 YDesk 交付自有适配器。PowerToys 可从已有目录单独打包。候选检查通过，未发现 Windhawk 的普通或延迟 DLL 导入。Windows 系统备用搜索保留原生外观，YDesk 的开始菜单和日常 Win+S 由应用接管。可选托盘和面板适配仍需分别在原模块未参与时通过实机验收。
- Chrome 滚轮、Win+A／Win+N／Win+K／Win+P、原生托盘、顶部定位和 Win+Space 的实机切换仍待确认，当前生产 Windhawk 模块保留。生产切换应逐项记录原设置、启动状态和回退结果，最后再移除 Windhawk。
