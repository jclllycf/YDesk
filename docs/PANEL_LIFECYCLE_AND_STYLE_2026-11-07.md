# YDesk 原生面板修复与统一样式交接

日期：2026-11-07，America/Los_Angeles。本轮依据用户最新授权直接修复、部署并继续界面统一；未重启 Explorer、注销、重启系统或移动桌面文件。前轮 iPhone 材质/动效研究和产品规划继续保留，本文记录本轮实际代码与运行状态。

## 1. 当前结论与旧记录纠正

- 用户已实测确认：**Win+A 主面板、Wi-Fi 和蓝牙二级页面均正常进入**。这是功能反馈，不代表所有新界面已通过美术验收。
- 接手时旧的崩溃进程 15532 已不存在，ShellHost 8488 正常运行，03:15 有实际打开记录。随后 ShellHost 在 03:32:37 自行变为 39920，早于本轮首次部署 03:32:58；没有证据把这次进程更替归因于本轮更新。
- CURRENT_STATE 中“NEEDS SIGN-OUT”是 03:08 的历史快照，不能继续当作当前要求。**本轮无需用户注销。**
- 用户 03:36 左右进入页面之后，03:43:48 完成有页面玻璃的版本热卸载：`send-context=0, hosts=19`，49 ms 后 `teardown complete`；ShellHost 39920 保持运行。03:46:37 的另一次清理同样完成（15 个 host）。这些是对原故障路径的实机回归证据，不是只看编译成功。

## 2. 崩溃根因：已证实部分与推断部分

分析的是本机已存在的两份转储，未附加或暂停正在运行的系统进程：

| 转储 | 时间 | 实际在栈中的旧 DLL |
|---|---|---|
| `%LOCALAPPDATA%/CrashDumps/ShellHost.exe.11596.dmp` | 02:53 | `local@ydesk-control-center_0.2.0_024814.dll` |
| `%LOCALAPPDATA%/CrashDumps/ShellHost.exe.15532.dmp` | 03:03 | `local@ydesk-control-center_0.2.0_025113.dll` |

两者异常码均为 `0x40000015`，栈的关键链条一致：

```text
YDeskUninitializeForCurrentThread
  -> ydeskcc::Host::~Host + 0x260
     -> Windows.UI.Xaml 对象释放链
        -> DeviceFlows.DataModel
           -> __abi_WinRTraiseCOMException
              -> C++ terminate / msvcrt abort
```

**已证实**：崩溃发生于模块仍在执行的同步清理链中，且两次都落在 `Host` 析构时释放系统页面的路径。此前“模块已卸载后，Windows 才调用残留 lambda”不是这两份转储所显示的直接崩溃路径。自身 `Later` 队列仍有预防价值，但仅改队列无法解决这两次崩溃。

`Host` 原来同时保留弱引用 `panelRef` 和强引用 `Panel panel`；后者把 Windows 页面保活到模块卸载。上游生命周期函数又通过跨线程 `SendMessage` / `WH_CALLWNDPROC` 执行清理。**推断**：页面/设备模型在这个输入同步调用上下文中析构，触发 COM 调用限制或相关析构异常。历史异常的具体 HRESULT 未从这两份转储可靠解出，不能把它写成已确认的 `RPC_E_CANTCALLOUT_ININPUTSYNCCALL`。

证据文件：`.local/panels-2026-11-07/crash-11596-stack.txt`、`crash-15532-stack.txt`。离线读取器为 `tools/diagnostics/dump_stack.cpp`，使用 Windows DbgHelp、转储内存和匹配 SizeOfImage/TimeDateStamp 的本机 PE 展开栈。系统 DLL 大偏移的导出函数名只是最近导出符号，不应误当成准确私有函数名；YDesk `Host` 与卸载函数使用本机 DLL 的导出符号定位。

## 3. 本轮修复

1. `modules/control-center/mod/glass.cpp`：移除强 `Panel` 所有权，通过弱引用访问原生页面；停止新 attach/tick/deferred 工作后撤销事件、移除自己的图层、释放玻璃与捕获资源。
2. `modules/control-center/mod/ui_dispatch.h`：生命周期清理投递到所属 UI 线程正常取消息阶段；调用方等待工作完成及消息返回屏障后才继续卸载。验证消息指针来自内部待处理表；异常传回调用者。捕获资源回到其所属 UI 线程清理。
3. `Build-ControlCenterMod.ps1`：在生成文件中替换上游生命周期分派函数，原始 upstream 文件保持不变；增加 YDesk 选择器语法检查。通知引擎支持 `> * >` 祖先匹配，单纯用空格写 CSS 式后代选择器不会匹配，已修正页脚与通知规则。
4. 恢复二级页面玻璃 `kPageGlass=true`；保留白色开关圆钮资源、壁纸取色、原生列表交互和现有弹性开合，不再只用灰卡掩盖生命周期故障。
5. `Install-ControlCenterMod.ps1`：同步多进程 Include；保留上一版 DLL 供回滚/转储分析；拒绝直接热卸载已知危险旧页面版本。增加限定 0.3.0 的 Reload，用于重新评估进程范围。

