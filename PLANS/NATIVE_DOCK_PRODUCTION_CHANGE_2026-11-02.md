# 生产任务栏集中变更方案 — Y Quiet Dock 0.1 / Quiet Glass 0.2（待批准）

本方案只在用户明确批准后执行。已在 Windows Sandbox 中用用户本机 Windhawk 配置的只读复刻完整彩排两轮（见 `docs/NATIVE_DOCK_CHECKPOINT1.md`）。

## 将改变的内容（4 项，全部在 Windhawk 范围内）

1. 复制 `local@y-quiet-dock_0.1.0_034930.dll` 到 `C:\ProgramData\Windhawk\Engine\Mods\64\`（SHA-256 `45F1CF13…C38C8A`）。
2. 复制原创源码到 `C:\ProgramData\Windhawk\ModsSource\local@y-quiet-dock.wh.cpp`，使其在 Windhawk 界面中显示为可一键开关的本地 Mod。
3. 新建注册表 `HKLM\SOFTWARE\Windhawk\Engine\Mods\local@y-quiet-dock`（启用，仅注入 `explorer.exe`，7 项设置：放大 140%、范围 110px、上浮 3px、邻项 55%、弹簧 420、遵守动画设置、诊断关闭）。
4. 把 Windows 11 Taskbar Styler 1.10 当前的 7 项设置（主题 `SimplyTransparent`）替换为 Quiet Glass 的 39 项设置。原值写入日志，可精确还原。

## 不会改变的内容

其它 10 个 Windhawk Mod（含 Taskbar Background Helper 最大化模糊、点击/空白处/音量 Mod、开始菜单与通知中心 Styler）、Mac Island 保持禁用、Wallpaper Engine、壁纸、桌面图标与文件、任务栏对齐/搜索/任务视图设置、开机启动、Explorer 进程（**不重启 Explorer，不重启电脑**）。

## 已核验前置条件（2026-11-02 本机 dry-run，只读）

Windows 26200 ✓ · Windhawk 1.7.3 注册表安装 ✓ · Styler 1.10 ✓ · Mac Island 已禁用、无其它 Dock 动画 Mod ✓ · DLL 哈希与构建清单一致 ✓ · 尚无 `local@y-quiet-dock` ✓。

## 备份

- 已有只读快照：`.artifacts/baselines/windhawk-taskbar-20261102-034610/`（HKLM Windhawk 全量导出、任务栏/搜索相关 HKCU、两份 Mod 源码，附 SHA-256）。
- 执行时自动再次导出 `before.reg`、写 `journal.json`（Styler 原值及类型、创建的文件），完成后导出 `after.reg`，位于 `.artifacts/native-dock/journal/apply-<时间>/`。

## 执行方式

需要管理员权限（Windhawk 设置位于 HKLM）。批准后由 Claude 发起一次提权运行，Windows 会弹出 UAC，由用户点击确认：

```
scripts\NativeDock\Install-NativeDock.ps1 -Apply
```

生效时间：数秒内（Windhawk 实时读取注册表变化）。

## 回滚（三级）

1. **精确回滚**（推荐）：提权运行 `scripts\NativeDock\Restore-NativeDock.ps1`，禁用并删除 Mod、删除 DLL/源码、还原 Styler 原 7 项设置；若用户在安装后自行改过 Styler，默认保留用户改动。彩排结果：注册表差异 0 行。
2. **界面回滚**：Windhawk → 关闭 “Y Quiet Dock Motion”；Taskbar Styler 设置中主题改回 `SimplyTransparent`。
3. **紧急**：托盘 Windhawk 图标 → 退出，或运行 `"C:\Program Files\Windhawk\windhawk.exe" -exit`，所有 Mod 立即卸载，任务栏回到原生。

## 风险与应对

| 风险 | 应对 |
|---|---|
| 动效 Mod 异常导致 Explorer 崩溃 | Windows 自动重启 Explorer（彩排 12.6 s 恢复）；如反复发生，用第 3 级回滚 |
| Windows 更新改变任务栏内部符号 | Mod 找不到符号即不加载，任务栏保持 Styler 外观；Styler 样式选择器失配时退回原生外观 |
| 玻璃色调在真实壁纸/Wallpaper Engine 上不满意 | 只改 `y-quiet-glass.json` 重新应用；不涉及其它系统设置 |
| 与已启用任务栏 Mod 交互 | 彩排中全部 11 个 Mod 同时加载，点击/跳转列表/托盘/最大化模糊正常；空白处点击 Mod 仅在生产验证 |

## 批准后立即做的验证

真实壁纸（含 Wallpaper Engine）截图、悬停放大、点击/右键/托盘/Win+D/全屏、Explorer CPU 静止与悬停读数；结果写入 PROJECT_BRAIN。用户做审美验收后再进入 All Apps 阶段。
