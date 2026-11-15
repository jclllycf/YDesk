# 本机部署交接 — 2026-11-03

用户本轮明确授权接续上一轮未完成工作并直接部署本机；美术与最终验收由用户进行。以下描述本批修复的部署结果，不代表整个产品已完成。

## 已部署内容

| 内容 | 结果与证据 |
|---|---|
| YDesk 主程序 | 从当前原生源码重新构建，安装到 `C:\Users\JCLXJ\AppData\Local\Programs\YDesk`；仅正常退出并重启 YDesk |
| 启动台与文件夹 | 候选包含独立材质参数、低模糊背景与边缘折射层；等待用户实际打开并审美验收 |
| 顶部状态栏分工 | 主程序移除了额外的左上 Windows / File Explorer 启动入口；现有系统状态、托盘、快捷设置与通知配置保持原分工 |
| 开始菜单搜索 | 移除误隐藏搜索框的规则；通过原生 Computer Use 用 Ctrl+Esc 打开开始菜单，已实际看到搜索框；未输入搜索内容 |
| Start / 通知中心样式 | 既有两项 Styler 共 34 个字段逐项修改并读回核验；采用 WindhawkBlur、色调和边框，不能称为真实光学折射 |
| Win+X | 原创定位候选已编译、注册、启用，并确认 DLL 载入两个既有 Explorer 进程；实际菜单位置与命令交互待验收 |

YDesk 源码与部署基于现有项目，不搬运第三方源码。既有 Dock 材质默认值未被重设；部署没有重启 Explorer。所有既有 Windhawk Mod 的启用状态与库身份比较未发现变化，新增项仅为 Win+X 定位适配。无新增工具安装、Git 提交或推送。

## 构建与运行核验

- Windows：26200.9711，符合 Win+X 候选的精确支持限制；其他版本会拒绝启用 Hook。
- YDesk SHA256：`5434AE96F5416184B6DF6964F3F4057F4F7856E8D5182E6E7935CC1820B67458`。
- Win+X DLL：`local@y-winx-at-dock_0.1.0_035716.dll`，SHA256：`96E1E424445BAE2A2D6F73AE52832AA1C9D5F4E2AA37F78AF64640CFDC216584`。
- 构建命令：`scripts/Native/Build-YDesk.ps1`；Win+X 使用 `scripts/NativeDock/Build-NativeDockMod.ps1 -LocalMod -Source modules/menu-bar/mods/y-winx-at-dock.wh.cpp -OutDir .local/codex-repair-2026-11-03/winx/64`。两者通过，未安装工具。
- 部署：提权运行 `Invoke-RepairDeployment.ps1` 后，普通用户运行 `Update-YDeskCandidate.ps1 -Apply`。系统阶段成功时间 03:57:38 PST，新 YDesk 在 03:58:14 PST 启动。
- 安装三个文件与三个备份哈希全部通过；34 个配置字段与日志一致；Win+X DLL 的安装源码/二进制哈希已核验。
- YDesk PID 58372 正常响应，日志枚举 210 个应用、156 个桌面项目。Explorer PID 12192 / 40804 保持原启动时间，二者均加载 Win+X DLL。
- 一次 5 秒采样：YDesk 工作集 17.2 MiB，CPU 约占单核 12.19%。桌面与壁纸正在活动，此为点测，不能作为长期空闲性能验收。
- 回滚预检全部通过，但没有实际执行回滚；候选留在本机供用户评审。没有把历史单元测试结果计作本轮测试。

## 尚未完成或未验证

- Win+Space、Win+V、桌面右键、Dock 自身右键的统一玻璃材质未完成专门适配；Dock 仍使用原生菜单。
- Win+X 当前只改变原生菜单的锚点，不改变原生命令列表，也未将其菜单本体替换为折射材质。加载成功不能证明最终锚点正确。
- 启动台/文件夹的动态折射、打开动画、搜索、中文输入与用户美术验收，本轮未取得新的运行画面证据。
- 通知/快捷设置的最终画面，以及全屏、多屏、睡眠唤醒、完整卸载恢复未在本轮复验。
- Computer Use 没有提供可直接绑定的 YDesk 工具窗口，本轮没有改用额外的输入注入脚本绕过此限制。

用户审查入口：Dock 的全应用按钮 → 启动台与文件夹；Dock 的 Windows 按钮 → 开始菜单搜索；右键该 Windows 按钮或手动 Win+X → 原生电源用户菜单；顶部状态区域 → 快捷设置与通知。

## 本批修复的恢复方式

在普通、非管理员 PowerShell 中执行：

```powershell
& 'D:\Users\JCLXJ\Documents\AI Project\Y Windows Desktop Customization\scripts\Native\Restore-RepairDeployment.ps1'
```

入口先验证旧文件备份，然后通过正常 UAC 恢复两项 Styler 的本批字段、禁用本批 Win+X 模块，最后以普通用户恢复并重启旧 YDesk。只恢复本批拥有的状态；遇到后续编辑冲突会停止，不覆盖新设置。Win+X 源码和 DLL 留存禁用以便追溯。

若需要恢复整个原生桌面而非本批修复，可使用原有开始菜单 `YDesk > Restore Windows taskbar and desktop`。本轮未触发该入口。

## 本地证据

`.local/codex-repair-2026-11-03/` 内：

- `ydesk-update.json` 与 `installed-before/`：安装前后哈希与旧版文件。
- `shell-repair.json`：34 个字段的 before/after 与恢复状态。
- `winx-install.json`、`winx/latest-local@y-winx-at-dock.json`：模块构建和安装身份。
- `elevated-deploy-status.json`、`elevated-deploy.log`：系统阶段完成状态和日志。
- `mods-before-deploy.json`、两份 `*.before.reg`：配置快照。

以上本地证据不上传、不发布；旧 M0 报告未修改。当前仓库仍无初始提交。
