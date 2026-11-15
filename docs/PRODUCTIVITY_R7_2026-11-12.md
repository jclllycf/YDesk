# R7：工具接入、文本提取兼容、游戏输入

本轮按用户要求接入浏览器标签栏滚轮切换、`Downloads\toys` 中截图所示的 PowerToys 功能，并处理随后反馈的游戏全屏 Dock、快速重音和 Alt 冲突。`toys` 是 31 张功能设置截图，没有可以合并的源代码。截图仅用于确认功能清单。

## 使用与实现范围

- 状态栏 **Y → Tools / 工具**：高级粘贴、文本提取；文本与颜色、窗口与鼠标、文件、系统四组工具；浏览器标签栏滚轮开关。中英文随现有 `[ui] language` 配置。
- **Win+V → Advanced Paste**。原 Win+Shift+V 和 Win+Shift+T 透传。退出 YDesk 或 `[productivity] enabled=0` 后 Win+V 回归 Windows。没有关闭系统剪贴板历史，也没有改 AI 配置、复制或上传剪贴板内容。
- 本机设置启用 productivity；YDesk 启动时以一个短命辅助进程确保已安装 PowerToys 正常运行，才能恢复其 OCR 快捷键。快捷入口复用 PowerToys 的命名事件，冷启动等待发生在辅助进程中，不阻塞 Dock/键盘钩子。没有新增常驻扫描或重复 OCR 引擎。PowerToys 原有启用模块仍会占用其自己的后台资源。
- 文件解锁、图像调整、批量重命名、新建模板、Explorer 加载项仍在资源管理器中工作；工具菜单提供对应设置页。其余动作能直接激活的通过事件打开，未启用的工具会提示并打开设置。现阶段是统一入口与快捷键接入，**不是独立移植 PowerToys 实现或重做其界面**。
- 浏览器功能复用已安装的 Windhawk `chrome-wheel-scroll-tabs` 1.3.1，不安装新模块、不改注入目标。机器注册表写入需要 Windows 管理员许可；YDesk 的开关只提升运行固定 `--browser-wheel on|off` 命令，主程序保持普通权限。取消 UAC 保持原设置。

## 修复证据

### 文本提取器

此前 PowerToys 没有运行；启动后还存在 YDesk 托盘桥接的兼容缺陷。历史 OCR 日志显示 `WinUIEx.WindowEx.IsShownInSwitchers` 初始化失败，导致选区窗口无法创建。

独立只读 COM 探针确认：`ITaskbarList::HrInit()` 在 YDesk 的 `Shell_TrayWnd` 排首时返回 `0x80004001`；桥接窗口没有 Explorer 的 `TaskbandHWND` 属性。现在桥接该属性，并在 TaskbarCreated 和既有托盘定时检查中刷新。修复后探针返回 `0`，两个任务栏窗口属性都指向真实 Explorer Taskband。通过同一 PowerToys 激活事件已实际打开并看到 Text Extractor 选区工具条，没有新的选区创建错误。未重启 Explorer、未修改 PowerToys 二进制。

### 游戏全屏按 Win 后 Dock 不出现

`StageFor` 原先先检查异步缓存的独占全屏状态，再处理 YDesk 窗口，因此即便 Start 已显示仍返回 Hidden。现在 Start 的开/关通知 Dock；Start/Apps 显示优先于游戏通知缓存。Start 放置前恢复 Dock，退出开始菜单或切回游戏恢复原全屏隐藏判断。此项已编译，真实游戏 Win 键按下/关闭循环仍需屏幕验收。

### 快速重音与 Alt

QuickAccent 已设置游戏模式不激活，但只排除了 `terraria.exe`；当前 tModLoader 的窗口属于 `D:\Program Files (x86)\Steam\steamapps\common\tModLoader\dotnet\dotnet.exe`。现在保留原排除并添加这个完整路径，避免禁用其他 .NET 应用。

