# YDesk 原生界面排查 · 2026-11-18

本机为 Windows 11 25H2 `26200.9974`。调查以 `5e77183` 的问题清单和当前运行状态为基准。首要任务是让现有 Win+A 和 Win+N 可靠地显示玻璃，同时确认键盘音量和亮度提示的绘制宿主。

## 音量、亮度和静音提示

**Windows 的公开设置可改硬件提示的位置。目前没有查到能直接改其材质、圆角半径、轮廓和控件布局的公开接口。** Windows App SDK 的 `SystemBackdrop` 供应用给自己的 XAML 窗口或受支持的合成目标设置系统材质。Mica 提供基于壁纸和主题的底色，Desktop Acrylic 提供磨砂效果，DWM 的圆角偏好也只选择系统预设。Dock 的背景采样、折射与高光有自己的渲染路径。 [微软 25H2 功能公告](https://blogs.windows.com/windowsexperience/2025/10/16/new-experiences-currently-rolling-out-for-windows-11/) [系统背景材质](https://learn.microsoft.com/en-us/windows/apps/develop/ui/system-backdrops) [DWM 圆角](https://learn.microsoft.com/en-us/windows/apps/desktop/modernize/ui/apply-rounded-corners)

提供的 ShareX 视频中，两条音量指示同步显示 70、72、74，静音与亮度也各有两条。YDesk 的上方玻璃条来自 `main.cpp:485–489` 注册的音量回调和亮度监听。音量回调在端点状态变化时触发，因此物理 Fn 键和 YDesk 都可能为同一次变化显示反馈。两条同时出现已经确认，下方条的所有者仍待抓到实际绘制事件。

| 线索 | 本机实测或资料 | 能确定什么 |
|---|---|---|
| Windows 硬件提示 | 任务栏所在的 Explorer PID 11832 已加载 `Windows.Internal.HardwareConfirmator.dll`。只读观察脚本在空闲时找到同一 PID 的零尺寸 `XamlExplorerHostIslandWindow_WASDK` 和 `Microsoft.UI.Content.DesktopChildSiteBridge` 子窗口。社区源码也在 Explorer 中定位 Windows 音量和亮度的 Hardware Confirmator 路径。 | 旧取样的尺寸过滤会漏过空闲 island。这个 island 在按键时的归属还待观察。 [Hardware Confirmator 项目源码](https://raw.githubusercontent.com/ramensoftware/windhawk-mods/main/mods/on-screen-indicator-position.wh.cpp) [26200.9711 OSD 项目](https://github.com/louis141414/hide-volume-brightness-osd) |
| Lenovo 热键 | `FnHotkeyUtility.exe` PID 10344 加载了 `spkvol.dll`，文件说明为音量指示辅助 DLL。旧记录中的 Lenovo `#32770` 始终不可见。用同一 150% 显示几何和 YDesk 胶囊位置对齐录屏后，下方条约在 Y=1418–1490，该隐藏 HWND 的底边为 Y=1360。厂家文档证实 Lenovo Hotkeys 会自行显示部分键盘功能提示。 | OEM 有自己的提示链。按当前几何估算，原先怀疑的那个隐藏 HWND 与下方条不重叠。物理 Fn 与合成键的差异可以来自不同触发路径。 [联想 Hotkeys 说明](https://support.lenovo.com/aw/en/solutions/ht506773/) |
| 旧探测 | `.local/osd-at.ps1` 按尺寸和范围过滤顶层窗口，`.local/osd-probe.ps1` 检查了 UIA 根节点的直接子项。已检查的 XAML 树未记录新节点。 | 固有 HWND 的内部可见性变化、子 island、其他宿主或独立合成视觉仍可能遗漏。`EnableMtcUvc` 对本机这个硬件提示缺少验证依据。 |

归因时同时观察物理 Fn 音量、静音、亮度和一个已知 Lenovo 键提示。用窗口事件的时间、PID、类名和矩形与下方条出现时间对齐，并检查已有宿主的子树。`WINEVENT_OUTOFCONTEXT` 在观察者进程接收窗口事件。若画面变化没有对应 HWND 事件，需对短时间段做 Win32k/DWM 合成跟踪，查看是否有可对应的窗口或呈现事件。单独看到同一 PID 活跃不足以确定所有者。另一个可逆归因实验是在获准后使用微软的位置设置移动 Windows 硬件提示，观察下方条是否同步移动，随后恢复原位置。 [WinEvent 文档](https://learn.microsoft.com/en-us/windows/win32/api/winuser/nf-winuser-setwineventhook) [微软 GPUView 说明](https://learn.microsoft.com/en-us/windows-hardware/drivers/display/using-gpuview)

只读工具位于 `.local/native-ui-restyle-2026-11-18/Watch-OsdWindow.ps1`。它在设定的短窗口内记录候选 HWND 的显示、隐藏和位置事件，以及采样前后的窗口树。空闲实测能识别上述零尺寸 island 和 Lenovo 窗口。还没有与物理按键同步的采样结果。

若确认为 Windows 的 XAML island，优先在同构建测试环境确认原生根元素和滑块模板。替换根背景资源、圆角或裁切可作为第一项原地重样式验证，控件和音量行为留在原宿主。Dock 同款折射还需要原生背景能够正确合成、独立渲染层和失效回退，成本高于换配色。若是联想所有，则以该型号工具提供的设置或接口为边界。若优先消除双条，可在 YDesk 内把玻璃条限定在能确认由 YDesk 发起的动作，例如 Dock 滚轮，让物理键由其实际宿主提供一条反馈。这项取舍会使其他应用更改音量时不额外弹 YDesk 条。

### 2026-11-21 · 原生底板材质候选

- 本机 Explorer 6168 加载了 `Windows.Internal.HardwareConfirmator.dll`，版本为 `10.0.26100.9818`。公开样式实例提供候选节点路径 `HWConfirmatorUI.ConfirmatorHostControl` → `Canvas#ConfirmatorFrameCanvas` → `Grid#ConfirmatorMainGrid`，以及容器 `VolumeConfirmator` 和 `BrightnessConfirmator`。本次只读窗口观察记录到 YDesk 的语音和输入法事件，尚未捕获实体音量或亮度键对应的窗口事件。[公开控件路径](https://github.com/ramensoftware/windhawk-mods/blob/main/mods/windows-11-taskbar-styler.wh.cpp) · [本机窗口记录](../.local/osd-native-2026-11-21/window-events.tsv)
- 候选在系统 XAML 底板上使用半透明渐变、描边和圆角。音量与亮度控件、数值、交互、动画和位置继续由原生宿主负责。其他硬件提示出现、试验退出或超时会停止临时样式。独立 XAML 测试已验证音量、亮度、非目标提示及原画刷恢复。该候选的材质由系统 XAML 合成，效果不包含 Dock 的折射着色器。[材质适配](../native/inject/tools/hardware_osd_style_tap.cpp)
- 实机预检发现 Explorer 仍加载 Taskbar Styler `1.10_241400`，独立试验在附加前退出。临时试验脚本备份信任的 `Disabled` 值，等待该模块卸载，最长试验 170 秒后恢复。不重启 Explorer。YDesk 自绘 OSD 的运行配置尚未切换。 [试验与恢复脚本](../.local/osd-native-2026-11-21/Run-LimitedTrial.ps1)

### Windhawk 卸载后的复查

- Windhawk 服务已不存在，Explorer 2372 未加载 Windhawk 模块。YDesk 的 `ShellGlass\ydesk-shell-glass-tap.dll` 仍驻留。它是现有托盘适配器，独立材质试验现在也会识别该模块并在附加前退出。 [XAML 诊断接口](https://learn.microsoft.com/en-us/windows/win32/api/xamlom/nf-xamlom-initializexamldiagnosticsex)
- 新版将原生 OSD 识别合入托盘适配器的同一观察器，并兼容旧版托盘加载器使用的 COM 类标识。原生画刷是 Acrylic 时保留原背景来源与回退色，改用更轻的色罩和描边。透明效果关闭或启用高对比度时保留原样式。独立 XAML 测试通过了音量与亮度切换、非目标提示还原、Acrylic 来源与回退色，以及结束试验后还原原画刷。 [材质代码](../native/inject/tools/hardware_osd_style.h) · [共用观察器](../native/inject/tools/shell_glass_tap.cpp)
- 共用适配器和 170 秒控制端已编译，已为当前安装版在工作区备份并核对 SHA-256。需要新版托盘适配器由 Explorer 加载后才能验证真实浮层。试验控制端通过窗口属性启停，未开启时不会替换原生底板。 [备份及回退路径](../.local/osd-native-2026-11-21/Update-TrayAdapter.ps1)
- 本机试验将 Explorer 从 PID 2372 切换至 11988。首次按键后 Hardware Confirmator 和新适配器才映射。Explorer 日志记录 XAML 订阅成功和原生滑块、图标等元素事件，但 170 秒控制端未收到底板确认。用户两次按键均观察到原样。后续修订从 XAML 实际节点回溯原生滑块的共享底板，避免仅依赖诊断事件的名称字段。[本机控制端日志](../.local/osd-native-2026-11-21/live-trial.log)
- 修订版已通过本地材料和底板识别测试，已写入安装目录并核对哈希 `31ED3711…`。当前 Explorer 11988 仍驻留上一版。需重新加载后再次实测。旧版备份、已用的候选哈希和修订哈希都写入回退记录。[回退记录](../.local/osd-native-2026-11-21/tray-adapter-journal.json)
- 经批准再次重启后，Explorer PID 29044 加载了 SHA-256 为 `31ED3711…` 的修订版，记录 XAML 订阅成功。首次控制端比桌面窗口初始化更早启动，提前退出。第二次于 08:28:31 启动，提供完整 170 秒试验。控制端后续源码增加桌面窗口就绪等待，已编译。[控制端记录](../.local/osd-native-2026-11-21/root-match-retry.log)
- 试验到期时控制端仍未收到硬件浮层底板的确认，宿主日志也未记录音量或亮度画刷交接。本轮未收到实机视觉反馈。修订版仍在 Explorer 中，试验控制端已退出。

## Win+A 和 Win+N

当前快捷键由 Windows 路由。`[skin] quicksettings=0`，独立 Win+A 层关闭，`ShellHost.exe` 和 `ShellExperienceHost.exe` 都加载了 `local@ydesk-control-center_0.3.0_072628.dll`。Win+A 是 Windows 快速设置加进程内样式和玻璃，Win+N 是 Windows 通知中心与日历加样式，玻璃背景由 YDesk 主进程的 `NotificationGlass` 绘制。两个面板的闪回和流畅度仍待验收。参考 `win_key_routing.h:4–9`、`main.cpp:344–351` 和 `notification_glass.h:153–270`。

### Win+A · 首帧与掉帧

- **原生样式抢先显示有具体机制。** `modules/control-center/mod/glass.cpp:1633–1648` 记录过首次打开时 XAML 树在窗口已经显示后才进入样式回调。11 月 18 日 23:23:46 在新 ShellHost 上重见 `controls met while open`，距共享资源初始化日志约 193 ms。两次只读检查间 ShellHost PID 也从 22464 换成了 27052，同一 DLL 已加载。应用事件日志中未找到对应的崩溃事件，进程更换原因未确定。首开问题需要覆盖宿主生命周期，日志无法确认用户看到原样式的帧数。
- **界面线程上仍有同步捕获。** `Shown`、`Tick`、`Settled` 可调用 `BehindWindows::Update`。三个窗口的上限限制次数，单次 `CreateForWindow`、创建捕获会话或 `StartCapture` 仍可阻塞。历史 Shell 日志曾记录 3.5 秒的颜色到 `shown` 间隔。11 月 18 日 YDesk 自身日志也记录同类 API 在本进程界面线程多次阻塞 421–1203 ms。当前 Win+A 记录可配对的 10 次样式→`shown` 内部区间为 2–167 ms，23:38 带 3 个背景窗口的一次是 21 ms。本轮无现成键到首帧、实际帧间隔或长卡顿同时段数据。参考 `CURRENT_STATE.md` 的 11 月 15 日记录、`glass.cpp:563–586,1336–1358,1520` 和冻结版 `behind_windows.h:174–212`。
- **后续帧要另外计量。** 玻璃重绘上限约 30 Hz，XAML 动画和桌面合成实际呈现频率需单独观测。23:38 层数日志显示 19 个玻璃部件中 13 个参与绘制。23:23 的跨面板切换还启动了对 Win+N 原生窗口和 YDesk 通知玻璃窗口的背景捕获，候选应排除确认属于其他 YDesk/Shell 面板的窗口。

建议的候选改动是让适配过的原生控件先使用已准备的材质和颜色显示，缓存未命中时使用稳定的主题色和低成本底材，禁止首帧等待捕获或同步 GPU 读回。把新建、关闭和失败重试等捕获工作交给专门的工作线程，按 HWND、监视器和打开序号接收最新结果。UI 线程只接收可用帧与更新合成；资源跨线程交接要显式同步，快速关开、跨面板切换或宿主销毁时要丢弃过期结果。`CreateFreeThreaded` 只改变帧事件的回调线程，会话初始化仍需主动迁移。先核对首帧，再以成对录屏或 ETW 验证长帧来自捕获、XAML 还是 GPU。 [Windows Graphics Capture 帧池](https://learn.microsoft.com/en-us/uwp/api/windows.graphics.capture.direct3d11captureframepool.createfreethreaded?view=winrt-26100) [微软 XAML 性能分析](https://learn.microsoft.com/windows/apps/performance/winui-perf)

### Win+N · 背景交接与错误变暗

`ShellExperienceHost` 沙箱日志在 23:38:19.237 收到 YDesk 的有效亮度 0.96，.247–.252 三次窗口抓取失败，.253 记为 `shown`，.306 才确认 `background ready`。约 346 ms 后，日志又将亮度从 0.96 更新为 0.00 并进入深色。这验证了错误变暗和 53 ms 的背景交接区间，仍需逐帧画面确认用户所说的旧界面与各阶段的对应关系。日志位于 `%LOCALAPPDATA%/Packages/Microsoft.Windows.ShellExperienceHost_cw5n1h2txyewy/AC/Temp/ydesk-control-center.log` 的 3497–3514 行。

`ApplyBeacon` 已将沙箱标为 `noCapture`，但 `Shown`、`Tick` 和 `Settled` 还会刷新捕获，`Relook` 还会读取宿主自己抓到的屏幕颜色。候选优先切断这条错误输入，保留来自 YDesk 的亮度、卡片和可读的暂用底色。若实拍仍有闪回，再把交接确认绑定到本次打开和对应 HWND，保持暂用底色直到正确玻璃帧完成。参考 `glass.cpp:1275–1307,1341–1344,1415–1440,1510–1523`。

**候选已编译。** 在隔离工作树将 Win+N 的亮度来源限定为 YDesk，停止通知宿主内的壁纸和窗口捕获，并跳过不可见玻璃的绘制。保留原有控件、布局、玻璃就绪判断和临时底材。补丁在 `.local/native-ui-restyle-2026-11-18/win-n-backdrop.patch`，通过 `git diff --check` 和 `git apply --check`。用 11 月 15 日冻结引擎头文件和本机 Windhawk 编译器生成 `local@ydesk-control-center_0.3.0_234634.dll`，SHA-256 为 `03AE1BCE06CABC93FAA3AA03D00C6A464EE4970E462A5FD967D95F7DC2D81C9A`。当前已安装版本仍是 `…_072628.dll`。首帧闪回、实际光学效果和性能尚无候选的实机数据。

### 实机验收

用相同壁纸、缩放和背景窗口比较现版与候选。覆盖冷开、热开、快速交替 Win+A/Win+N、重复开关、状态栏入口、亮暗背景及多窗口遮叠。记录按键到首个正确样式帧、面板稳定时间、长帧和掉帧分布。本机报告 2560×1600、240 Hz，60 fps 录屏足以查较长闪回，逐刷新周期需用桌面合成事件或对应采样率；同时检查 Wi-Fi、蓝牙、音量输出选择、日历、通知、Esc 和焦点返回。关闭 YDesk 或玻璃超时时仍能操作原生控件。生产验证需要该版本的回滚 DLL 和明确部署批准。

本轮重新编译并运行了 `win_key_routing_test`、`shell_notification_probe_test` 和 `ui_lifecycle_dispatch_test`，均通过。这些测试覆盖快捷键决策和查询/调度生命周期。实机画面和性能仍需上述验收。

## 其余界面

| 界面 | 当前状态 | 可验证的改造路线 |
|---|---|---|
| Win+Space | 当前启用原生 Acrylic 和 24 DIP 圆角规则。YDesk 按 `Shell_InputSwitchTopLevelWindow` 移动窗口，快捷键交给 Windows。 | 先捕获实际打开的 HWND 和 PID。安装的 Explorer Taskbar Styler 特别处理该类，空闲时整屏的 TextInputHost CoreWindow 不足以识别浮窗。然后只改切换器根节点，验证正反切换、Esc、焦点与多屏 DPI。参考 `native_input_anchor.h:16–57`、`shell-surfaces.json:9–35`。 |
| Win+V | 原生剪贴板历史。YDesk 内部备用面板功能不完整，且延迟粘贴没有验证原目标 HWND。 | 保留原生 Win+V。找到活动面板的具体根节点后实验改材质，验收固定项、图片、同步和焦点。参考 `productivity_tools.h:87–89`、`status_panels.h:857–909`。 [微软剪贴板说明](https://support.microsoft.com/en-us/windows/apps/using-the-clipboard) |
| Win+H | Windows 语音输入，确切绘制宿主待抓取。 | 用空白编辑器观察活动窗口元数据，确认具体根节点后再评估样式。验证麦克风状态、键盘导航、自动标点和输入焦点。 [微软语音输入说明](https://support.microsoft.com/en-us/accessibility/windows/use-voice-typing-to-talk-instead-of-type-on-your-pc) |
| 输入法状态和候选窗 | YDesk 状态栏已读取前台键盘布局与部分 IMM 状态。候选窗能力随微软拼音、搜狗等输入法变化。 | 分别验证状态指示和候选窗。先使用各输入法支持的主题能力；TSF 的自绘候选能力需要应用线程和输入法共同参与。参考 `status_services.h:274–305`。 [微软 TSF 文档](https://learn.microsoft.com/en-us/windows/win32/tsf/uiless-mode-overview) |
