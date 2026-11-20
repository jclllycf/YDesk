# 输入法界面（YDesk 材质）交接 · 2026-11-20

交给：GPT。写于 2026-11-20，由 Claude 在 YDesk 项目内完成了前半段调查和若干实现。请先读本文，再读 `CLAUDE.md`、`CURRENT_STATE.md`、`RESEARCH/NATIVE_UI_RESTYLE_FINDINGS_2026-11-18.md`。Windhawk 退出工作已由 Claude 接手，本文件范围**只有输入法相关界面**。

## 用户要什么（原话意思，不要降级）

- 整个输入法界面都换成 **YDesk 自己绘制的透明果冻玻璃材质**（和 Dock、Win+A 同一种：透明、折射、边缘高光、只在文字下面磨砂），**不是**磨砂整块、**不是**半透明灰、**不是** Windows 设置里的“自定义主题”背景图。
- **画面（布局、图标、顺序）必须和 Windows 原生一致，只换材质。** 用户明确说“就像 Win+A 那样的改法”。
- 不依赖 Windhawk。不使用用户自己开发的 MCP、agent、skill、plugin。不用 Codex CLI。不推远程。
- 涉及的界面：
  1. Win+Space 输入法切换列表（已完成，见下）。
  2. Win+. / Win+; 表情面板（标签：最近、表情、GIF、颜文字、符号、剪贴板；搜索框；表情网格）。
  3. Win+V 剪贴板历史（就是上面面板的剪贴板标签）。
  4. Win+H 语音输入条。
  5. 中文拼音候选条（“1 啊 2 阿 …”，右侧有翻页和表情按钮）。
  6. 日语候选框（“Press Tab to select”，带搜索图标、上下箭头、底部工具条）。
  7. YDesk Toolkit（已完成）。

## 已完成并已提交、已部署

提交 `7cfd1ad`、`275abc1`、`56ebb95`、`ec8c09f`、`234db31`。

- **Win+Space**：`native/ydesk/src/input_switcher.h`。自绘列表，版面复刻原生（ENG/拼/あ 标记、语言名、第二行键盘或输入法、选中项浅色底、顺序按 `HKCU\Control Panel\International\User Profile\Languages`）。透明玻璃，只有字下磨砂（`StatusPanel::MakeClear()`，见 `status_panels.h`）。按住 Win 再按空格打开，空格步进，Shift+空格后退，松开 Win 确认，Esc 取消，点击也可选。切换通过 `WM_INPUTLANGCHANGEREQUEST` 发给之前的前台窗口。**真实按键流程未测试**（合成 Win 键会让开始菜单弹出，用户打断过两次）。
  - Win 键拦截：`win_keys.h` / `dock.h` 的 `WinKeyOwn`，`[winkeys] space=1`（设置里有开关，改后需重启 YDesk）。
  - 注意已知风险：同语言多输入法/TSF 配置的匹配（目前按语言 ID）、Shift 作为 Win+Space 修饰键的处理。
- **Win+H**：`native/ydesk/src/voice_typing.h`。横向胶囊（麦克风、状态文字、中/EN 切换、关闭），位置读 `HKCU\Software\Microsoft\TabletTip\1.7` 的 `OptimizedDictationPanelRelativeXPositionOnScreen/Y...`（单位 1/100000，用户机器约 51%/91%，即屏幕下方居中）。听写用 `Windows.Media.SpeechRecognition`，文字用 `SendInput` Unicode 打进原窗口，面板不抢焦点。用户机器上“在线语音识别”隐私开关当前是关的（`0x80045509`），打开前只会显示提示。听写效果未测。
- **Toolkit**：`toolkit.h`（朴素窗口兜底）+ `toolkit_glass.h`（YDesk 运行时用玻璃面板）。Ctrl+Win+Y 由恢复守护进程注册（`recovery.h`）。
- 状态栏相关通用能力：`StatusPanel` 现有虚函数 `TakesFocus/CloseOnOutsideClick/Closing/Message/Key`，`MakeClear()`，`Gpu::MakeEmoji()`（彩色表情文字面）。

