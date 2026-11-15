# Dock 玻璃与桌面收纳增量实现记录

日期：2026-11-01；状态：**源码与可运行候选已更新，玻璃视觉门槛未通过，未发布、未部署。**

## 1. 本轮按聊天指令执行的范围

用户要求参考 GlassBoard 材质和 Mac Dock 动效，把桌面应用收纳到 Dock 入口，先调整音乐等组件材质，再逐步完善。最终只留悬浮 Dock；**隐藏 Windows 原任务栏前再确认**。Downloads 中的成品任务书属于附件参考，没有因此自动启动完整安装器、真实媒体、系统托盘代理或生产部署。附件原文另存 `docs/FINAL_RELEASE_BRIEF_REFERENCE.md`，原文件只读。

## 2. 实际源码变化

| 文件 | 实际行为 |
|---|---|
| `src/YDesktop.Core/DesktopCollection.cs` | 仅索引用户／公共桌面顶层支持类型，稳定身份、去重、Unicode 搜索；不移动、删除、执行或递归遍历文件 |
| `src/YDesktop.Core/ProfileStore.cs` | 增加常驻材质策略和独立真实入口收藏，保存时校验，原配置保留 |
| `src/YDesktop.Host/Platform/DesktopApplications.cs`、`ShellIcon.cs` | 读取 Shell 原图标，三路并发上限、8秒UI等待、最多256项内存缓存；仅显式点击才通过 Shell 打开原入口 |
| `src/YDesktop.Host/Presentation/DesktopIcon.cs`、`DockMotion.cs`、`MaterialTokens.cs` | 原图标＋通用降级图形；邻项联动、1.42倍峰值、150ms可中断缓动、固定64DIP命中槽；低饱和深浅材质参数 |
| `src/YDesktop.Host/Views/DockWindow.cs` | 首项为带数量的收纳入口，收藏优先的5个快捷槽，精简菜单；不伪造运行指示 |
| `src/YDesktop.Host/Views/LaunchpadWindow.cs` | 桌面、收藏、独立演示标签；真实入口搜索、右键收藏、可见错误反馈；搜索无障碍名称与当前目录一致 |
| `src/YDesktop.Host/Platform/GlassWindow.cs` | 正式 `Window.SystemBackdrop` 生命周期、原生 Acrylic 控制器、独立材质展示策略；实际激活状态单独保留；无抢焦循环、无全局置顶 |
| `src/YDesktop.Host/PreviewApp.cs` | 异步桌面读取、显式打开、刷新、收藏、环境状态诊断、搜索冒烟加载时序修正 |
| `src/YDesktop.Host/RuntimePaths.cs`、`Program.cs`、`scripts/Start-Preview.ps1` | 独立 glass-preview 配置；保留旧浅色／实色配置；可选项目自有彩色材质底板 |
| `src/YDesktop.Host/Platform/MaterialProbe.cs` | 仅作为已知窗后颜色的技术诊断窗口，默认不启动，随预览退出 |
| `src/YDesktop.Host/app.manifest` | 仅本程序请求 Common Controls v6，以正确访问 Shell 图标列表 |
| `experiments/MaterialCompare/` 与两个 MaterialCompare 脚本 | 最小 WPF／公开 DWM 材质对照；不在主 solution，不是第二套产品，无新增第三方包 |
| `ui/strings/`、核心测试、README、Brain、运行说明 | 中英资源、三项实际目录／设置领域测试、真实状态和验收入口 |

图标从本机 Shell 读取，仅内存使用，没有复制进产品资源或对外发布。部分快捷方式仍可能使用通用图标；没有声称所有图标加载、链接有效性均已验收。118是本轮桌面入口数量，不是安装应用总数。`.lnk` 目标尚未分类，可能包含非应用、失效或有参数入口；`.url` 未收录。

## 3. 真实验证与失败记录