这个修复仍依赖 UI 线程正常处理消息。它没有宣称解决所有系统宿主挂起场景，也没有把历史 01:46 的另一条捕获故障和本次两份转储混为一谈。

## 4. 样式推进范围

| 界面 | 本轮实现 | 验证边界 |
|---|---|---|
| Win+A 主面板、媒体卡、音量/亮度 | 保持既有 YDesk 玻璃、壁纸色与弹性动作，修正页脚选择器 | 用户确认主面板正常；本轮未重新做美术验收 |
| Wi-Fi / 蓝牙二级页 | 恢复真实玻璃，圆角 26，保留原生连接和列表功能 | 用户确认可进入；带页面对象的卸载已实测成功 |
| Cast / Win+K、Project / Win+P、声音输出 | 使用相同 `PageContent` 承载路径 | 共用代码已部署，逐页画面尚未确认 |
| Win+N 通知与日历 | `NotificationCenterGrid`、`CalendarCenterGrid` 接入玻璃卡及现有开合；统一文字和圆角 | 本轮检查时 ShellExperienceHost 被系统挂起，需唤醒后确认加载与画面；见最新状态补记 |
| Win+Space 输入法切换 | 仅给 InputSwitcher 子树换材质、白字、圆角及选中态 | Explorer 中现有 Taskbar Styler 已加载；未改输入逻辑或 IME 候选窗口 |
| 原生托盘溢出 | 统一圆角 24、低强度边缘与渐变底色 | 模块已加载；不改 YDesk 状态栏/原生任务栏布局 |
| Win+S、当前机器的 Win+C 搜索 | XAML 外壳和 WebView 内部 CSS 一起处理：搜索框、卡片、结果行、焦点态 | SearchHost 中现有 Start Menu Styler 已加载；未移除结果、提供程序或注入 JS |

输入法切换、托盘和搜索目前是**统一风格的原生主题首版**，并非都实现了屏幕采样折射和果冻形变。不能把半透明渐变命名成与 Dock 相同的真实液态玻璃。Win+N 也只有实际打开、确认图层出现后才可记为视觉完成。

这些界面不是一个宿主：ShellHost / ShellExperienceHost / Explorer / SearchHost 各有生命周期与样式边界。未把注入范围扩到任意第三方窗口；未开启文件管理器旧主题，也未覆盖系统字体、系统浅深色设置或游戏进程设置。

## 5. 部署、检查与证据

- Control Center 最终构建和安装身份见 `.local/control-center/build/latest-local@ydesk-control-center.json`、`.local/control-center/install-journal.json`；必须同时核对生成源和 DLL SHA256。
- 前一个实机验证版：`…_0.3.0_034227.dll`，SHA256 `71473A551545A76E9ECB7DE964C878C474113153EE92C2AE3FD709DFFE8DA4FB`。后续仅修正页脚选择器；最终身份以本文补记与 manifest 为准。
- `native/ydesk/tests/ui_lifecycle_dispatch_test.cpp`：200 次真实消息线程分派，检查所属线程、`InSendMessageEx` 不在同步发送上下文、无效 HWND 拒绝。使用消息专用隐藏窗口，不向用户发送按键。PASS。
- 当前工具链编译通过；主题选择器/XML 与 PowerShell 语法检查通过。
- 已观测成功的两次真实清理，见第 1 节；其后 Application 1000 未发现 ShellHost / ShellExperienceHost / SearchHost / Explorer 新崩溃。检查时刻与最终进程状态记录在本地结果 JSON，不能据此宣称长期稳定。
- `surface-theme-journal.json` 完整保存两个现有模块的值与类型：Taskbar Styler 原 15 项 → 新 23 项；Start Menu Styler 原 246 项 → 新 42 项。旧“Down Aero”规则未和新规则混用；非视觉设置保留。
- `Set-ShellSurfaceTheme.ps1 -Mode Inspect` 可刷新宿主/已加载 DLL 状态；`surface-inspect-result.json` 与 `surface-apply-result.json` 为快照，不等同于像素验收。
- `.local/panels-2026-11-07/before/` 保存本轮开始时的源码、构建/安装脚本、manifest 和安全版 DLL。新源码摘要在 `source-hashes.json`。
- 原始通知 Styler v1.8 SHA256 仍为 `16E43B8891C2680854476485300807E66BCEBAEFD20494E62E146E476D0628D6`，GPL-3.0 来源记录保留，未改动第三方仓库。

## 6. 回退和下一轮验收

以下命令从项目根目录执行，脚本会自行处理已有授权范围内的管理员操作：