## 试过且**被用户否决**的做法（不要重复）

1. **自绘 Win+V / Win+. 面板**（提交 `275abc1`，已在 `56ebb95` 删除）。用户说：要的是整个输入法界面换材质，而不是右上角单独一个剪贴板面板；位置也必须和原生一样。
2. **Windows 设置里的文本输入自定义主题**（`HKCU\Software\Microsoft\TabletTip\1.7\SelectedThemeLight/Dark` 的背景图）。用户明确不要：与整体 YDesk 不统一，且不是果冻玻璃。
3. **Windhawk 样式模组**（Windows XAML Styles、Solid Mist 之类）：用户不接受依赖 Windhawk。
4. 把 Win+H 放在右上角：用户要求与原生位置一致。

## 调查结论（本机 Windows 11 26200.9974，已验证事实）

- 相关界面全部在 **`TextInputHost.exe`** 里。它加载 `InputApp.dll`、`InputHost.dll`、`TextInput.dll`、`TextInput.DictationUI.dll`、`advancedemojids.dll`（表情）、`WindowsInternal.ComposableShell.Experiences.SuggestionUIUndocked.dll`（候选/建议）、`ClipboardServer.dll`、`edgehtml.dll`、`chakra.dll`、`Windows.UI.Xaml.dll`、`Microsoft.UI.Xaml.dll`（系统自带 CBS 版，路径 `C:\WINDOWS\SystemApps\Microsoft.UI.Xaml.CBS_8wekyb3d8bbwe\`）。
- 该进程只有**一个**一直存在的全屏顶层窗口：类 `Windows.UI.Core.CoreWindow`，标题 `Windows Input Experience`，范围覆盖整个屏幕，UIA FrameworkId 为 `XAML`。另有一个隐藏的 `IME` 窗口。
- **面板打开、关闭、打拼音时，系统没有创建、销毁或移动任何新窗口**（已用 120 ms 间隔的全窗口差分记录验证，两次，涉及所有非噪声进程）。这些界面是画在上述全屏窗口内部的。
- XAML Diagnostics（`InitializeXamlDiagnosticsEx`）：`VisualDiagConnection1..7` 都能连上（7 个线程），空闲树只有 10 个元素：`PopupRoot`、`FullWindowMediaRoot`、`RootScrollViewer`、`ScrollContentPresenter`、`Border`、`Frame`、`ContentPresenter`、`InputPanelPage`（`WindowsInternal.ComposableShell.Experiences.TextInputUndocked.InputApp.InputPanelPage`）、`Grid#ParentControl`、`InputPanelControl`（实际大小 0×0）。**面板打开期间，这棵树没有出现新元素**。`ParentControl` 尺寸约 1137×710，是 DPI 缩放后的整屏。
- UIA 对该 CoreWindow 在面板打开时只返回窗口自身，没有任何子元素。
- 曾用探测 DLL 把 `ParentControl` 和 `InputPanelControl` 涂成半透明红/蓝：当时没有人打开面板，**结果未观察**。这一步可以重做：附着、让用户打开面板、截图。
- 我曾对用户说“面板是网页 HTML/CSS 画的”，**这是猜测，没有证据**（`edgehtml.dll`/`chakra.dll` 可能只服务于 GIF 页）。不要当作结论。
- 鼠标悬停点测（`WindowFromPhysicalPoint` + `AutomationElement.FromPoint`）没有拿到面板信息：测试时鼠标不在面板上。该测试脚本思路可复用：让用户把鼠标停在面板的表情格、标签栏、剪贴板条目、候选条上，记录 FrameworkId/ClassName/ProcessId。
- Win+Space 切换器本身不在 TextInputHost：它是 `explorer.exe` 里的 `Shell_InputSwitchTopLevelWindow`（XAML 类 `WindowsInternal.ComposableShell.Experiences.TextInput.Common.InputSwitcher`），Windhawk 的 Taskbar Styler 曾给它换背景（见 `modules/control-center/shell-surfaces.json`）。

