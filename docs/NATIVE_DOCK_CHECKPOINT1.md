# Native Dock 第一检查点（隔离环境）— 2026-11-02

**状态：Prototype / Checkpoint 1。** 在 Windows Sandbox（与主机同一 26100/26200 服务分支、UBR 9711，150% DPI）中验证。**生产任务栏未修改**，等待用户批准 `PLANS/NATIVE_DOCK_PRODUCTION_CHANGE_2026-11-02.md`。

## 技术裁决

| 路线 | 实际能力 | 风险 | 结论 |
|---|---|---|---|
| A. 原生任务栏 + Taskbar Styler 原创配置 + 原创小型动效 Mod | 真实任务栏身份、预览、跳转列表、托盘全部原生；`WindhawkBlur` 是任务栏 XAML 岛内的真实背景模糊 | 动效 Mod 依赖 `Taskbar.View.dll` 两个公开符号；Windows 更新改名时 Mod 自动不生效、任务栏保持原样 | **采用** |
| B. Styler + 现成 Taskbar Dock Animation | 能放大 | 其 README 自述 Beta 不稳定；放大整个按钮会导致命中区重叠 | 备选 |
| C. 自制 Shell / 替换任务栏 | 视觉自由 | 高风险、重复系统功能 | 拒绝 |

R1 的 WinUI3 浮窗方案不再作为 Dock 使用。

## 交付物

| 文件 | 作用 |
|---|---|
| `modules/native-dock/mod/y-quiet-dock.wh.cpp` | 原创 Windhawk Mod（约 600 行）：只变换图标视觉，原生按钮槽位不动；临界阻尼弹簧；静止后摘除渲染回调；遵守“动画效果”开关；卸载时恢复所有元素 |
| `modules/native-dock/profile/y-quiet-glass.json` | Calm Blue / Quiet Glass 原创样式（Styler 设置，不复制主题）：悬浮圆角、深蓝 `WindhawkBlur` 玻璃、匹配托盘胶囊、冷蓝运行指示 |
| `scripts/NativeDock/Build-NativeDockMod.ps1` | 用本机 Windhawk 自带 clang 与官方编辑器同参数编译（`-LocalMod` 生成 `local@y-quiet-dock`） |
| `scripts/NativeDock/Install-NativeDock.ps1` / `Restore-NativeDock.ps1` | 生产应用（默认只预览）与基于日志的精确回滚 |
| `scripts/Sandbox/*.ps1`, `modules/native-dock/sandbox/**` | 一次性 Windows Sandbox 测试机、命令代理、G1 功能测试、生产复刻彩排 |

构建：`local@y-quiet-dock_0.1.0_034930.dll` SHA-256 `45F1CF1313A47A87B4F39BCDA8E720DA5BBD6AF470654351E116165E7BE38C8A`；编译 0 警告。

## 实测结果（证据：`.artifacts/native-dock/checkpoint1-20261102/`）

| 检查 | 方法 | 结果 |
|---|---|---|
| 单一 Dock、无伪任务栏 | 截图 `01-initial-full.png`, `09-prodlike-full.png` | PASS（沙盒） |
| 真实玻璃 | 条纹测试壁纸在玻璃下被抹平；真实窗口滑入 Dock 后玻璃像素均值变化 134.2，离开后回到 1.4（`sheet-liveglass.png`） | PASS：实时背景模糊，非静态截图 |
| 放大 + 邻项响应 | 真实 `SendInput` 悬停，`sheet-mag2.png`, `09-prodlike-hover.png` | PASS（1.40× 上限，无裁切） |
| 命中稳定 | 放大状态下在相邻程序边界两侧 8px 真实点击 | 4/4 激活正确窗口 |
| 点击激活 / 再点最小化 | 前台窗口类 | PASS |
| 右键跳转列表、缩略图预览、提示 | `g1-02-jumplist.png`, `sheet-hover.png` | PASS（原生） |
| 托盘溢出、时钟/通知中心 | `g1-04-clock-flyout.png` | PASS |
| Win+D / Alt+Tab / 全屏 | `g1-05/06/08` | PASS（全屏时 Dock 退场） |
| 减少动画 | 沙盒默认关闭动画效果 → 不放大 | PASS |
| 实时禁用回滚 | 两个 Mod 设为禁用 → 原生全宽任务栏恢复，DLL 卸载 | PASS，无需重启 Explorer |
| Explorer 崩溃恢复 | 强杀 Shell Explorer | 12.6 s 后 Dock 自动恢复 |
| 生产复刻彩排 | 用只读备份重建用户 11 个 Mod + 服务；真实 Install → Restore | 注册表 before/restored 差异 0 行（忽略 SettingsChangeTime） |
| 最大化窗口 + Background Helper | `10-maximized-taskbar.png` | 全宽柔和模糊条 + 悬浮 Dock，视觉连贯 |
| Explorer CPU（单核占比） | 10 s 静止 / 12.9 s 悬停扫动，有 Mod vs 无 Mod | 静止 0.62% vs 0.47%；悬停 3.14% vs 4.13%；属噪声范围，只能说明无可测额外开销 |

## 失败、未测与已知限制

- **生产未部署**；Wallpaper Engine、多显示器、100%/200% DPI、RDP、高对比度、睡眠唤醒、实际 60fps 帧时间均未测。
- 48 dip 任务栏高度限制放大上限约 1.40×；更大的 Dock 需要加高任务栏（会缩小工作区），留给用户决定。
- 移除了 Dock 图标上的原生悬停方块；暂无点击/启动弹跳反馈；键盘焦点框未专项验证。
- 玻璃色调在极端条纹壁纸上调校，需在用户真实壁纸上做人工审美确认。
- 首轮彩排发现 `Remove-ItemProperty` 把 `[0]` 当通配符导致回滚残留 32 个值，已改为 .NET 注册表 API 并完整重跑，结果 0 差异（坏轮日志保留于 `rehearsal-journal-cycle1-bugged/`）。
- UIA `FromPoint` 无法进入任务栏 XAML 岛，所以命中测试改为真实点击；WinForms 动画背景在沙盒中不可见，改为真实窗口滑入测试。

## 怎样查看 / 退出

- 沙盒窗口（Windows Sandbox）已应用 Dock，可直接用鼠标体验；关闭沙盒窗口即全部丢弃。
- 重新创建：`scripts/Sandbox/New-DockSandbox.ps1`，然后 `wsb start --config <xml>` + `wsb connect --id <id>`（直接运行 `WindowsSandbox.exe` 在本环境会因 hostfxr 拒绝访问而崩溃）。