- 主 solution 锁定构建：0警告、0错误，日志 `.artifacts/logs/build.txt`。App SDK 2.6.4、.NET SDK 10.0.403 项目内工具链不变。
- Core：17/17通过，覆盖原配置保护／布局与新增目录类型、身份去重、Unicode、常驻材质／收藏持久化。结果 `.artifacts/test-results/`，不代表UI或视觉通过。
- UI 冒烟：四窗口、真实目录加载118项、中文演示搜索1项、空搜索0项、主题／语言切换。结果 `.local/glass-preview/ui-smoke.json`。首次两项失败是新 TextBox 尚未 Loaded 就修改文本导致的测试时序问题，等待实际 Loaded 与结果状态后已通过，未降低断言。
- 实际鼠标操作：Dock 收纳可打开／收起；重新点击搜索框后输入“微信”，真实目录筛出企业微信和微信两项。未点击真实程序启动按钮。第一次自动文字输入未生效，重新聚焦后验证，不把失败尝试隐去。
- 中文整词输入不等于拼音 IME 组合／候选、Esc 取消和跨窗口焦点全部通过；这些仍待人工验收。
- 正式 SystemBackdrop 接入后曾在退出阶段出现 `OnDefaultSystemBackdropConfigurationChanged` 的 target 无效异常；已对自有配置覆写该默认回调，避免断开后查询默认 target。最终运行的退出记录单独核对，不能用历史启动证明最终版本。
- WPF 对照构建0警告／0错误，已实际运行；公开 DWM 暗色、背景类型、圆角调用返回0，但画面为灰条。点击“退出对照”后日志记录 clean exit，无对照进程残留。
- 最终主预览重新执行完整冒烟后，5项行为检查通过，最后一条为 `session-exit clean=true`；最终会话无 `unhandled`／启动／冒烟／材质错误事件，两个预览进程均为0。最终审计 `.artifacts/glass-review/final-audit.json`；16个原文件修改、14个新增文件，Git共81个未跟踪文件，未暂存或提交。独立WPF实验锁文件没有新增NuGet包。

## 4. 材质结论：仍是阻塞项

独立材质策略让 Dock、时钟、音乐在实际 `active=false` 时仍可记录 controller `Active`，没有假装取得真实键盘焦点。后续观察也出现过整组 `Fallback`；当时仅 EnableTransparency=1 不足以确定全部系统条件。最后诊断为高级效果开启、动画开启、高对比度关闭、节能 Disabled。

**关键失败：**已知彩色底板确在 Dock 后方时，WinUI 捕获仍为近黑底；控制器 Active 不能作为真实毛玻璃成功证据。正式 SystemBackdrop 宿主、HostBackdropBrush＋扩展框架、26100+重定向Alpha试验未取得有效透色改善；无效DWM附加调用已撤去。最小WPF／原生DWM对照仍为灰条；不能据此声称换成WPF就自动解决，也不能推论所有Windows或所有WPF路径都不可能。

真实截图：`.artifacts/glass-review/winui-dock-active-black.png`、`wpf-native-dwm-gray.png`。前者来自窗口Alpha试验检查点，后者来自最小WPF对照；它们是未通过证据，不是最终视觉宣传图。尚缺亮／暗壁纸、失焦音乐、完整桌面、透明角落跨进程命中的有效验收。

历史 GlassBoard 对照源码存在背景快照加模糊路径（只读参考 `Desktop-Glass-Lab/GlassBoard-Source/src/GlassBoard/GlassWindow.cs` 的 CaptureRegion／AddBackdrop，约348、489行），因此不能把它的观感等同于原生 Desktop Acrylic。本轮未复制其代码、材质或封面；也没有启用桌面捕获循环来假装达标。

## 5. 当前架构取舍与下一步

保留 C# Core 领域和 WinUI 收纳／配置流程；把玻璃渲染继续作为独立可替换的窗口材质职责。本次证据不足以批准完整迁移WPF。**下一次开发只解决一个可观察的背景采样／合成问题，再谈扩展。** 下一项应以已知底板上的透色、模糊和失焦结果为判据，对照原生 Composition 的背景采样路径；若采用小区域背景快照，须明确采样频率、只在内存、避免自身反馈、移动／动态壁纸延迟和资源成本，不把静态截图冒充实时透明。