GrabAndMove 原设置为 Alt 激活且 `shouldAbsorbAlt=true`。已改为 false，保留普通窗口拖动/缩放；对 Terraria 和上述 tModLoader 路径同时排除拖动及修饰键捕获。保留游戏模式不激活。官方 reload 命名事件已触发。最后复查 QuickAccent 的 general 开关已变为 false，进程已退出（本轮配置脚本未写 general.json）；保留这一较新状态，不自动重新启用。排除规则会在今后开启时读取。真实游戏内 Alt 输入仍需用户确认；没有向游戏发送测试按键。

## 验证与边界

- 完整构建通过，仅两个既有 unused-private-field 警告。
- 原快捷键测试通过：2024 组合、100000 混合输入；新增测试覆盖 Win+V 启用/关闭、两侧 Win、重复、修饰键透传、未知工具 ID、命名事件缺失/成功。
- 文本提取 IPC 返回成功且选区截图确认；高级粘贴 IPC 返回成功，但未完成其视觉及实际粘贴验收。电脑操控被物理 Esc 中止后停止该轮 UI 操作。
- 滚轮管理员辅助进程退出 0，Disabled=0；已在当前 Chrome 主进程 17052 中读取到 `chrome-wheel-scroll-tabs_1.3.1_916219.dll`。实际滚轮切换仍需用户确认，没有重启浏览器。
- Win+N 两个源文件保持原 SHA：`notification_glass.h` 为 `244311A2586B40E40F8C6E1E799EBE73062FE5448A39F65835EC4F17C3AF956D`；control-center mod 为 `00A0E50B5E38CCBEAEB62060078A76E32BF853B22A9F0E009B70FE57FBCF65E9`。本轮没有改状态栏尺寸、样式、通知界面或部署原生外观模块。
- 没有测量本轮加上 PowerToys 后的长期资源曲线，不能宣称整体后台占用降低。没有提交或推送 GitHub。

## 部署与回退

工作目录 `.local/productivity-r7-2026-11-12`。主候选 SHA256 `BBBE5727810C86E58C1A274EB1ED8AA6DDE6AF9286DE636929A45C63C2C19427` 已安装，主 PID 32560。启动日志 message loop ready 4281 ms，只是当次启动记录，不能当作下一次登录或长期性能测量。`application-deployment.json` 记录安装，`validation.json` 记录最后核对；`tray-fix/application-deployment.json` 记录先前单独部署的兼容修复。

回退顺序：

1. 按 `settings-deployment.json` 校验当前 settings.ini 的 after hash；匹配后恢复其 backup（只撤销本轮 productivity opt-in）。如果设置后来更改，仅移除本轮添加的 productivity 配置，不覆盖其他新设置。
2. `Apply-InteractionCandidate.ps1 -Mode Rollback -BatchDirectory .local/productivity-r7-2026-11-12` 回到仅托盘兼容修复版。若连兼容修复也要撤销，再回退 `.../tray-fix`，回到 R6b。
3. `Repair-ProductivityProviders.ps1 -Mode Rollback` 使用 `provider-repair.json` 校验/恢复两份模块设置；若滚轮模块已启用，管理员权限下恢复其原 Disabled/SettingsChangeTime。不得整体恢复 PowerToys general.json 覆盖用户之后的启用状态。

参考协议和官方行为文档（只使用互操作事实，不复制上游实现）：

- [PowerToys 模块事件定义](https://github.com/microsoft/PowerToys/blob/main/src/common/interop/shared_constants.h)
- [设置页入口协议](https://github.com/microsoft/PowerToys/blob/main/src/runner/settings_window.cpp)
- [ITaskbarList](https://learn.microsoft.com/en-us/windows/win32/api/shobjidl_core/nn-shobjidl_core-itaskbarlist)
- [Quick Accent 游戏模式与应用排除](https://learn.microsoft.com/en-us/windows/powertoys/quick-accent)
- [Grab And Move 的 Alt 与修饰键排除](https://learn.microsoft.com/en-us/windows/powertoys/grab-and-move)

当前安装 PowerToys `0.102.3101.0`，设置 CLI 在进程运行时拒绝 enable/disable；试验失败未改变启用状态。本轮用文件监听/官方 reload 事件刷新两份已备份模块配置，无需停止主进程。
