# YDesk 操作逻辑 R2 — 2026-11-11

本轮对应用户的 Win+N 透明首帧、右上角间距和面板位置、Win+Space 材质、Dock 点击置前反馈。沿用初版果冻风格，未修改 Studio 光学参数。

## 修复内容

- Dock 原先通过 33–60ms 轮询切换鼠标穿透。现在在鼠标事件分发前更新命中区域，不吞掉或重放点击；启动日志确认 `pre-dispatch hit testing ready`。
- Dock 切换应用立即收起 YDesk Apps/Start，避免关闭动画中的置顶遮罩盖住目标窗口。恢复最小化窗口、优先选择活动模态窗口、过滤已关闭窗口；已有窗口最多重试 1.6 秒，新启动窗口最多等待 8 秒，新的用户窗口选择会停止重试。记录实际前台确认，不把 API 调用成功等同于完成。
- 00:16:06 的已安装版本日志实际捕获 `UI thread not answering (3 s) while: SHQueryUserNotificationState`。最终补丁将这个可能阻塞的 Shell 查询移到单个后台请求中，UI 只读取缓存。过期状态失效，退出不等待卡住的查询，后台不引用 Dock 或 XAML 对象。
- 状态栏右侧图标间距由 13 增至 24 DIP。Win+A 锚定网络/音量/电池组右缘（没有电池时使用音量），Win+N 锚定时钟右缘，Win+Space 锚定输入法指示。统一距状态栏底部 8 DIP，并保留原生快捷键与鼠标入口。
- Win+N 在卡片坐标尚未到达时立即使用 16ms 跟随，空坐标不再退回 250ms 等待；隐藏后备轮询为 100ms。模块移除额外的弹性开场，保留原生内容布局。外部果冻背景提交首帧并确认后才清除原生卡片背景，失去心跳恢复可读背景。
- Win+Space 已有 InputSwitcher 根背景从实色渐变改为 Acrylic，保留圆角、白字、选中反馈和完整原生 TSF 行为。这是原生 Acrylic 的协调样式，不是将 LiquidGlass shader 注入输入法宿主；不能声称材质像素与 Win+A 完全相同。

## 安装记录

- 最终应用已安装：`09EB622F2ECB5415D3FBACB9C7893235131C6808D610AC034F4C0DE4B7281CEF`，主进程 PID 15500。最终记录见 `.local/interaction-r2-2026-11-10/final/application-deployment.json`。第一阶段 `8C2E97609D4853DB4DB7EB27438BEB7868C198506F0FE91CD936183A4744CC2B` 保留为分步回退点。
- 现有 Control Center 模块已更新为 `local@ydesk-control-center_0.3.0_000718.dll`，SHA-256 `0157691B965E22F5545790EA81D3A385662743B181606AA2985F87E1A66968D2`。已在 ShellHost 的加载模块中读到该 DLL；当时 ShellExperienceHost 未运行，其加载与 Win+N 屏幕行为待实际打开验证。
- Windhawk 实际配置差异只有 DLL 文件名与 InputSwitcher 根背景两项，另更新两个模块的设置变更时间。其余已记录配置字段逐项核对无变化，见 `.local/interaction-r2-2026-11-10/surfaces-verification.json`。
- 用户授权依据：此前“进行更新替换”，以及本轮明确要求更改 Win+N/Win+Space/状态栏与 Dock 行为并继续执行。没有新增模块、扩大注入进程范围或重启 Explorer。
- 应用、模块源码与原注册表字段均先备份；桌面文件、固定应用和用户收纳数据不做迁移。应用更新校验 `settings.ini` 与 `dock.tsv` 保持不变。

## 验证与边界

- 应用与模块编译通过。两条既存 unused-private-field 警告未新增。
- Apps 独立集成测试通过：首次显示、残留鼠标松开、过期激活通知、桌面快捷方式默认平铺、虚拟收纳/改名持久化、软件页、快速重开，以及切换应用时立即隐藏覆盖层。
- 窗口选择测试通过：模态窗口、最小化恢复、关闭窗口过滤、失效句柄。真正的前台切换子测试因其他应用占有焦点明确跳过，不能计为通过。
- 后台 Shell 查询测试通过：故意阻塞查询时调用方持续响应、单个请求、过期状态失效、查询未结束时销毁对象安全。
- 生命周期测试通过：200 次所属 UI 线程任务，未在同步 SendMessage 上下文中释放资源。
- 原生样式选择器与 Brush XML 校验通过。
- Computer Use 当前仅列出 Chrome、Codex、Antigravity，没有可操作的 Dock/状态栏窗口；未伪造目标句柄或自动发送 Win 快捷键。因此真实动画首帧、多屏定位、连续点击置前和输入法材质仍待用户屏幕验收。
- Windows 对前台切换有系统限制；这里实现正常用户点击下的恢复、置前与有限重试，不将所有应用永久设为置顶，也不承诺越过安全桌面或抢夺后续用户操作。依据：[SetForegroundWindow](https://learn.microsoft.com/en-us/windows/win32/api/winuser/nf-winuser-setforegroundwindow)、[ShowWindowAsync](https://learn.microsoft.com/en-us/windows/win32/api/winuser/nf-winuser-showwindowasync)、[GetLastActivePopup](https://learn.microsoft.com/en-us/windows/win32/api/winuser/nf-winuser-getlastactivepopup)。

测试输出保存在 `.local/interaction-r2-2026-11-10/tests/*.out.txt`；相对 R1 的源码差异在 `source-review.diff`。原始大范围请求中完整原生 Jump List 自定义 Tasks 仍未完成，R2 不改变这一限制。

## 回退

正常回退到本轮之前的 R1，需要依次运行（每步都会检查当前值，遇到他人后续修改即停止）：

```powershell
& scripts/Native/Apply-InteractionCandidate.ps1 -Mode Rollback -BatchDirectory '.local/interaction-r2-2026-11-10/final'
& scripts/Native/Apply-InteractionCandidate.ps1 -Mode Rollback -BatchDirectory '.local/interaction-r2-2026-11-10'
& scripts/Native/Update-InteractionSurfaces.ps1 -Mode Rollback
```

模块回退保留新旧 DLL，仅切回原登记文件和本轮改动的字段；不覆盖其它模块或用户后续布局。