之后才集中做中文IME、透明边缘命中、多DPI、真实启动／窗口切换，最后再接GSMTC。音乐当前只是无音频预览。当前原生任务栏、桌面图标和托盘全部保持原样；隐藏前需用户再次确认，且先补齐可访问托盘、通知和恢复入口的方案。

风险：玻璃核心未达标；顶层工具窗不是Shell，Win+D／全屏／多屏仍有限；收藏优先不是完整排序／文件夹；Shell图标读取依赖本机扩展，慢调用虽限并发但不能强制取消；真实链接／媒体／窗口管理与安装恢复尚未完成。未测长期CPU/GPU/idle power，不提供伪跑分。

## 6. 运行、恢复与边界

普通权限项目终端：`& './scripts/Start-Preview.ps1'`；退出：`& './scripts/Stop-Preview.ps1'`。详细人工流程见 `docs/R1_USER_REVIEW.md`。默认仅使用 `.local/glass-preview/`；原 `.local/r1-preview/profile.json` SHA-256与本轮前一致。可选 `-MaterialProbe` 创建自有技术底板，不更换壁纸；对照单独用 `Start-MaterialCompare.ps1`，退出加 `-Quit`。

改动前源码与旧配置68文件已按条目哈希校验备份：`.artifacts/baselines/R1-before-glass-20261101-070958/source.zip`，ZIP SHA256 `112029FD8E77E6F5BF1E75EC4F144BAB7566D041973CCA808589F5590D6A9CD4`。包含源码／文档／旧profile，不复制SDK或生产软件。运行说明原先混入附件全文，原说明已保留在 `.artifacts/glass-review/previous-review-guide.md`，附件原文另存，不丢弃用户内容。

七份M0、M1_RESCOPED_PLAN、Design System和Development Gate按基线校验保持原文。没有系统工具安装、注册软件包、隐藏任务栏、Explorer重启、注入、全局PATH变更、开机启动、桌面文件搬移，未改第三方软件或浏览器设置。Git仍main、无HEAD、无remote、作者未配置；未add/commit/push，空git diff不代表无变化。

## 7. 参考依据

- [微软 SystemBackdrop 生命周期与自定义配置](https://learn.microsoft.com/en-us/windows/windows-app-sdk/api/winrt/microsoft.ui.xaml.media.systembackdrop)：在Window.SystemBackdrop上管理目标与控制器；本项目实际编译API为2.6.4。
- [微软系统背景材质](https://learn.microsoft.com/en-us/windows/apps/develop/ui/system-backdrops)：Acrylic为半透明毛玻璃，Mica为壁纸着色的不透明材质；默认面向瞬时UI，常驻效果需本机验证。
- [微软 SystemBackdropState](https://learn.microsoft.com/en-us/windows/windows-app-sdk/api/winrt/microsoft.ui.composition.systembackdrops.systembackdropstate)：Active／Fallback／HighContrast是控制器状态，仍需实际画面证据。
- [微软 DWM窗口属性](https://learn.microsoft.com/en-us/windows/win32/api/dwmapi/ne-dwmapi-dwmwindowattribute)：本轮仅自有HWND上的公开API试验；成功返回值不等于玻璃观感成功。
- [微软 Shell 图标列表](https://learn.microsoft.com/en-us/windows/win32/api/commoncontrols/nn-commoncontrols-iimagelist)：Common Controls v6及图标句柄生命周期。
- [WPF WindowChrome 源码](https://github.com/dotnet/wpf/blob/main/src/Microsoft.DotNet.Wpf/src/PresentationFramework/System/Windows/Shell/WindowChrome.cs)：最小对照使用公开GlassFrame配置，不引入专有渲染代码。