```powershell
# 只查看配置/进程；Preview 检查的是待应用规则语法
./scripts/ControlCenter/Set-ShellSurfaceTheme.ps1 -Mode Preview
./scripts/ControlCenter/Set-ShellSurfaceTheme.ps1 -Mode Inspect

# 只撤回本轮的 Search + InputSwitcher/托盘主题
./scripts/ControlCenter/Set-ShellSurfaceTheme.ps1 -Mode Restore
```

Restore 在改动前比对当前值与本轮写入值；出现新编辑则拒绝覆盖。它恢复完整旧设置和旧 Disabled 状态，不删除桌面内容。Apply 中途失败会尝试补偿并把失败阶段留在 journal。已存在 journal 时不会覆盖原始备份。

Control Center 的 `Install-ControlCenterMod.ps1 -Mode Restore` 是**移除整套原生控制中心模块**的较大回退，会恢复首次 Apply 时的相关开关，并不是只撤掉本轮通知扩展。不要在用户仅反馈某个颜色时直接执行。需要局部撤回时，基于当前源码关闭相应新卡片目标，再构建更新；不要重新热装 024814 / 025113 / 030150 等已知危险页面版本。

下一轮按以下顺序观察真实画面后调整：

1. Win+N：模块加载、通知列表/日历滚动、日期选择、焦点按钮；确认玻璃在文字后、没有遮挡命中区域。尤其核验新卡片是否有背景层重复覆盖。
2. Win+Space：浅色/深色桌面背景下文字、选中态与切换功能；中文输入本身不可回归成快捷键。
3. Search：输入、中文组合输入、结果选择、键盘焦点、网页区域颜色一致；检查 WebView 更新后 CSS 选择器是否仍命中。
4. 托盘溢出：显示隐藏图标、点击和右键操作；不改变主任务栏布局。
5. 每个宿主分别完成“打开 → 子页 → 关闭 → 热卸载 → 再打开”；至少一轮主副屏/DPI、纯白窗口和较暗桌面背景。技术通过和用户视觉满意分别记录。

用户没有认可深色效果为最终基线；当前深色主题首版仅为与已部署 YDesk 表面一致的过渡实现。后续浅深色与透亮度应继续按 iPhone 实录、完整材质报告和人眼对比推进，不能再次把“深色的问题不明显”写成“用户已经认可”。

## 7. 官方资料及代码依据

- [C++/WinRT weak references](https://learn.microsoft.com/en-us/windows/uwp/cpp-and-winrt-apis/weak-references)：引用生命周期与事件处理的边界；不是保留任意系统页面的理由。
- [C++/WinRT event handling](https://learn.microsoft.com/en-us/windows/uwp/cpp-and-winrt-apis/handle-events)：事件撤销与对象生存期。
- [InSendMessageEx](https://learn.microsoft.com/en-us/windows/win32/api/winuser/nf-winuser-insendmessageex)：分辨同步发送消息上下文。本轮日志实测为 0。
- [Messages and message queues](https://learn.microsoft.com/en-us/windows/win32/winmsg/messages-and-message-queues)：发送与投递消息的区别。
- 本机原始上游：`modules/control-center/upstream/windows-11-notification-center-styler.wh.cpp`，`RunFromWindowThread`、`Wh_ModUninit`、`AddElementCustomizationRulesForSingleTarget`；新模块的所有改编点由构建脚本生成。
- 现有 Taskbar Styler 1.10 的 InputSwitcher 和 OverflowFlyoutBackgroundBorder 目标，及现有 Start Menu Styler 1.7 的 webContentStyles 格式，来自本机已安装源码；没有下载或更新这些第三方二进制。

## 8. 最终补记（03:53 local）

最终安装并在 ShellHost 中观测加载的是 `local@ydesk-control-center_0.3.0_034812.dll`，SHA256 `C3A43B1A483B1461F426E0918A91D7BDC6078AE66929A2B6ACADF548A3A43C77`；对应生成源 SHA256 `3A47556FB637C52A82B75AF5C9A7545A87DA3985131DCB962FDC6466BAD86737`，与安装文件一致。最终页脚修正及构建选择器检查已包含在交付中。

ShellHost 在 03:46:40 从 39920 换为 45912（第二次 Reload 之后），未发现对应 Application 1000/1001/1002、新崩溃转储或相关 AppModel/TWinUI 错误；原因**未建立**。第一次有页面对象的热更新期间同 PID 正常清理是已验证事实，但不能扩大为所有更新均同 PID 或长期稳定。

通知宿主 16748 仍是 38 个线程全部挂起，模块未观测加载；用户唤醒请求仍待反馈。搜索和 Explorer 主题模块已观测加载。新增主题没有通过本轮像素/人眼验收。最新机器快照与清理日志摘录分别保存在 `.local/panels-2026-11-07/final-verification.json`、`lifecycle-log-excerpt.txt`。
