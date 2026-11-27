# YDesk 输入界面材质迁移研究

日期为 2026-11-20。本机为 Windows 11 25H2，版本 26200.9974。本轮核对了交接记录、YDesk 代码、运行进程模块和微软公开接口。未改动运行中的桌面。

## 结论

现阶段保留微软拼音和日语输入法。先确认每个原生面板的可见背景由哪一层绘制，再试验用原生控件保留文字、图标、焦点、布局和操作，由 YDesk 渲染果冻玻璃。系统表情、剪贴板和听写有各自的功能入口。即使 YDesk 注册了新的输入法，这些面板也仍需单独迁移。

如果原生候选窗找不到稳定、可单独更换的背景，并且需要在常用应用中统一候选窗外观，可开发自己的 TSF 输入法前端。中文可评估 librime，日文可评估 Mozc。候选排序、词库、联想、学习记录和输入习惯会随引擎变化。分发前需逐项核对引擎、词库和附属组件的许可。微软公开的 TSF 接口没有提供一个供第三方全局复用微软拼音或微软日语转换引擎的入口。参见 [微软 IME 要求](https://learn.microsoft.com/en-us/windows/apps/develop/input/input-method-editor-requirements)、[librime](https://github.com/rime/librime)、[Mozc](https://github.com/google/mozc)。

## Claude 的尝试确认了什么

- [交接记录](../PLANS/INPUT_METHOD_UI_HANDOFF_2026-11-20.md) 记录了 `TextInputHost.exe` 的常驻全屏 `CoreWindow`。两次窗口采样没有观察到相关窗口的新增或移动。其中一棵 XAML 树在面板打开时没有新元素，旧节点的可见性、尺寸、变换和画刷是否发生变化仍待核对。曾做过红蓝底材试探，测试时未看到面板打开，结果未知。
- 本机同一进程加载了 `Windows.UI.Xaml.dll`、`Microsoft.UI.Xaml.dll`、`InputApp.dll`、`TextInput.DictationUI.dll`、`ClipboardServer.dll`、`advancedemojids.dll`、候选建议模块和 `edgehtml.dll`。模块列表不足以确定某个可见页签的渲染后端。中日文候选列表也应分别确认所属进程、线程和区域。
- [Win+N 的本机记录](../CURRENT_STATE.md#2026-11-20-claude-takeover-of-the-windhawk-exit-winn-cause-found-and-fixed) 提供了可复用的排查方法。原探测漏了通知中心的 XAML 视图，面板打开后扩充连接才定位到通知和日历的实际背景节点。输入面板需要独立验证。微软的 [XAML Diagnostics](https://learn.microsoft.com/en-us/windows/win32/api/xamlom/nf-xamlom-initializexamldiagnosticsex) 用于诊断，针对具体系统 UI 节点的样式适配要随 Windows 更新复验。
- YDesk 现有 [ShellGlass](../native/ydesk/src/shell_glass.h) 根据可识别窗口及面板区域追踪背景，配合 [交接协议](../native/ydesk/src/shell_glass_protocol.h) 同步呈现。现有 [加载器](../native/inject/tools/xamldump.cpp) 的目标范围未覆盖 TextInputHost。输入面板需要取得内部区域、坐标变换和正确的合成层级后，才可以复用渲染与同步机制。`CoreWindow` 的全屏边界无法用作玻璃形状。Windows Graphics Capture 可以取得画面供取样，无法把已经合成的字、图标与背景拆回可单独编辑的层。给整个窗口设透明度也会削弱控件可读性。参见 [Windows Graphics Capture 窗口接口](https://learn.microsoft.com/en-us/windows/win32/api/windows.graphics.capture.interop/nf-windows-graphics-capture-interop-igraphicscaptureiteminterop-createforwindow)、[Windows 系统底材](https://learn.microsoft.com/en-us/windows/apps/develop/ui/system-backdrops)。

## 按界面选择实现

| 界面 | 推荐实现 | 优先验证 |
| --- | --- | --- |
| 微软拼音、微软日语候选窗 | 保留当前输入法，分别定位候选窗底材。找到可交接的背景后，让 YDesk 渲染玻璃，输入法继续管理候选、组字和按键。 | 光标附近定位、翻页、数字选词、Esc、Enter、鼠标选词、不同 DPI 和前台应用。 |
| Win+.、Win+;、Win+V | 保留系统面板，先找表情与剪贴板共享的外框，再核对各页签的背景。 | 原位置、搜索、表情与 GIF、剪贴板固定与同步、选中后回到输入框。 |
| Win+H | 优先找微软原生听写条的背景，保留 Windows 听写、光标位置与隐私设置。YDesk 已有单独的听写条，完整行为仍待验证。 | 麦克风许可、自动标点、文字提交、前台应用焦点、面板原位置。 |
| Win+Space | 继续使用 [YDesk 自绘切换器](../native/ydesk/src/input_switcher.h)，核对是否需要用完整 TSF 配置身份处理同语言的多个输入法。 | 同语言配置的精确选择、按住 Win 连续切换、Shift 反向、Esc、焦点恢复。 |
| 触摸键盘、手写和第三方候选窗 | 分别识别宿主、布局和输入协议后再定路线。 | 软键盘尺寸、触摸命中、手写转文字、第三方候选窗所有权。 |
| YDesk Toolkit | 沿用现有 YDesk 玻璃。 | 与其他输入面板的材质和可读性一致。 |

Win+V 的公开 API 支持查询历史、删除条目与把历史条目设为当前剪贴板，单凭这些接口无法获得原面板固定、手动同步、布局和焦点行为的完整对等实现。独立自绘的剪贴板不适合这次保留系统能力的目标。参见 [Clipboard API](https://learn.microsoft.com/en-us/uwp/api/windows.applicationmodel.datatransfer.clipboard?view=winrt-26100)、[微软文本输入工具](https://support.microsoft.com/en-gb/accessibility/windows/use-a-screen-reader-to-explore-and-navigate-different-keyboard-and-text-tools-in-windows)、[微软语音输入](https://support.microsoft.com/en-us/accessibility/windows/use-voice-typing-to-talk-instead-of-type-on-your-pc)、[TSF 输入配置](https://learn.microsoft.com/en-us/windows/win32/api/msctf/ns-msctf-tf_inputprocessorprofile)。

## 自研前端的适用范围

在 YDesk 自己的文本控件里，可以先试微软 TSF 文档的 UI-less 模式。应用给自身的文本服务线程注册 `ITfUIElementSink`，在输入法提供候选元素时自行绘制；交互能力取决于输入法是否提供对应接口。这条路线适合验证候选窗的材质、光标位置和交互，覆盖范围是参与协作的应用。参见 [TSF UI-less 模式](https://learn.microsoft.com/en-us/windows/win32/tsf/uiless-mode-overview)、[候选交互](https://learn.microsoft.com/en-us/windows/win32/api/msctf/nn-msctf-itfcandidatelistuielementbehavior)、[文本区域坐标](https://learn.microsoft.com/en-us/windows/win32/api/msctf/nf-msctf-itfcontextview-gettextext)。

注册 YDesk 自己的 TSF 输入法后，用户可在 Windows 中选择它。YDesk 可以在由输入法负责显示的上下文制作候选窗，并复用现有中日文引擎。工程量主要在组字、候选排序和用户词库、跨应用的光标与焦点、无障碍、高 DPI 和兼容性。对要求 UI-less 的应用仍需遵循宿主显示策略，密码框、安全桌面及特殊应用单独验证。参见 [微软 IME 要求](https://learn.microsoft.com/en-us/windows/apps/develop/input/input-method-editor-requirements)。

## 下一阶段的验证门槛

1. 第一组观察只开一个微软拼音候选窗。对照开始组字、翻页及关闭时的屏幕范围和视图变化。再分别用相同探测观察微软日语候选、系统表情和 Win+V 的页签切换。记录节点标识、位置和状态，不采集键入内容或剪贴板历史。
2. 取得单一面板的背景节点后，只做临时底材替换实验。明确看到背景变色，原控件的内容、区域和输入命中保持一致。原始画刷可恢复，Windows 版本与节点匹配失败时保持原生。运行时更改系统宿主需要另行获得本阶段授权。
3. 接入玻璃时只绘制内部卡片。在当前应用画面对应的玻璃首帧已经就绪后才清除原生底材；区域改变、应用退出或渲染失联时恢复原生背景。先验证应用窗口在后方时首帧采样正确，再测闲置后重开、位置和 DPI 变化、输入焦点与键盘手感。通过实际桌面画面和操作后再扩到下一块。

## 第一轮定位结果

- 本机加载的 `InputApp.dll`（文件版本 `2609.28000.0.0`）含有 `InputApp/CandidateControlPage.xaml`、`InputApp/ExpressiveSuggestionUIPage.xaml` 和 `InputApp/DictationControlPage.xaml` 三条页面资源引用。其建议面板模块的 WinMD 类型表确认 `SuggestionUIContainer` 继承 `Windows.UI.Xaml.Controls.UserControl`，`SuggestionUIStyles` 继承 `Windows.UI.Xaml.ResourceDictionary`。模块还引用 `Windows.UI.Xaml.Controls.WebView`。这些记录提供了查找 XAML 视图的起点；哪个既有元素实际绘制各面板的底材仍待运行时确认。
- 在两个 DLL 中均发现 `AcrylicThemeBrush`、`AccentAcrylicThemeBrush`、`OverlayAcrylicThemeBrush` 和 `OverlayAccentAcrylicThemeBrush` 标识。四个名称在多个页面共享，实际面板定位后应从对应元素的背景属性入手。全局替换同名资源可能影响其他输入页。
- 已构建本地探测器 [input_view_probe.cpp](../.local/input-method-ui-2026-11-20/input_view_probe.cpp)。它订阅输入宿主的出进程窗口事件并读取 UI Automation Raw View 中的类名、可见状态和边界。范围包含 `TextInputHost`、`ChsIME`、`ctfmon` 和存在时的 `JpnIME`。它不读取候选词、剪贴板内容或键盘按键。空闲运行验证了窗口监听和坐标输出，面板打开时需要实际采样。参见 [微软 UI Automation 缓存](https://learn.microsoft.com/en-us/windows/win32/winauto/uiauto-cachingforclients)、[出进程 WinEvent](https://learn.microsoft.com/en-us/windows/win32/api/winuser/nf-winuser-setwineventhook)。
- [首次观察日志](../.local/input-method-ui-2026-11-20/active-view-observation.txt) 在 220 秒内完成 465 次采样，只看到空闲的 `CoreWindow`、隐藏的 `IME` 和 `CicLoaderWndClass`，这段采样未取得面板显示的证据。未更改画刷，也未加载新的宿主内诊断模块。

## 用户实际打开后的结果

- [活动日志](../.local/input-method-ui-2026-11-20/active-view-105311.txt) 捕获了 `TextInputHost` 中不同线程拥有的两个 `Windows.UI.Core.CoreWindow`。拼音候选条命中 XAML，测得其中一次范围为物理像素 `1014,1164,1915,1273`，之后多次在输入位置变化时跟随移动。表情／剪贴板测试期间，另一窗口命中的内部 UI Automation 框架为 `MicrosoftEdge`。该结果只确认面板中存在 WebView 内容，外框的材质来源仍待逐个验证。
- [窗口层级读回](../.local/input-method-ui-2026-11-20/observed-window-frames.json) 显示两个 `CoreWindow` 分别嵌在两个不同的 `ApplicationFrameWindow` 里。空闲时外框被 DWM 隐藏。此前只跟踪全屏顶层窗口，漏掉了这两个有独立几何区域的子窗口。新版探测器会跟踪对应子窗口、父级、边界和 DWM 隐藏状态。
- 新版构建通过。[复测日志](../.local/input-method-ui-2026-11-20/frame-view-verified.txt) 完成 285 次采样，期间只观测到空闲窗口，仍没有 Win+V 与 Win+. 的独立对照。第一轮的两个窗口都是只读证据，画刷和 YDesk 的运行配置未变更。用于确认背景节点的宿主内诊断还未执行。

## 微软拼音底材的只读现场验证

- 用户批准一次只读 XAML 诊断。当微软拼音横向候选条实际打开后，`CandidateControlPage` 下的 `CandidateWindowControl` 包含 `ChineseHorizontalCandidatePanel`，模板名为 `TEMPLATE_PART_CandidatePanel`。该模板下无名 `Border` 的 `Background` 是 `Windows.UI.Xaml.Media.AcrylicBrush`。其直接子节点 `Grid#CandidateWindowThemeBackgroundFrame` 的 `Background` 是 `Windows.UI.Xaml.Media.SolidColorBrush`。见 [画刷日志](../.local/input-method-ui-2026-11-20/candidate-brush-21564.log)。
- 首次读取的外层位置为视图内 `(10,18)` DIP，尺寸约 `581.3×37.3` DIP。内层约为 `(11.3,19.3)` 与 `578.7×34.7` DIP。后续读取到外框宽度变化为约 `586` 和 `642` DIP。因此材质应跟随内层节点的变换和外层边界，不能用全屏根节点或候选 HWND 的固定大小。按钮与选中项位于更深的独立节点。
- 首轮适配宜先把两层背景作为同一组识别条件。限定在 `ChineseHorizontalCandidatePanel` 内，由命名内层回溯到其 `Border` 父级，先确保 YDesk 在正确坐标交付当前背景首帧，再交接两层画刷。候选项、按钮和输入交互继续由原生模板负责。此轮只读取，没有改变任一画刷、YDesk 或 Windhawk 的运行配置。日语、Win+. 与 Win+V 的底材节点仍需分别确认。
- 诊断结束后，六个订阅均返回 `S_OK` 并解除。诊断 DLL 仍由本次 `TextInputHost` 进程映射，直到宿主自然退出。没有重启宿主。Windhawk 服务读回为 `Stopped`。

## 微软拼音玻璃试用构建

- [构建脚本](../scripts/Native/Build-PinyinGlassPreview.ps1) 生成独立的 90 秒试用程序和配套适配器。试用程序定位已确认的微软拼音候选窗口，按 XAML 外层 `Border` 提供的实际区域绘制。复用 YDesk 的窗口采样和玻璃渲染。正常 YDesk 启动路径没有开启此试用。
- 两层背景以临时 XAML 动画同步置透明。停止动画后，控件读取自己的原始或已更新的底材值。只有当前屏幕区域的绘制序列与候选窗口一致、窗口采样就绪且玻璃确实位于原生外框下方时才允许交接。失配、超时及试用程序退出会撤销交接。测试用圆角为 10 DIP，真实视觉仍需确认。
- 窗口协议的本进程及跨进程测试通过，包含候选区单卡限制、边界、布局序列和呈现过期。离屏 Windows XAML 测试通过，确认两层透明及画刷恢复，包括试用期间修改的底层值。YDesk 本体及既有外壳适配器也编译通过。此阶段没有加载会写入画刷的试用适配器，桌面上首次打开的视觉效果仍待验证。

## 首次 90 秒桌面试用

- 试用经批准于 11:23 启动，XAML 挂接返回 `S_OK`。用户输入期间，适配器在多个候选条位置和宽度上发布布局。没有收到呈现或画刷交接的成功记录，视觉试用未通过。[试用状态](../.local/pinyin-glass-preview/trial-112303-state.txt)
- 首轮外部观察查询接收窗口时遗漏了准确窗口标题，无法用该日志的接收窗口字段判断失败环节。后续按标题查到接收窗口，但候选条当时已关闭。只读层级检查中，关闭状态的输入外框不在普通窗口枚举中，候选条显示时的枚举与堆叠关系仍需确认。[层级检查](../.local/pinyin-glass-preview/trial-112303-z-read.txt)
- 到期后，试用进程和窗口均已退出，候选窗口的布局与交接属性为零，原 `TextInputHost` 仍在运行，Windhawk 仍为 `Stopped`。试用 DLL 仍映射在原宿主内，随宿主自然退出卸载。[退出核对](../.local/pinyin-glass-preview/trial-112303-exit.json)
- 后续构建统一在每显示器 DPI 感知上下文中读取候选区的 Win32 客户区范围，补充尺寸、捕获、窗口顺序分阶段日志。当外部窗口无法稳定放在输入框下方，评估在候选框自己的 XAML 层内承载 YDesk 的玻璃画面。

## 本机定位输入窗口的采样层级

- 第二次桌面试用期间，候选条实际可见（DWM cloak 为 0），外框却始终未出现在 `EnumWindows` 返回中。YDesk 因无法确认背景采样起点而拒绝交接。尺寸变化时也观察到短暂的旧布局和新窗口尺寸不同步，变化完成后仍由外框无法枚举阻塞。[试用状态](../.local/pinyin-glass-preview/revision2/trial-115456-state.txt) · [渲染日志](../.local/pinyin-glass-preview/revision2/preview.log)
- 本机 `GetWindow(frame, GW_HWNDNEXT)` 可以从该外框向下遍历到前台应用。候选版新增有数量上限和重复句柄检查的层级快照作为备用采样路径。玻璃窗口放置完成后仍需验证它确实位于原生框下方，再显示并确认交接。现有调用不使用这条备用路径。[层级快照](../.local/pinyin-glass-preview/revision2/trial-115456-frame-order.txt) · [微软窗口枚举限制](https://learn.microsoft.com/en-us/windows/win32/api/winuser/nf-winuser-enumwindows) · [微软窗口相对顺序](https://learn.microsoft.com/en-us/windows/win32/api/winuser/nf-winuser-getwindow)
- 修正版已在本机挂接，画刷恢复和交接协议测试均通过。90 秒试用以及随后按候选条打开来触发的 105 秒观察均未捕获到候选条展开。试用进程已退出，未取得桌面玻璃呈现或画刷交接证据。Windhawk 保持停止。[第二轮状态](../.local/pinyin-glass-preview/revision3/trial-115732-state.txt) · [触发结果](../.local/pinyin-glass-preview/revision3/armed-trial.json)

## 候选条自身的 XAML 玻璃层

- 用户反馈各输入界面仍显示原样。前一轮候选对接使用 YDesk `LiquidGlass` 可读面板配方，本机默认 Field 引擎。它限于微软拼音横向候选条，日志没有画刷交接，不能据此判断玻璃的实机外观。日语、Win+.、Win+V 等未包含在该试用中。
- 当前实验把 YDesk 玻璃放入已识别的候选区背景 Grid，位于其候选文字和按钮后方，层不参与点按。沿用现有跨窗口采样，仅在实际背景帧可用后暂时替换原生画刷。试用结束时先恢复原生画刷，再移除玻璃层。此路径无需创建可见的外置玻璃窗口。
- XAML 画刷恢复、交接协议和候选构建均通过。11/20 12:24 的本机试用返回挂接成功，监测期间没有生成内部玻璃帧或交接记录。到期后的试用进程、窗口、布局属性和交接属性均已清除。桌面视觉未通过验收。[退出核对](../.local/pinyin-glass-preview/in-host/trial-122456-exit.json)

## 2026-11-21 候选条本机检查

- 检查程序在当前 Windows 会话内保持运行，等待输入宿主创建候选页。适配器从该 XAML 视图所属线程读取 CoreWindow，通过窗口类、宿主和同一会话检查建立关联。窗体句柄以当次运行发现的值为准。[微软 CoreWindow 接口](https://learn.microsoft.com/en-us/windows/win32/api/corewindow/nn-corewindow-icorewindowinterop)
- 此版仍先验证微软拼音横向候选条。结束独立检查进程即收回适配器的绘制授权，随后由输入宿主恢复原生画刷。Windows 输入宿主退出后，检查进程随之结束。
- Windows 11 26200.9974。检查程序于 01:00 挂接本机输入宿主 12456，控制端进程为 12772。XAML 订阅成功，画刷恢复与布局协议测试通过。是否出现替换后的画面，以候选条打开时的呈现日志和用户检查为准。[本机宿主日志](../.local/pinyin-glass-preview/live-2026-11-21/host-preview.log)

### 透明 Studio 材质

- 用户报告候选条无变化，空白测试窗口用真实拼音按键也复现原生白底。该次已连接六个 XAML 视图，仍没有识别到实际候选条的日志。素材参数与窗口定位需分别验证。
- Studio 作为该候选条的首选引擎，附加暗度设为零。本机无覆盖 Studio 配方，当前采用默认零色罩、低模糊和边缘折射。适配器从已载入的 XAML 树里找经验证的两层背景，连到对应视图后才启动绘制。构建、画刷恢复和窗口交接测试通过。
- 扫描版于 01:16 启动，进程为 20888。观察到输入宿主 XAML 根节点及成功订阅，实际候选条绑定和玻璃呈现以随后日志为准。[本机宿主日志](../.local/pinyin-glass-preview/clear-studio-root-2026-11-21/host-preview.log)

### 实机呈现

- 通过隔离文本框打开真实拼音，窗口事件确认候选条位于 `TextInputHost` 的线程 15552。先前订阅日志只发现线程 15388 的全屏根视图。改版通过宿主的 UI dispatcher 和 CoreApplication 视图主动访问相应 XAML 内容，并扫描已打开的弹出层。[窗口观察](../.local/pinyin-glass-preview/clear-studio-root-2026-11-21/live-window-observation.txt) · [微软 XAML dispatcher](https://learn.microsoft.com/en-us/windows/win32/api/xamlom/nf-xamlom-ixamldiagnostics-getdispatcher)
- 实机于 01:21 看到 Studio 透明折射和边缘高光。日志记录 Studio 帧成功绘制及两层原生底材接管。数字 1 能选中并输入候选内容。继续输入改变候选布局时，第一版出现一次短暂原生回退，随后在约 365 毫秒内再次接管。[本机宿主日志](../.local/pinyin-glass-preview/dispatcher-studio-2026-11-21/host-preview.log) · [交接日志](../.local/pinyin-glass-preview/dispatcher-studio-2026-11-21/preview.log)
- 01:23 部署候选条宽度变化修正。相同的原生背景节点在尺寸改变时保留玻璃交接，短暂的 HWND 与 XAML 更新差允许同一视图继续绘制。实机输入 `nihao` 后追加 `ma`，两次布局更新仍保留玻璃，未记录原生底材回退。首次打开等待背景帧，测试这一轮约半秒后完成交接。预览进程 33932 留在当前 Windows 会话供检查。[最终版交接日志](../.local/pinyin-glass-preview/studio-resize-2026-11-21/preview.log)

### 同日切换为当前透明果冻

- 用户确认上一版透明有效，并要求先采用当前 YDesk 的透明果冻。输入材质使用 Field 的边缘高光与内侧薄影，面板中央由桌面合成器直接透底。实测过渡版的 Windows Graphics Capture 在窗口最大化时会短暂拉伸旧画面。新版无需采集应用或壁纸的图像。独立渲染检查得到中心 Alpha 0、边缘 Alpha 116、面板外 Alpha 0。
- 已安装采用该材质的 YDesk，覆盖现有 Win+Space、YDesk 的 Win+H 和运行时 Toolkit。Toolkit 的独立恢复窗口继续由原有轻量路径提供。部署脚本校验新旧 EXE 的 SHA-256，并保留原 EXE。此次只替换 YDesk 主程序。[YDesk 回退](../.local/input-jelly-2026-11-21/Update-InputGlass.ps1)
- 本会话新版检查器支持分别绑定多个输入窗口。中日文候选列表替换候选页内的两层背景。Win+.、Win+; 和 Win+V 共用的页使用已实测定位的 `SuggestionUIGrid` 与 `SuggestionUIContainerGrid`。各快捷键仍由原入口处理。日语候选框在浅色测试窗口已看到后方文本框的边线，宿主记录 Field 绘制与背景交接成功。表情与剪贴板页需分别确认内部页签的实机外观。[输入宿主日志](../.local/input-jelly-2026-11-21/all-panels/host-preview.log)
