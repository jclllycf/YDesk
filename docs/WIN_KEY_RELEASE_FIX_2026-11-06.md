# Win 键卡住：修复与部署记录

时间：2026-11-06 05:22，America/Los_Angeles。

用户报告：没有按 Win，按字母却变成 Windows 快捷键。已修改键盘路由并部署运行。没有操作用户游戏或向活动窗口模拟输入。

## 代码证据与原因判断

旧 `native/ydesk/src/win_keys.h` 在孤立 Win 手势结束时消费真实 Win-up，通过 `ReleaseQuietly` 注入 mask 和 Win-up。`SendInput` 返回值未检查。它虽在按下时检查前台完整性级别，但按下到松开之间前台可以变化；因此存在真实 Win-down 已进入系统、替代 Win-up 未进入系统的路径。另一条高权限路径会吞掉 Win 以及后续普通按键，并用 1200 ms 事件间隔推断 Win 已释放，这不是可靠的物理状态协议。

这是源码中确认存在、与用户症状吻合的缺陷；本轮没有在活动桌面故意重现卡键或捕获导致用户上一次故障的完整事件序列，不能声称已证明唯一触发条件。

Microsoft 说明 `SendInput` 受 UIPI 限制，不能任意向更高完整性目标注入；低级 hook 在当前事件更新异步键态之前被调用。因此不能把替代输入成功当作真实 modifier 释放的前提，也不能把当前回调内的异步状态当作当前事件处理后的状态。[SendInput](https://learn.microsoft.com/en-us/windows/win32/api/winuser/nf-winuser-sendinput)；[LowLevelKeyboardProc](https://learn.microsoft.com/en-us/windows/win32/winmsg/lowlevelkeyboardproc)

按项目要求使用了 Context7 CLI 先 resolve Win32 API 再取文档；此次检索给出的片段未命中关键 API，关键语义另以以上 Microsoft 原始文档核实。

## 改动

- 新 `win_key_routing.h` 提供可离线验证的路由策略；所有物理左右 Win 的 down/up 都返回放行。
- `win_keys.h` 去掉 `ReleaseQuietly`、前台权限吞键、持有 Win 依赖超时重复事件的路径。运行 hook 还显式禁止消费 Win 虚拟键，作为最终防线。
- 可选的 Start mask 只使用未分配的非 modifier 键；即使注入失败，真实 Win-up 仍放行。原生 Start 若出现，由既有前台重定向处理，不通过吞掉释放来隐藏它。
- `LLKHF_INJECTED` 的事件不会触发物理手势/Win+X 拦截，YDesk 自己的 mask 也不会污染物理手势状态。
- 已观察 Win 状态和当前事件分开：异步状态只清理过期历史，当前边沿由当前事件决定。丢失 X-up 后，未按 Win 的普通 X 可以恢复。
- hook 线程先建立消息队列，退出时再按已有流程撤销 hook。

未更改玻璃、弹性动画、Dock 布局、用户设置或清理后的任务栏配置。没有把 YDesk 升为常驻管理员进程来掩盖缺陷。

## 验证

`native/ydesk/tests/win_key_routing_test.cpp` 实际编译运行通过：

1. 左/右 Win、own Start 开/关，mask 无任何回调（模拟注入失败）时真实释放仍放行。
2. 之后 A–Z 的 down/up 不被捕获、不触发 Win 动作。
3. Win+A/D/E/L/N/R/S 放行；Win+X 的首按/重复、两种释放顺序正确路由。
4. 安全桌面等情况下丢失 Win/X 松开事件后，普通 X 恢复。
5. 注入 Win+X 不触发物理手势处理；双 Win 最后释放才触发孤立手势。
6. 100000 个确定性混合事件中，每个 Win 边沿均不被消费。

复现命令（项目根目录）：

```powershell
& ./scripts/Native/Build-NativeExe.ps1 -Source native/ydesk/tests/win_key_routing_test.cpp -Output .local/win-key-fix-2026-11-06/win_key_routing_test.exe -Libraries @() -Console
& ./.local/win-key-fix-2026-11-06/win_key_routing_test.exe
& ./scripts/Native/Build-YDesk.ps1
```

主程序构建通过；有 2 条未改动区域的 unused-private-field 警告（glass_menu/start_panel）。完整构建约 3195 KB。部署前左右 Win 的异步状态读回均为松开，因此未进行额外的模拟释放。

这组测试验证路由不变量，不等于已实际跨 UAC/锁屏回放、真实输入时序和长时间键盘验收。仍需在普通/管理员窗口下人工测试左右 Win、Win+X、Win+D/E/R/S、锁屏返回、中文输入、快速点按；特别观察孤立 Win 的 Start 开关是否闪过原生面板。若出现视觉闪动，应修正 Start 协调，不得恢复吞物理 Win-up 的实现。

## 安装与回退

安装路径：`C:\Users\JCLXJ\AppData\Local\Programs\YDesk\ydesk.exe`。

- 修复前 SHA256：`5FA7852721DBF3852B8E6AA7519C9630BA9E2AA56D7697F0C2DDE2D90B625B44`。
- 修复后 SHA256：`46155F0D5745D9BEEEB5FDA7FB0282598C273E3FEF39F4A58009263CE7E44183`。
- 原进程通过 `--quit` 正常退出；新 PID 82904，部署后响应正常、日志完成 Apps/Start 初始化。
- `%LOCALAPPDATA%\YDesk\settings.ini` 哈希不变。
- 快照与部署 JSON：`.local/win-key-fix-2026-11-06/`；含 `win_keys.before.h`、`ydesk.before.exe`、测试程序和 `deployment.json`。

恢复旧二进制会重新带回旧键盘风险，不建议作为日常方案。必要时先正常退出当前 YDesk，确认退出后将 `ydesk.before.exe` 复制回安装路径，再启动；只回退产品二进制，不恢复桌面文件或大范围注册表。紧急情况下应先用空白桌面记录中的 ShowTaskbar 恢复可操作入口。