## 工具与做法（可直接复用）

- 构建：`scripts\Native\Build-YDesk.ps1`、`Build-Settings.ps1`。部署：`ydesk.exe --quit`，复制 `.local\ydesk\ydesk.exe` 到 `%LOCALAPPDATA%\Programs\YDesk\`，再启动。
- 开发期开面板而不弹游戏窗口之外的东西：`ydesk.exe --show-panel <name>`（`controls|wifi|media|calendar|clipboard|voice|input|toolkit|none`），状态栏 `kShowPanelMessage`。
- 截图：用 DPI 感知的 PowerShell（`SetProcessDPIAware` 后 `CopyFromScreen`），物理分辨率 2560×1600、150% 缩放。
- XAML 探测：`native/inject/tools/xaml_tap.cpp`（输出到 `C:\Users\Public`，AppContainer 进程不能写 `%LOCALAPPDATA%`）、`xamldump.cpp`。`attach` 要逐个 `VisualDiagConnectionN` 试，直到每个都成功。参考 `PLANS/NATIVE_UI_RESTYLE_PROBLEM_2026-11-18.md` 第 6 节。
- 本机已装 Windhawk 的样式引擎源码在 `C:\ProgramData\Windhawk\ModsSource\`（只当参考，GPL，不要复制进 YDesk 程序）。它们在进程内用 `FrameworkElement` 事件和 `IXamlDiagnostics` 回调套样式。
- GPT 自己的 `ShellGlass`（`native/ydesk/src/shell_glass.h`、`shell_glass_protocol.h`、`native/inject/tools/shell_glass_tap.cpp`）是一种“YDesk 在原生面板后面画玻璃，原生背景换成透明，退出时还原”的机制，目前只认 Win+A、Win+N。

## 未解决的核心问题

**怎样让 TextInputHost 内部画出来的面板底色变透明，同时 YDesk 在后面画玻璃。**

可能的方向（均未验证）：

1. 让用户**真正把面板打开着**的时候做 XAML 探测、截图、UIA、点测，确认面板到底是 XAML、WebView 还是自绘合成层。之前所有探测都发生在面板关闭时或鼠标不在面板上。
2. 如果是 XAML：找出面板层的元素名，沿用 ShellGlass 的方式（背景换透明、YDesk 画玻璃）。`SuggestionUIUndocked` 和 `InputApp` 很可能是不同的 XAML 视图/线程。
3. 如果是合成层：分析 DirectComposition 视觉树（`dcomp.dll` 的调试接口）或用 D3D11/DXGI 钩子——风险高，被 Defender 拦截的可能性大，必须先问用户。
4. **兜底：YDesk 自己重建**。用户说“如果要自制相当于自己重做一套输入法了”，目前**先放一放**，不要擅自做。

## 约束（必须遵守）

- 生产外壳、Explorer、注入、已装应用的改动需要用户明确批准，并有可回滚的快照。
- **Defender 风险已发生过**：2026-11-18 07:24 Defender 把 `ydesk.exe` 判成木马（注入 explorer 之后）。任何往系统进程注入的方案都要最小、透明，并事先告知用户。
- 不要在用户玩游戏或全屏时弹窗做测试；不要合成 Win 键（会弹开始菜单）；要用户配合的步骤要给清楚的时长和动作。
- 不推远程，不虚构 Git 作者（当前仓库本地身份是 `YDesk Dev`）。
- 不要删除 Windhawk，除非用户另行明确批准。

## 验收

- 用户亲自验收美学。每一个界面都需要真实 Windows 运行时截图、交互测试、回滚路径。
- 不要声称“完成”，除非列出了构建输出、截图、剩余缺陷和还原方法。
