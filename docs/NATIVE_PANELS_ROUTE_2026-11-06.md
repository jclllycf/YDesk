# Windows 原生面板走哪条路（2026-11-06）

用户问题（10:20）：两条路——①直接改 Windows 原生界面的样式和位置去适配 YDesk；②把需要的功能全面映射，自己画一整套 YDesk 风格的 Windows 界面。哪个更好，或者有没有别的方案。
前提（用户 09:30–10:15）：功能一个都不能少；只需要简单常用的做成 YDesk 样式，其它不管；打开的 Windows 原生东西，UI 效果要换成 YDesk 的效果。

## 查到的事实（本机，2026-11-06）

- 已装的 Windhawk 样式模组能改到的进程：`windows-11-notification-center-styler` → ShellExperienceHost.exe、ShellHost.exe（快速设置 Win+A、通知中心 + 日历 Win+N、媒体控件）；`windows-11-taskbar-styler` → explorer.exe，其中包括输入法切换窗 `Shell_InputSwitchTopLevelWindow`（Win+Space）和托盘溢出；`taskbar-on-top` → explorer、StartMenuExperienceHost、ShellExperienceHost、ShellHost（让这些弹窗改从顶部出）。**没有任何已装模组针对 TextInputHost.exe**（Win+V 剪贴板、Win+. 表情、Win+H 语音输入）。
- 样式模组能改的是 XAML 属性：颜色、圆角、边距、边框、显隐、变换、画刷。它的模糊 `WindhawkBlur` 是窗口内部的 `Compositor.CreateBackdropBrush()`（源码 6997 行），只能模糊窗口里自己下面的东西，**做不出 YDesk 的玻璃**（折射透镜、边缘光、果冻形变）。Windows 自己的弹出动画基本改不了。
- 本机的 DWM 背景材质（host backdrop、acrylic、system backdrop）对应用窗口一律渲染成黑色或纯色回退（2026-11-02 验证），所以 YDesk 的玻璃一直是自己截取壁纸（WGC 截 Progman）再合成的。
- 模组源码是 GPL-3.0（文件头写明）。以后要把它们并入 YDesk，YDesk 整体就要按 GPL-3.0 开源。
- 自己画（路线②）时，Windows 有没有公开接口：
  - **有、而且完整**：Wi-Fi 开关、列表和连接（Radios、wlanapi；企业认证网络仍要 Windows 的界面）；蓝牙开关；音量、静音和各应用音量（Core Audio）；亮度（笔记本屏走 WMI，外接屏走 DDC/CI）；媒体（GSMTC）；电池；移动热点；投影模式 Win+P（SetDisplayConfig）；时钟和月历；电源操作；托盘（已做）；Win+X（已做）。
  - **切换默认输出设备**：只有未公开的 `IPolicyConfig`。EarTrumpet、SoundSwitch 用了多年，比较稳定。
  - **没有公开接口**：
    - 通知上的按钮、快速回复、勿扰/专注（UserNotificationListener 只能读通知和删通知）；
    - 飞行模式、夜间模式、节能模式、附近共享；
    - 投屏 Win+K（只能做一部分）；
    - 剪贴板的"固定"（剪贴板 API 只有读取、删除、清空、设为当前内容）；
    - Win+V 里的表情、GIF、颜文字、符号页，以及语音输入 Win+H；
    - 对管理员权限窗口切换输入法（UIPI 会挡住 `WM_INPUTLANGCHANGEREQUEST`；原生 Win+Space 不受影响）。
- 未验证：YDesk 把任务栏隐藏（SW_HIDE + 自动隐藏）之后，Windows 的面板还能不能正常弹出。10:10 前后用 `ms-actioncenter:` 做的短暂探测，没有看到快速设置窗口出现在前台。这一点必须先确认。

## 三条路对比

