# 空白桌面底座与现有 YDesk 部署记录

2026-11-06，America/Los_Angeles。依据用户本轮明确要求：“真正意义上清空……一个完全干净的啥都没有的桌面，然后把现有 YDesk 部署好”。这里的清空仅指可见桌面元素，不删除、搬移用户文件。

## 实际执行

1. 在 `.local/clean-base-2026-11-06/` 保存已安装 YDesk 文件、用户配置副本、Windhawk 注册表、任务栏状态、模块设置、桌面条目元数据和二进制哈希。
2. 通过 `scripts/Native/Set-BlankDesktop.ps1 -Mode Apply` 应用过渡配置。因本机 Windhawk 设置在 HKLM，使用显式提升子进程；没有替换 Shell、修改 Winlogon 或重启 Explorer。
3. 19 个既有模块中，只保持 `windows-11-taskbar-styler` 启用，用 15 个设置值实现透明/不命中任务栏；其他 18 个停用，包含原本已停用的 3 个。删除旧样式值仅发生在已快照的该 Styler Settings 分支。
4. 任务栏使用自动隐藏；停用旧顶部布局后位置读回底部。桌面图标的 HideIcons 原来已为 1，未改变。壁纸与 Wallpaper Engine 保留；PowerToys 未启动、未升级、未修改设置。
5. 当前安装的 YDesk 经 `--quit` 正常退出再启动，材质仍是已部署 glass field + Dock 清透调整。随后按用户新请求部署 [Win 键修复](WIN_KEY_RELEASE_FIX_2026-11-06.md)。
6. 开始菜单 YDesk 文件夹添加两个恢复快捷方式；不在桌面创建图标，不关闭用户游戏或应用。

## 核验结果与限制

清理后 05:09 快照显示：只剩 Taskbar Styler 启用；原任务栏 edge=3（底部）；旧 `YDeskMenuBar` 隐藏且尺寸为 1×1；YDesk 进程响应正常。用户和公共桌面共 158 个顶层条目，路径和文件长度比较无变化；YDesk settings.ini 哈希不变。

这些文件比较不是递归内容哈希证明。任务栏 HWND 可能仍为 visible，其像素/命中依靠 Styler 设置隐藏。核验时游戏处于前台，Dock 按全屏规则隐藏；没有把游戏画面或配置读回当作“空白桌面视觉验收”。独立状态栏尚未实现，当前正常桌面由已有 Dock/Start/Apps 等功能提供。

本次清理仍依赖一个已安装 Windhawk 适配器；未安装自有注入引擎。这是开发机过渡方案，不能作为最终安装包已经独立的证据。恢复脚本已通过解析、Preview 和实际 Apply；未在用户活动会话中来回执行 Restore/ShowTaskbar 验证，以免反复改变当前桌面。独立崩溃恢复守护仍待实现。

## 当前版本

最终运行文件：`C:\Users\JCLXJ\AppData\Local\Programs\YDesk\ydesk.exe`。

最终 SHA256：`46155F0D5745D9BEEEB5FDA7FB0282598C273E3FEF39F4A58009263CE7E44183`（Win 释放修复）。清理前 SHA256 为 `5FA7852721DBF3852B8E6AA7519C9630BA9E2AA56D7697F0C2DDE2D90B625B44`。没有为了清空桌面覆盖个人 pin、分类、壁纸或材质设置。

## 恢复方式

开始菜单 `YDesk` 文件夹新增：

- **Show Windows taskbar - emergency**：立即请求停用隐藏适配并取消自动隐藏，提供原生任务栏入口；其他旧 Mod 不恢复，YDesk 不卸载。
- **Undo blank desktop transition**：根据本轮事务撤回模块启用状态、任务栏样式与自动隐藏设置，回到转换前配置。这会回到原先定制桌面，并非出厂 Windows。

也可在 PowerShell 直接执行（路径必须保持有效）：

```powershell
& 'D:\Users\JCLXJ\Documents\AI Project\Y Windows Desktop Customization\scripts\Native\Set-BlankDesktop.ps1' -Mode ShowTaskbar
```

或者撤回本次转换：

```powershell
& 'D:\Users\JCLXJ\Documents\AI Project\Y Windows Desktop Customization\scripts\Native\Set-BlankDesktop.ps1' -Mode Restore
```

上述操作可能出现 UAC；脚本不绕过系统确认。Restore 会检查当前设置是否仍等于本轮写入的设置，遇到用户后续更改会拒绝覆盖。ShowTaskbar 属于应急显现操作，成功后更新本轮事务，以便之后按所有权撤回。不要把完整 `windhawk-before.reg` 无条件导入覆盖用户新更改。

单纯 `ydesk.exe --quit` 只退出主程序，当前过渡版本尚不会自动解除隐藏适配；退出前需要原生入口时使用 ShowTaskbar。正式产品必须通过独立恢复/可见性租约消除这项限制。

## 证据索引

- `.local/clean-base-2026-11-06/transaction.json`：before/applied 事务与当前阶段。
- `apply-result.json`：实际应用成功读回。
- `verification.json`：窗口、模块、桌面条目和设置核验。
- `windhawk-before.reg`、`stuckrects-before.reg`、`mods-before.json`：转换前配置。
- `installed-before/`、`ydesk-data-before/YDesk/`：安装文件和用户设置副本。
- `desktop-files-before.json`：顶层桌面条目元数据。
- `.local/win-key-fix-2026-11-06/deployment.json`：最终键盘修复版部署结果。

旧 `window-readback.json` 初次使用了不匹配的窗口类名，不能用它判断 YDesk 窗口；以 `verification.json` 中的 `YDeskDock`/`YDeskMenuBar` 为准。首次 Apply 前的排序比较拒绝已另行记录，发生在任何写入之前，修复规范化比较后再应用成功。