| | ① 改原生（样式模组 + taskbar-on-top） | ② 全部自己画 | ③ 混合：原生功能 + YDesk 玻璃垫在下面 |
|---|---|---|---|
| 功能完整 | 100%（就是 Windows 自己） | 达不到：上面"没有公开接口"的那一类做不了，或者要靠会坏的未公开接口 | 100% |
| YDesk 玻璃效果 | 只能做到形状、颜色、透明度、普通模糊；没有 YDesk 的透镜和果冻 | 100% | 接近 100%：玻璃是 YDesk 画的，上面的文字和开关是 Windows 的（用样式模组调成 YDesk 的字色和圆角） |
| 位置 | 可以（顶部 + 边距微调） | 100% | 可以 |
| 动效 | Windows 自己的，基本改不了 | 100% | 玻璃走 YDesk 的果冻展开；内容的进场动画仍是 Windows 的（可以试试用样式模组关掉） |
| 维护 | Windows 更新会改 XAML 名称，靠上游社区跟进 | 每个 Windows 新功能都要自己追；未公开接口随时会坏 | 和①一样，另外要跟踪面板位置 |
| 风险 | 往 explorer、ShellExperienceHost、ShellHost 注入（需管理员）；杀软可能误报；GPL | 不注入 | 和①一样；**还没有原型验证** |

③ 的做法：
1. 用样式模组把 Windows 面板自身的背景、边框、阴影都设成透明。
2. YDesk 在面板正下方开一个窗口，画真正的 YDesk 玻璃，并播放 YDesk 的果冻展开。
3. 位置跟踪：WinEvent 监听面板窗口的显示、隐藏和移动，再用 UI Automation 读出每张卡片的矩形。

面板所在的 z-order 层级比普通置顶窗口高，所以 YDesk 的窗口天然待在它下面、所有应用之上。玻璃是 YDesk 自己截取壁纸合成的，不依赖本机坏掉的 DWM 材质。

## 其它方案

- **④ YDesk 画界面，后台用 UI Automation 遥控原生面板**：点 YDesk 的按钮时，去按原生快速设置里对应的按钮。好处是功能自动跟上 Windows。缺点是原生面板必须真的打开才能操作，会闪、会抢焦点、慢、易坏。**不推荐**，最多给个别开关兜底。
- **⑤ 按面板分流（推荐的总原则）**：
  - **YDesk 自己的东西自己画**：Dock、开始菜单、状态栏、托盘列表、Win+X、电源。这些本来就是 YDesk 的概念，功能由 YDesk 定义。
  - **Windows 拥有的面板一律用原生功能 + YDesk 皮肤**：快速设置、通知中心 + 日历、输入法切换、剪贴板。不再重做它们的功能，就不会缺功能。
  - 用户说"其它不管"的部分（Win+K、Win+H、表情面板等）保持原样。
- 现成的第三方 Shell（各种替换桌面和状态栏的开源项目）同样受上面这些公开接口的限制：自己画的那一类都缺同样的功能，改原生的那一类都要注入。没有第三条现成的路。

## 建议

走 ⑤：皮肤先用 ①，再用 ③ 升级。
1. **先确认前提**：YDesk 运行时，Win+A、Win+N、Win+Space、Win+V 能正常弹出 Windows 的面板。弹不出就先修 NativeCover（比如不再 SW_HIDE，改成移到屏幕外或完全透明）。
2. **①（马上能做，可撤销）**：`Set-NativeSkin.ps1` 打开 taskbar-on-top 和两个样式模组，用一套"YDesk 主题"代替以前的设置：圆角与 YDesk 一致、背景改成接近 YDesk 的半透明、文字为 YDesk 字色、位置在状态栏下方右侧。
3. **③ 原型，只做快速设置**：样式模组把背景设成透明，YDesk 在下面垫玻璃并播放果冻动画。效果好再推广到通知中心、日历和输入法切换。
4. **剪贴板（TextInputHost）**：要么让样式引擎多注入 TextInputHost.exe（需要验证），要么 Win+V 先保持 Windows 原样。不再用 YDesk 自己的剪贴板面板代替，因为它做不出"固定"和表情页。
5. **长期**：把 Windhawk 引擎和样式模组（GPL-3.0）并入 YDesk 的"皮肤"组件，一键安装。对应计划里的 P5。

YDesk 自己的面板代码保留，用 `[statusbar] panels=ydesk` 可以切回，作为开发对照，不再是默认。
