# PROJECT_BRAIN — Y Windows Desktop Customization

更新时间：2026-11-01。**Dock收纳／动效增量已实现：构建0警告/0错误、Core17/17、桌面入口118项、中文整词筛选已验证。玻璃画面仍未通过：Active日志不能代表透色成功，最小WPF对照也未解决。** 详见第15节。最终只留悬浮Dock，隐藏原任务栏前再确认；生产部署未批准。

## 0. 恢复工作顺序（所有 Agent / Codex 必读）
1. 先读SCOPE_DECISION、本文最新第15节、[本轮实现记录](PLANS/GLASS_DOCK_IMPLEMENTATION_2026-11-01.md)、[运行入口](docs/R1_USER_REVIEW.md)、[开发授权](PLANS/M1_R1_DEVELOPMENT_GATE_2026-11-01.md)，再读AGENTS、M1_RESCOPED_PLAN、DESIGN_SYSTEM及其余产品文档；第14节及M0文件只作对应检查点的历史证据。
2. 使用本地工具核验当前文件、Git 分支、dirty state、已安装 Windhawk Mod / PowerToys / GlassBoard 状态。不要根据旧聊天假定现场不变。
3. 研究阶段只读 Windows 环境；禁止自动执行修改注入、Explorer 重启、系统设置、升级、安装卸载、隐藏桌面、Shell 注册表改写。
4. 记录证据与来源，明确区分已验证事实、推断、建议和未解决问题。
5. 项目内R1编码/构建/普通权限手动预览已获批准；SDK项目内安装也已单独批准并完成。下一步先审查现有候选，不能把编译或控件树当作视觉通过。

## 1. 产品一句话
以原创浮动 Dock、All Apps 和可选玻璃组件形成统一桌面体验，通过一个安装入口管理可拆装模块与精选 PowerToys 能力；GlassBoard 为交互参考，Windhawk 仅作可选原生任务栏技术，不改 Windows Shell。

## 2. 来自真实对比的结论
- 2026-11-01 用户展示两张真实 Windows 桌面截图：
  1) 最大化 Chrome：黑色顶部 Mac Island 占据标签/工具栏视觉位置，不自然，干扰原有窗口。
  2) 桌面：底部悬浮 Dock 已有视觉价值，但密密麻麻的桌面快捷方式仍在，原桌面操作逻辑未改变。
- 用户明确更喜欢 GlassBoard 提供的“Dock 内全应用收纳入口+桌面可保持干净”的逻辑、以及音乐玻璃块等自由桌面组件。
- 结果：**GlassBoard = 产品交互基准；Windhawk = 原生 Windows UI 增强/动效参考；PowerToys = 选择性能力来源**。
- 不把“macOS 完全仿真”作为验收，不把顶部 Island 作为默认功能。

## 3. 历史跨应用一致性目标（已冻结，不属于当前 M1/M2）
- 文件资源管理器 Explorer：文件列表、导航区、标签栏、命令栏的统一毛玻璃/色彩等（先研究成熟 Windhawk File Explorer Styler）。
- Chrome：标签栏、地址栏、窗口边框、主题，区分浏览器 UI 与网页内容；“整个 Chrome 透明”不能预设为可实现且安全。
- Start / Notification / Settings：优先已有 Windhawk Styler 和兼容的统一主题参数。
- 第三方程序：按接口/进程类型分级，绝不承诺一个 Hook 覆盖所有窗口。
- 需要设计 token 化：深蓝/浅色方案、透明度、模糊、圆角、边框、间距、图标和动画曲线。

## 4. 产品级原则
1. 默认安全、可恢复、可卸载；保留 Windows Explorer + Wallpaper Engine。
2. 风格统一不等于所有窗口强制透明；阅读清晰、对比度、性能优先。
3. 桌面清理不可移动或删除文件；必须逐项确认收纳入口正常。
4. 逻辑、布局、视觉资产严格分离；国际化，从第一版起中英资源独立。
5. 用户手动进行最终视觉 QA；不得反复自动做“肉眼审美是否通过”的昂贵闭环。
6. 安装/升级/卸载应具备幂等性、断点恢复、备份清单和原值恢复，禁止静默覆盖第三方设置。
7. REA 只用于研究可观测行为、合法互操作与技术原理，不作为复制无授权代码/素材的捷径。

## 5. M0 前的历史技术架构（当前推荐见第12节）
A. Windhawk Mod(s)：任务栏视觉 Dock、必要的 Explorer/Start/Notification Styling；限制 Hook 范围。
B. Launchpad：按需出现的 All Apps UI 与应用目录索引；是否复用已有原生入口待 Codex 论证。
C. Widget Host：选装音乐/时钟/更多组件，可独立关闭；不直接注入浏览器或 Explorer 绘制复杂媒体 UI。
D. Theme Engine：统一配置 token、兼容分层、配置迁移、显式撤销。
E. Package / Orchestrator：依赖检测、安装与验证、版本锁、更新回滚、模块安全开关。
F. PowerToys：已有 PowerToys 能力通过官方 API/扩展/快捷调用接入，不重打包其所有模块。

## 6. 本地设备历史基线（均需运行前重验）
- Windows 11 Pro Build 26200。
- Windhawk 1.7.3；多种已启用任务栏/Start/Notification Mod；Mac Island & Dock 2.1.0 已安装但最近状态为 disabled。
- Wallpaper Engine 正在使用；PowerToys 曾安装 0.102.3001，模块配置已有一批开启。
- GlassBoard-Source 当前有本地 clone；v0.9.20.38 便携预览曾运行；二者配置不得覆盖。
- Windhawk 备份曾在 D:\AI\Backups\Windhawk-MacIsland-20261101。
这些只是历史观测，不是新的读取结论。

## 7. 第一研究轮（Codex）输出要求
详见 CODEX_DESKTOP_RESEARCH_BRIEF.md。包括实现可行性矩阵、Chrome 真实能力边界、桌面文件安全、Windhawk/XAML 兼容、PowerToys 与打包、性能验证、逆向策略、证据与风险、M0/M1 POC 取舍。**只调研不修改目标电脑**。

## 8. 当前最近操作与边界
本轮 ChatGPT 在独立项目目录建立文档，不应影响已安装的 Windows 应用、已工作的 Windhawk Mod 或其他项目。未授权自行发布到 GitHub。

## 9. 当前项目名称、桌面端启动约束（2026-11-01）
- 正式工作名称（暂定）：**Y Windows Desktop Customization**。原 YUKI Desktop 工作目录已整体更名，保留 .git 和项目文档；现位于 D:\Users\JCLXJ\Documents\AI Project\Y Windows Desktop Customization。
- 使用 **Codex Desktop UI** 的本地项目会话执行 M0，不使用 Codex CLI，不自动提交或托管研究会话。启动说明参见 CODEX_DESKTOP_START_HERE.md；可直接复制 CODEX_DESKTOP_PROMPT.txt。
- TASK_BOOK.md 是现阶段完整任务基准；所有开发 Agent 必须先读取它，随后才进行独立研究。
- 本目录 Git 仓库已通过 git init 创建，但截至此次记载还没有初始提交、没有 remote；不要误以为已有产品源码/研究结果。
- 先前 CLI 研究尝试未产出最终报告；它不是 M0 成功证据。M0 是否完成须以 Codex Desktop 实际输出的 RESEARCH 文档与用户验收为准。
- 2026-11-01 当前仅创建项目与任务资料，没有更改本机已安装 Windhawk、GlassBoard、PowerToys 或桌面配置。

## 10. 最新状态：Codex Desktop M0 研究交付（2026-11-01）

本节更新前文的“研究准备/待执行”历史状态。TASK_BOOK、ROADMAP 和第9节保留立项时原记录；它们不表示本轮研究尚未执行，也不代表 M1 已批准。

### 实际输出与恢复入口

- [完整研究报告](RESEARCH/CODEX_M0_RESEARCH_2026-11-01.md)：推荐架构、参考实现、Explorer/浏览器边界、Catalog/Widgets/PowerToys、安装恢复和性能预算。
- [可行性矩阵](RESEARCH/FEASIBILITY_MATRIX.md)：逐模块多路线、Windows目标与现有Mod重叠。
- [风险清单](RESEARCH/RISK_REGISTER.md)：24项风险、缓解、恢复及验证门槛。
- [M1原型规划](RESEARCH/M1_POC_PLAN.md)：3个候选、3轮迭代、14项任务、28项验收；**尚未实施**。
- [架构决策日志](RESEARCH/DECISION_LOG.md)：16项ADR，区分已确认约束和待评审建议。
- [证据索引](RESEARCH/SOURCES_INDEX.md)：官方URL、源码提交/blob、本地行号、Context7实际请求及证据缺口。
- [只读与文件变更核对](RESEARCH/READ_ONLY_AUDIT.md)：Git状态、文件变更和受保护对象抽样哈希核对。

### 推荐架构（待用户评审，非已批准实现）

首选原创 C#/WinUI 3 按需 Launchpad＋Catalog；普通任务栏固定 All Apps 先验证交互，之后在隔离环境评估最小 Windhawk 原生 Dock 动效；可选独立 WidgetHost；语义主题token＋版本化adapter；按需事务管理与恢复。WPF是Host备选，CmdPal Grid/Dock是实质对照；不默认独立覆盖Dock或顶部Island。

### 关键新增证据

- 本机只读基线为 Windows 25H2 26200.9711；Windhawk文件1.7.3；Mac Island 2.1.0 Disabled=1，Taskbar Styler 1.10与Background Helper 1.2仍启用。配置启用不等于Hook运行验证。
- PowerToys安装/文件版本0.102.3001.0，位于D:\AI\Apps\PowerToys；本轮未检测到其进程。官方Settings CLI和本机bin文件已核对，启停需退出PowerToys，不能热写JSON。当前CmdPal文档已有Grid/Dock。
- 本地GlassBoard HEAD为5141a59a8d6f9f2c9bd24dc684f040ccfb481287，实际目标net48/WPF；GlassDesk 1.4是net10/WPF，不能混用历史构建结论。
- Explorer Styler在线1.7.2有XAML diagnostics单消费者冲突和传统绘制Hook；LiquidGlass主题宣布停更；本机未试装/验透明。
- Chromium在线源码对若干frame/toolbar/tab主题色强制opaque。Chrome/Edge优先官方外观，不承诺整窗穿透；本机156版Mica开关尚未核实。
- Mica不等于实时透视，Acrylic支持场景及fallback必须逐表面验证。官方页面省电描述存在差异，实色降级为设计基线。
- 源码可见不等于可复制；本轮分析者已读取参考源码，后续若要求严格clean-room，需要规格与实现人员/上下文隔离，不能宣称本轮已经完成隔离开发。

### 已完成与未完成

已完成：完整文档阅读、本地历史与源码只读研究、官方资料/许可交叉核对、M0文件交付。当前仓库仍为main、无提交、无remote；未git add/commit/push。

未完成：原型代码/构建、实际UI/性能/兼容测试、人工视觉验收、最终许可证选择、M1测试环境与系统操作授权。预算与架构只是建议，不是实测成功。没有修改生产Windows、Mod、PowerToys、Wallpaper Engine、GlassBoard或浏览器设置，没有部署/注入/重启Explorer/隐藏移动删除桌面文件。

下一轮先由用户评审ADR与M1范围。推荐明确允许编写无注入All Apps原型，并指定隔离测试目标；任务栏Mod试验、工具安装、真机测试各自需要具体范围，不能从M0研究授权中推导。视觉默认值、Widget层级取舍及发布许可证继续由用户决定。

## 11. 最新用户产品决策：Desktop Experience First（2026-11-01）

**本节和 SCOPE_DECISION_2026-11-01.md 更新并覆盖第3、5、7、10节中旧的开发优先级推荐；历史研究不删除。**

- 用户明确暂缓 Chrome、Explorer、Edge、Start、通知、系统设置等全局视觉改造，**先让桌面本身成为漂亮且实用的整体**。
- 用户最看重 GlassBoard 的清爽桌面、浮动透明 Dock、All Apps 收纳和音乐/时钟玻璃组件；Mac Island 的原生动效只是参考，不让顶部黑色 Island 成为默认方案。
- 用户不坚持必须使用 Windhawk。应优先比较**自研 WinUI3/WPF+Win32 Dock 与 Launchpad**（不依赖 Windhawk）以及**可选 Windhawk 原生 Dock + 自研 Launchpad/Widgets**，以实测的交互、视觉、资源与稳定性选择。
- WinUI3 不是 Windows Shell 替换 API；自绘 Dock 仍是应用窗口并消耗资源。一键安装可以统一管理多个模块/进程。
- PowerToys 是可选效率模块；先检测/复用已安装版本，允许用户选择通过可信官方渠道安装缺失依赖，不能无提示打包或覆盖全部配置。
- 第一版允许一个可运行的 Dock+All Apps 交互原型（在明确获准的测试环境），音乐/时钟组件布局及技术边界应提前规划。模块清单和恢复契约从第一天设计，完整安装器原型随后开发。
- 本轮 ChatGPT 已更新 `ROADMAP.md`、`PRODUCT_VISION.md`、`ARCHITECTURE_OPTIONS.md`，新增 `SCOPE_DECISION_2026-11-01.md` 和 `CODEX_DESKTOP_M1_REPLAN_PROMPT.txt`。这些是**计划文档变更**，没有代码/系统安装/注入/生产配置修改。
- **Codex 工作方式继续限 Desktop UI，禁止通过 Codex CLI 启动。** 下一轮先用新提示词制定 `PLANS/M1_RESCOPED_PLAN.md`，随后再决定是否批准编写可运行原型。

## 12. 最新交付：M1 桌面体验重规划（2026-11-01）

已按第11节用户决定完成 [M1_RESCOPED_PLAN.md](PLANS/M1_RESCOPED_PLAN.md)；第11节末的“下一轮制定”现在已完成。新计划包含旧/新变化、A/B实质比较、首版线框与六条旅程、框架选择门、目录/IPC、模块安装恢复契约、三轮迭代、14项验收、风险和7项新决策。旧M0七份RESEARCH文件保持原样，不把其旧28项验收全部设为新M1阻断。

### 当前唯一首选及证据边界

- 首选路线A：C#/WinUI 3 DesktopHost常驻一个Core，Dock＋按需Launchpad＋小型管理器；逻辑层与Catalog/Windows互操作分开；启用组件才运行独立WidgetHost。PowerToys选装，签名安装入口以后编排多个独立模块。
- Windhawk不作为必需依赖。只有原生任务栏语义/单Dock取舍明确需要时，单列隔离B实验；B启用时不同时显示A主Dock。没有新Mod实现或部署。
- 首个样片必须出现浮动Dock、All Apps、真实时钟与清楚标记的音乐预览，随后同阶段接真实目录/公开GSMTC；普通固定入口不再作为第一版视觉交付。
- WinUI工具窗口、非激活显示和切换器接口已通过Context7与官方原文核对；它们不保证Win+D永久桌面锚定。HTTRANSPARENT也不是跨进程通用点击穿透。失焦玻璃/命中/中文输入/层级在最早样片验证，必要时用WPF小样有界对照。
- 初版保留系统任务栏、不占AppBar工作区；最大化/全屏时自有UI退场，接受一定双入口和再次调用代价。对目标硬件没有真实透明证据时只能称交互原型，不能宣称玻璃核心完成。
- 当前SDK下载表2.6.4为待锁定候选，未编译；本轮没有重测M0机器和第三方运行状态。参数、资源目标、时序均为提案而非跑分。

### 实际文档变化

新增 `PLANS/M1_RESCOPED_PLAN.md`；更新 `DESIGN_SYSTEM.md` 为v0.2具体布局/主题/交互提案，更新本文件恢复入口、`ROADMAP.md`重规划完成项与`README.md`入口。其余原有文档与M0成果按本轮前后SHA-256核对。Git仍为main、无提交、无remote；没有add/commit/push，未跟踪文件不显示在普通git diff里。

### 下一步与用户取舍

下一步是用户评审新计划后明确允许项目内原型开发，以及构建/运行的测试目标。建议先R1完整桌面视觉交互样片，再R2真实应用和媒体，R3共存/资源/故障验收；M2完善日用与便携模块，M3实现集合包安装。代码、自动测试、真机运行、人工审美与部署各自记录状态。

需要用户决定的是：是否接受初版保留原任务栏与Dock退场策略、Widget在Win+D后可能需再次显示、具体测试目标/工具安装范围、样片视觉反馈及日后许可证。系统/浏览器美化冻结、Windhawk非必需等不再重复询问。

**本轮只改上述项目文档**；没有安装/升级工具、执行产品代码、注入、修改Windows/桌面图标/Windhawk/GlassBoard/Wallpaper Engine/PowerToys/浏览器设置，也未改历史参考项目。尚未完成任何M1运行验收。

## 13. 正式进入 M1-R1 开发（2026-11-01）

**状态：M1 重规划评审通过；项目目录内原创 UI 原型开发获准。尚未有任何 R1 代码/构建/运行验收，不等于生产 Windows 部署批准。**

- 本轮审查了 `PLANS/M1_RESCOPED_PLAN.md` 和 `DESIGN_SYSTEM.md`；微软官方 AppWindow / CreateForToolWindow / System Backdrops 说明验证了可创建工具窗和 Acrylic，但不保证原生任务栏语义、Win+D 永久锚定或常驻材质性能。
- **授权范围**与首个代码实施目标见 `PLANS/M1_R1_DEVELOPMENT_GATE_2026-11-01.md`；Codex Desktop UI 的可复制实施指令：`CODEX_DESKTOP_M1_R1_START.txt`。不使用 Codex CLI。
- R1 要实现原创 WinUI 3 Dock、可交互 All Apps、真实时钟、标记为预览的音乐卡片及中英/深浅主题；音乐真实媒体、应用真实发现与启动、长期单 Dock、Win+D 永久桌面锚定在后续门槛验证。
- **暂时接受**原任务栏和自绘 Dock 共存、Widget 可能受 Win+D 隐藏、全屏时自有界面退场；不得把它们写成已经解决的产品行为。
- 限制：不在生产环境安装系统工具、注册软件包、注入 Windhawk、修改 Windows/Explorer/Wallpaper Engine/PowerToys/桌面图标、设开机启动、推送远端。允许在项目内编码、构建（若工具链存在）、运行用户可手动退出的普通权限预览；缺少 SDK 应通过 Codex Desktop UI 请求用户批准官方安装。
- 2026-11-01 审查时核对：`C:\Program Files\dotnet\dotnet.exe --info` 显示有 .NET runtimes（6/8/9），但 **No SDKs were found**。本地 Git main 未有 HEAD 提交、无 remote，且 `git config user.name/email` 均未设置；必须由用户配置自身身份再创建首次提交，不得冒用参考仓库作者。
- 此时还没有 R1 实际实现与测试证据；后续以 `PLANS/R1_IMPLEMENTATION_REPORT.md` 和实际构建/操作为准。

## 14. 当前实现交付：M1-R1（2026-11-01）

第13节的“尚无代码/工具”是开工前状态，现已更新。详见 [实现报告](PLANS/R1_IMPLEMENTATION_REPORT.md)、[人工预览入口](docs/R1_USER_REVIEW.md)及 [依赖清单](DEPENDENCIES/README.md)。

- 已有原创C#源码：独立Core领域/布局持久化、WinUI 3 Dock/Launchpad/真实时钟/标记为预览的音乐卡片、中英/深浅主题、玻璃/实色及减少动画、正常退出。应用目录全部受控演示，不包含真实启动路径；未实现R2 Catalog/GSMTC。
- 用户单独批准后，仅在本项目 `.tools/dotnet` 解压官方.NET SDK 10.0.403 x64，SHA-512匹配；没有系统安装/PATH修改。NuGet缓存、CLI home和临时输出在项目内。
- 最后一次锁定构建0警告/0错误；14项Core测试全部通过；16个锁定NuGet依赖签名/内容哈希核验通过。App SDK为2.6.4，实际二进制许可不是整包MIT；公开分发审查待做。
- 初次WinUI启动缺少App.xaml元数据/资源初始化已修复；四个窗口创建并有材质日志，Launchpad控件树含12个演示项和可获焦搜索框。截图与目标画面不一致，未作为有效视觉证据。桌面交互被中断后没有继续发送输入。
- Launchpad真实激活时controller为Active，失焦为Fallback；Dock/卡片初始失焦Fallback。**常驻透明Dock尚未视觉达标**，未做鼠标命中/中文IME组合输入的有效验收，不得写成R1全部通过。
- R1暂为一个进程四个独立窗口，未拆WidgetHost。前台最大化/全屏收起Dock/组件；Win+D永久桌面锚定仍未解决。资源预算尚未测，不能拿短时工作集当跑分。
- 已通过项目内正常退出请求关闭原型，确认无YDesktop.Preview进程。启动：在本项目普通权限终端执行 `& './scripts/Start-Preview.ps1'`；退出：界面退出按钮或 `& './scripts/Stop-Preview.ps1'`。不自动拉起，不注册包/自启动。
- Git仍main、无提交/remote、作者未配置；未add/commit/push。七份M0、新M1重规划和Design System保持原文，工具/缓存/日志/二进制忽略。

下一轮先由用户按验收入口检查现有样片，修复真实渲染、失焦材质、鼠标和IME问题，随后才考虑R2。没有修改生产Windows、系统任务栏、桌面文件/图标或Windhawk/PowerToys/Wallpaper Engine/GlassBoard/浏览器配置。

## 15. 当前增量：玻璃／Mac式动效／桌面收纳（2026-11-01）

- 用户最新范围是先做GlassBoard式材质、Mac Dock动态、桌面入口收纳及组件材质，逐步调整；最终只留悬浮Dock，但隐藏Windows任务栏前必须再确认。附件中的完整成品指令不自动成为本轮授权，存档见 `docs/FINAL_RELEASE_BRIEF_REFERENCE.md`。
- 已实际修改原创源码：桌面KnownFolder顶层读取支持入口（本机118项）、Shell图标、Unicode搜索／收藏、收纳首项与5个快捷槽、邻项联动放大／升起／回落和固定命中槽；点击真实入口才会Shell启动。本轮未启动随机真实程序，未解析完整Start Menu／UWP目录或运行窗口。
- Dock／时钟／音乐使用独立材质展示策略，真实active=false时可为Active；不抢焦、不全局置顶。正式 `Window.SystemBackdrop` 接入已替代裸目标接入；断开阶段默认配置回调异常已修复并重跑。**关键未达标：彩色底板上Dock仍近黑，WPF／原生DWM最小对照仍灰。不能称为真正玻璃视觉已完成，也不据此全盘迁移WPF。**
- 保留WinUI收纳／配置与C# Core，材质职责继续隔离；下一项仅验证可观察的背景采样／合成，不扩展安装器和真实媒体。若评估背景快照路线，必须明确内存、频率、自身反馈和动态壁纸延迟，不把静态底图冒充实时透明。
- 构建0警告／0错误，Core17/17；UI冒烟覆盖四窗、118入口、中文演示搜索、空态、主题语言。实际鼠标收纳开关、中文“微信”筛出两项；中文IME组合／候选、透明角落、多DPI／Win+D仍待验收。音乐保留清楚标记的无音频预览，时钟是真实时间。
- 默认启动独立 `.local/glass-preview/`，旧 `.local/r1-preview/profile.json` 保持原哈希。项目内源码／旧配置68文件校验备份在 `.artifacts/baselines/R1-before-glass-20261101-070958/`。近黑／灰条失败截图在 `.artifacts/glass-review/`，不是视觉通过证明。
- 运行：`& './scripts/Start-Preview.ps1'`；退出：`& './scripts/Stop-Preview.ps1'`。可选 `-MaterialProbe` 为自有测试底板。WPF实验不在主solution，运行 `Start-MaterialCompare.ps1`，退出 `-Quit`；不安装新工具或维护第二套产品。
- 详见 [增量实现与证据](PLANS/GLASS_DOCK_IMPLEMENTATION_2026-11-01.md) 和 [人工验收](docs/R1_USER_REVIEW.md)。七份M0、M1重规划、Design System、Development Gate及旧profile保持原文／原哈希；用户的新AGENTS指令生效。Git仍main无HEAD、remote和作者身份，未add/commit/push。生产Windows／第三方软件、原任务栏、桌面图标和文件均未更改。

## 16. Claude 接手 — 原生 Windows 桌面融合路线（2026-11-02）

**用户决策：** 不接受 Codex R1 当前的独立 WinUI 3 多窗口粗糙样式作为成品，决定让 Claude 重新负责架构研究和正式实施。优先参考 Windhawk 对真实 Windows 11 任务栏的 XAML/原生修改，GlassBoard 的完整应用收纳/桌面组件/玻璃效果作为产品质量基线。目标是单一原生 Dock + 按需真实 All Apps + 可选真实媒体/时钟 + 可一键恢复的统一安装管理器，而非四个常驻浮窗。

**新恢复入口：** 首先读取 `CLAUDE.md`、`CLAUDE_TAKEOVER_2026-11-02.md`、`CLAUDE_ACCEPTANCE.md`、`CLAUDE_START_PROMPT.txt`；再读取本项目历史资料和 R1 失败实验报告。此前 Windhawk 不是必要技术的 ADR 属于历史研究，不阻止重新选型；参考软件代码不得直接无许可复制。

**2026-11-02 当前可证实的机器状态：** 已调用 `scripts/Stop-Preview.ps1` 关闭 `YDesktop.Preview.exe`，查询剩余进程为 0。Windhawk 现有 `windows-11-taskbar-styler` 1.10 与 `taskbar-background-helper` 1.2 启用，`mac-island-dock` 2.1.0 禁用；用户其它 Windhawk Mods 依旧保留。Git `main` 无首个提交，无远端；开发者身份未配置。项目旧代码和原始 M0/M1/R1 研究报告未删除，当前也**未部署新的原生 Dock Mod 或正式安装包**。

**Claude 实施授权边界：** 允许本项目内原创代码、构建和普通权限非安装式测试；实际修改当前 Windows 任务栏/Windhawk Mod、注入 Explorer、隐藏桌面文件图标、修改注册表、开机启动和第三方依赖，必须先提供可回滚变更方案并获得用户明确批准。应先在可隔离测试环境验证一个真正只有一个 Dock 的可见结果，再推动真实 All Apps、Widgets、组件安装器。不能只交文档就宣布完成。

**重要提醒：** R1 Core17/17 和已索引 118 桌面入口只是程序逻辑证据，不表示完整安装应用目录、真实音乐、真实玻璃或 Shell 原生体验已通过。旧截图的近黑 Dock/WPF 灰条是失败证据。用户本人做视觉验收，不以自动审美循环代替。

## 17. Claude 实施：原生任务栏 Dock 第一检查点（2026-11-02，已在隔离环境验证）

**架构裁决（取代 R1 浮窗 Dock）：** 路线 A ＝ 真实 Windows 11 任务栏 + 用户已装 Taskbar Styler 1.10 驱动的原创 Quiet Glass 样式（`modules/native-dock/profile/y-quiet-glass.json`）＋ 原创小型 Windhawk Mod `y-quiet-dock`（`modules/native-dock/mod/`，只变换 `#Icon` 视觉并设为不可命中，原生按钮槽位不变）。B（现成 Dock Animation）为备选；C（自制 Shell）拒绝。WinUI3 只保留给按需 Launchpad/组件。

**已验证事实（Windows Sandbox，同服务分支 UBR 9711，150% DPI；证据 `.artifacts/native-dock/checkpoint1-20261102/`，报告 `docs/NATIVE_DOCK_CHECKPOINT1.md`）：** 单一悬浮圆角深蓝玻璃 Dock + 托盘胶囊；`WindhawkBlur` 为实时背景模糊（真实窗口滑入时玻璃像素变化 134.2，离开回到 1.4）；1.40× 放大与邻项响应无裁切；放大状态下边界两侧真实点击 4/4 正确；点击激活/最小化、跳转列表、预览、托盘、时钟、Win+D、Alt+Tab、全屏退场均原生可用；动画效果关闭时不放大；实时禁用即恢复原生全宽任务栏；强杀 Explorer 后 12.6 s 自动恢复；Explorer CPU 有/无 Mod 差异在噪声内。用用户 11 个 Mod 的只读复刻彩排 Install→Restore，注册表差异 0 行（首轮发现并修复 `Remove-ItemProperty` 通配符回滚残留问题）。

**本机只读事实：** Win11 26200.9711；Windhawk 1.7.3 服务 + 托盘；Styler 主题 `SimplyTransparent`；Background Helper 仅最大化时模糊；Mac Island 2.1.0 禁用；任务栏居中、搜索/任务视图/小组件隐藏；单显示器；Wallpaper Engine（wallpaper32）运行中。快照：`.artifacts/baselines/windhawk-taskbar-20261102-034610/`（含 SHA256SUMS）。

**未完成：** 生产未部署——等待用户批准 `PLANS/NATIVE_DOCK_PRODUCTION_CHANGE_2026-11-02.md`（需一次 UAC）；Wallpaper Engine/多屏/其它 DPI/RDP/高对比度/睡眠/帧时间未测；用户审美验收待做；All Apps、GSMTC 音乐/时钟、安装管理器尚未开始。Git 仍无提交与作者身份，未 add/commit。

**运行/退出：** 沙盒测试机 `scripts/Sandbox/New-DockSandbox.ps1` → `wsb start --config <xml>` → `wsb connect --id <id>`（直接启动 WindowsSandbox.exe 在此环境崩溃）；关闭沙盒窗口即丢弃全部。构建 `scripts/NativeDock/Build-NativeDockMod.ps1 [-LocalMod]`；生产预览 `Install-NativeDock.ps1`（不加 `-Apply` 只读）；回滚 `Restore-NativeDock.ps1`，紧急 `windhawk.exe -exit`。

### 17.1 生产部署结果（2026-11-02 04:05，用户批准后执行）

- `Install-NativeDock.ps1 -Apply` 经 UAC 提权成功；日志 `.artifacts/native-dock/journal/apply-20261102-040541/`（before/after.reg、journal.json），提权输出 `.artifacts/native-dock/apply-elevated.log`。
- 已核实：Windhawk 未重启 Explorer（Shell PID 12260，启动于 11/01 21:25）即热加载 `local@y-quiet-dock_0.1.0_034930.dll`（SHA-256 一致）与 Styler Quiet Glass（39 项）；符号缓存已建立；其它 Mod 仍加载。
- 真实桌面（2560×1600，Wallpaper Engine）截图 `.artifacts/native-dock/live/`：悬浮玻璃 Dock + 托盘胶囊生效，14 个真实固定/运行项。
- **失败：生产环境悬停不放大**（提示框正常出现，图标尺寸不变）。沙盒与 11 Mod 复刻彩排中放大正常，原因未知。Explorer CPU（单核占比）：安装后 30 s 内静止 11.7%（加载期），稳定后静止 1.76%；悬停扫动 28.5%（无无-Mod 基线，可能含原生缩略图预览开销），未定性。
- 已构建 0.1.1（`local@y-quiet-dock_0.1.1_041048.dll`，SHA-256 `AB118550…B973AA`）增加诊断日志，`Update-NativeDockMod.ps1` 在沙盒复刻中验证可热替换并写日志；**向生产部署诊断版被权限系统拦截，等待用户单独批准**。生产当前仍为 0.1.0。
- 回滚可用：提权运行 `Restore-NativeDock.ps1`（会同时删除 previousDlls），或 Windhawk 关闭该 Mod / `windhawk.exe -exit`。

## 18. 用户纠偏后的新架构：YDesk 原生桌面层（2026-11-02，进行中）

**用户反馈（覆盖第17节方向）：** 只美化原生任务栏是错的。目标是 GlassBoard 式完整桌面：Dock 悬浮在屏幕下部（GlassBoard 位置），玻璃质感像 iPhone dock/通知（比 GlassBoard 更实、更有层次），动效用 Mac Island & Dock 方式；Win 键菜单整合进 Dock 并统一质感；Dock 固定项与当前任务栏一致且可自定义，另加应用集合（Launchpad）；托盘/表情/输入法/Wi‑Fi 等收进一个 Dock 组件；天气/时间/日期/电池/通知/蓝牙/音量做桌面组件；**Win+D 后仍保留我们的 Dock 和组件**（不像 GlassBoard 被清空）。

**已实测的技术裁决（证据 `.artifacts/glass-materials/`、`.artifacts/ydesk/`）：**
- 本机（含 GameViewer 虚拟显示适配器 + RTX 4060）上，普通应用窗口的 DWM 背景材质全部失效：HostBackdropBrush 黑、accent blur/acrylic 涂满整窗且无模糊、DWMWA_SYSTEMBACKDROP 仅灰色回退，激活与否、manifest（已确认 os=10.0）、layered、region 均无效。这正是 R1 近黑 Dock 的根因。Windows Sandbox 也不渲染 DWM 模糊，不能用于材质判断。
- 可行材质：**Windows Graphics Capture 捕获 Progman（24H2 起 Wallpaper Engine 的 WPEVideoWallpaper 在其子 WorkerW 中）→ GPU 拷贝到 CompositionDrawingSurface → 合成器 GaussianBlur + Saturation 效果 → 深蓝 tint + 顶部 sheen + 渐变边光 + 阴影**。实时、不含我们自己的窗口（无自反馈、截图/远程可见），帧率限 10fps（MinUpdateInterval）。
- Win+D：topmost tool window 的 Dock 保留；**owner 设为桌面图标宿主（Progman/WorkerW）的组件窗口保留**；普通/无 owner 组件被隐藏（GlassBoard 的问题）。
- GlassBoard 源码：WPF/.NET Framework 4.8，玻璃是 CopyFromScreen 截图模糊（非实时）。Mac Island：GPL‑3.0，Dock 本体是改造后的任务栏，玻璃窗口用 host backdrop；只借鉴技术思路，不复制代码。

**已实现并在真实桌面运行（非提权、无注入）：** `native/ydesk/`（C++/WinRT + Windows.UI.Composition + D2D/DWrite/WIC，用 Windhawk 自带 LLVM‑mingw 编译，`scripts/Native/Build-YDesk.ps1`，单 exe 约 2.2 MB + 外置 manifest）。Dock：通过 UI Automation 镜像原生任务栏按钮（与用户固定/运行项及顺序一致，AppID 解析链：任务栏 .lnk → AppsFolder → 路径 → 开始菜单同名快捷方式 → 运行窗口 exe），实时壁纸玻璃，Mac 式放大+邻项推开+指针锚定，名称标签，运行点，启动弹跳，点击启动/激活/循环/最小化，右键菜单（打开/新窗口/关闭/退出），全屏隐藏，Win+D 保留，点击穿透（仅 Dock 区域接收鼠标）。实测：放大与标签在真实桌面工作；空闲 CPU 0.16–0.62% 单核（10 s 采样，持续优化中），私有内存约 77 MB。
- 运行：`.local\ydesk\ydesk.exe`；退出：Dock 右键 → Quit YDesk、`ydesk.exe --quit` 或 Ctrl+Alt+Shift+Q。未设开机启动。

**未完成（下一步顺序）：** Launchpad 按钮与应用集合界面（复用开始菜单快捷方式索引 + 桌面文件分区，中文 IME 搜索）；Dock 托盘组件（托盘图标/输入法/表情/Wi‑Fi）；Win 键菜单整合与统一质感；桌面组件（时钟日期、天气、电池、通知、蓝牙、音量、GSMTC 音乐，owner=桌面宿主以保留 Win+D）；隐藏原生任务栏（自动隐藏 + Styler 透明穿透，需用户批准）；设置/自定义、开机启动、安装/卸载。生产原生任务栏仍为第17.1节 Quiet Glass 状态（y-quiet-dock 0.1.0 不生效），建议在隐藏原生任务栏的同一批变更中替换/回滚。Git 仍无提交。

### 18.1 YDesk Start / Apps / 系统磁贴（2026-11-02 06:40）

- 用户要求：去掉原生底栏、桌面清理干净、所有应用收进 Dock 的 Apps 图标（类 macOS Apps）、Win 键在 Dock 中（类 Finder），默认英文界面、Win 磁贴用原版 Windows 徽标；Win 键菜单应从我们的 Dock 弹出。
- 已实现并在真实桌面运行：Dock 左侧为原版 Windows 四格徽标（Start）与 Apps 磁贴，右侧为 Quick Settings（Win+A）与 Notifications（Win+N）；Apps 全屏玻璃集合（Apps＝Shell AppsFolder 全部开始菜单/商店应用，Desktop＝用户与公共桌面上的文件/快捷方式，搜索支持 IME，Esc/点空白关闭）；YDesk Start＝同一引擎的紧凑玻璃面板，从 Windows 磁贴上方升起，含搜索、Apps/Desktop、账户头像姓名、电源菜单（锁定/睡眠/注销/重启/关机）；独立线程低级键盘钩子把单按 Win 变为 YDesk Start，Win+组合键按顺序重放给 Windows（实测 Win+R 正常），Win+L 直接锁屏，Ctrl+Esc 仍为原生开始，`--native-start` 可关闭钩子；英文默认，`%LOCALAPPDATA%\YDesk\settings.ini` [ui] language=zh-CN 可切中文；日志 `%LOCALAPPDATA%\YDesk\ydesk.log`；任务栏自动隐藏时 Dock 注册为 AppBar 预留底部空间。
- 实测问题与处理：首版 Start 由钩子线程触发时未取得焦点，测试脚本键入的 “note” 进入了用户 Chrome 当时聚焦的输入框（Apple 账户验证码框，337985→337985note；页面在此之前已显示无法创建账户）。已向用户说明并停止在真实桌面发送合成键盘输入；改为 AttachThreadInput 取得前台＋激活时 SetFocus＋失焦即关闭，并在 Windows Sandbox 复测：Win→YDesk Start 获得焦点、拼音 IME 候选框定位正确、Esc 返回原窗口、Win+R 正常。
- 待用户批准（权限系统以“未授权持久化”拦截）：`scripts/Native/Install-YDesk.ps1 -Apply`（安装到 %LOCALAPPDATA%\Programs\YDesk、HKCU Run 开机启动、开始菜单 YDesk 与 “Restore Windows taskbar and desktop”）＋ 提权 `scripts/Native/Set-CleanDesktop.ps1 -Apply`（先撤销 Quiet Glass/local@y-quiet-dock，再 Styler 隐形穿透任务栏、暂停 Background Helper、任务栏自动隐藏、隐藏桌面图标；全部写入 %LOCALAPPDATA%\YDesk\clean-desktop.json，`-Restore` 一键还原）。两者必须一起执行，否则重启后既无原生栏也无 Dock。

### 18.2 干净桌面已在生产机应用（2026-11-02 06:45，用户批准 “Approve both”）

- 已执行：`Install-YDesk.ps1 -Apply`（%LOCALAPPDATA%\Programs\YDesk\ydesk.exe，HKCU Run\YDesk，开始菜单 YDesk 文件夹两项，安装日志 %LOCALAPPDATA%\YDesk\install.json）；一次 UAC 提权运行 `Set-CleanDesktop.ps1 -Apply`（transcript：%LOCALAPPDATA%\YDesk\clean-desktop-apply.log）。
- 实际结果（只读探测，无合成输入）：local@y-quiet-dock 注册、源码与 DLL 已删除，Styler 先还原为 Quiet Glass 之前的 7 项设置（导出 `.artifacts/native-dock/journal/apply-20261102-040541/restored.reg`），该原始设置已记入 clean-desktop.json，随后改为隐形穿透配置；Background Helper Disabled=1；任务栏 autoHide=True（Shell_TrayWnd 移到 y=1598–1670，屏幕高 1600）；桌面图标 iconsVisible=False（仅切换“显示桌面图标”，未移动/删除任何文件）。
- Dock：任务栏 Opacity 0 后 UIA 仍能读到全部按钮，Dock 镜像固定项与运行点不变；最大化 Chrome 停在 Dock 预留带之上（AppBar 生效）。证据：`.artifacts/ydesk/clean-desktop-dock-band.png`、`clean-desktop-dock-band-v2.png`（只截底部条带，未保存用户浏览内容）。
- 追加修复：自动隐藏的隐形任务栏在指针到达底边时会滑出并可能盖在 Dock 之上抢点击，Dock 轮询在指针靠近时检测 Shell_TrayWnd 是否在其 z 序之上并重新置顶（`dock.h` TaskbarAbove）。已重编译并更新安装版（sha256 6D855657…3D92），空闲 CPU 10 s 采样 0.00%，工作集约 123 MB。`Build-YDesk.ps1` 只在 .local 版本运行时拒绝构建。
- 未验证：底边滑出场景下 Dock 点击（需要用户实际操作或沙盒内 Windhawk 复现）；Win 键 → YDesk Start 在新状态下的人工确认；Apps → Desktop 页在图标隐藏后列出桌面项目（代码读取 FOLDERID_Desktop，与显示开关无关）。
- 还原：开始菜单 → YDesk → “Restore Windows taskbar and desktop”（自动请求 UAC，按日志还原 Styler、Helper、自动隐藏、桌面图标）；卸载程序：`scripts/Native/Install-YDesk.ps1 -Uninstall -Apply`。Quiet Glass 不会被恢复（用户已放弃该方向）。
- **更正：** 上文“UIA 仍能读到全部按钮”不成立。干净桌面生效后 UI Automation 读不到任何任务栏按钮（`ydesk.exe --dump-taskbar` 为空），Dock 实际退回到固定文件夹里仅有的 2 个 .lnk + 运行中窗口；这也是用户看到“Dock 有时显示另一套界面”的原因。已在 18.3 修复。

### 18.3 用户第二轮反馈后的实现（2026-11-02 22:30，已安装到生产用户目录）

用户反馈：Dock 像毛玻璃、要苹果液态玻璃；Dock 和 Win 菜单外圈黑框；Win 键要恢复原生从中间弹出的界面；托盘没了；通知/快速设置要放进 macOS 式顶部菜单栏；Dock 要可拖动排序、右键固定，逻辑像 macOS；Dock 偶尔换成另一套界面；连按两下 Win 会在两个 Chrome/ChatGPT 之间切换；Apps 内容不对，要把原桌面东西按文件夹/文件/快捷方式分类，Apps 改为后台扫描的应用并分类；Win+V、Win+Space、Win+X 位置和主题不对。

已实现并验证（构建 `.local\ydesk\ydesk.exe` sha256 18346C02…DBEB，已用 `Install-YDesk.ps1 -Apply` 更新安装版）：
- **液态玻璃**（`liquid_glass.h`）：Direct2D 直接绘制 Dock：实时壁纸只轻微柔化（σ 2 dip，非磨砂），圆角边缘 22 dip 内用位移贴图向内折射（最大 10 dip，单调不折叠），饱和度 1.3、提亮 5%，顶部高光边、左上/右下两处高光、内细边，浅而柔的投影（不透明 0.16），无深色外框（原黑框来自旧玻璃的深色阴影底板在抗锯齿边缘露出）。WallpaperSource 额外保留一份 D3D 纹理/D2D 位图供绘制。真实桌面截图：`.artifacts/ydesk/liquid-v1-band.png`、`liquid-v2-band.png`、`liquid-v3-band.png`。
- **Win 键恢复原生**：删除低级键盘钩子（`winkey.h`）与 YDesk Start 面板；Win 键和 Dock 的 Windows 磁贴都打开原生开始菜单（底部居中）；开始/搜索打开时 Dock 下滑淡出让位（前台窗口事件 + 轮询兜底）。沙盒实测：Win 两次后回到原窗口（不再在应用间切换）。
- **Dock 的 macOS 逻辑**（`dock.h`、`dock_pins.h`）：Dock 自己的保留列表 `%LOCALAPPDATA%\YDesk\dock.tsv`，首次从 Explorer 自己的固定记录 `Taskband\Favorites`（shell item id 列表）读取——本机 7 项按顺序：文件资源管理器、Wallpaper Engine、RyTuneX、设置、羽 Chrome、宸枫 Chrome、Steam；固定快捷方式复制到 `%LOCALAPPDATA%\YDesk\Pins`。运行中的应用由窗口本身分组（AppUserModelID，否则按程序；Explorer 文件夹窗口归入文件资源管理器），未保留的放在分隔线后、按启动顺序。拖动排序（其他图标平滑让位）、把运行中应用拖进保留区即保留、向上拖离 Dock 出现 “Remove” 并移除、右键菜单（该应用的窗口列表可切换 / 打开或新建窗口 / Keep in Dock 勾选 / 关闭窗口 / Quit YDesk，深色菜单）。沙盒实测：重排、拖入保留、拖离移除、拖回取消、右键菜单均按预期，`dock.tsv` 同步更新。
- **Apps 分类**（`apps_catalog.h`、`launchpad.h`）：Apps 页只保留可启动应用（去掉帮助文件、网页链接、卸载程序），按效率办公/网络与社交/AI/开发工具/创意设计/音乐与视频/游戏/实用工具/系统/其他分区（按常见名称与路径推断，未知归“其他”）；Desktop 页列出用户与公共桌面全部内容 + 显示在桌面上的系统图标（回收站等），按应用与快捷方式/文件夹/文档/图片与媒体/压缩包与镜像/脚本/其他文件/系统分区。本机：210 个应用、156 个桌面项目。沙盒截图验证分区显示。
- 测试工具：`scripts/Sandbox/New-YDeskSandbox.ps1` + `Invoke-YDeskSandbox.ps1`（一次性沙盒，真实点击/按键只在沙盒内）；`YDESK_TRACE=1` 记录图标位置；`ydesk.exe --dump-taskbar` 记录任务栏按钮。
- 性能：安装版空闲 10 s 采样 CPU 0.16% 单核，工作集约 158 MB。

### 18.4 透底玻璃、开始时缩小、顶部菜单栏沙盒原型（2026-11-02 23:05，已安装到用户目录）

用户反馈：玻璃仍不够透明、不是真正透底（把白色应用窗口移到 Dock 下面，Dock 仍显示壁纸）；按 Win 后 Dock 不应消失，可向下缩小；应用全屏时可选“隐藏 Dock”或“保留并缩小 Dock”；开始菜单/通知中心/快速设置/托盘直接用 Windhawk 现有的样式（mod），材质统一为液态玻璃。

已实现（安装版 sha256 2DBC602C…87BE）：
- **真正透底**（`behind_windows.h`）：Dock 下方与其重叠的窗口（最多 6 个，按 z 序）用 Windows Graphics Capture 按窗口实时捕获，叠在壁纸上再做液态玻璃折射；Dock 自身不在画面里（不会自我反馈），截图/录屏/远程仍能看到 Dock（没有用会让 Dock 从截图消失的 WDA_EXCLUDEFROMCAPTURE）。无法捕获的窗口（如管理员窗口）画成浅色面板。沙盒实测：白色资源管理器窗口在 Dock 下时 Dock 显示白色页面与其文字的边缘折射，黑色命令行窗口在下时 Dock 变暗（`.artifacts/ydesk/menu-bar-sandbox/mb2-behind3.png`）。
- **更清透**：模糊 σ 1.2 dip、饱和度 1.15、提亮 2%、顶部高光 0.05、阴影 0.12。
- **开始时缩小而非消失**：开始/搜索与 Dock 重叠时整个 Dock 以合成变换缩到 70% 并贴近底边（4 dip），关闭后恢复；鼠标坐标与透底采样随变换换算。
- **全屏两种模式**：Dock 右键 → “When an App Is Full Screen” → Hide the Dock（默认）/ Keep the Dock, Smaller，保存在 `settings.ini [dock] fullscreen=hide|shrink`；独占全屏游戏始终隐藏。
- **顶部菜单栏支持**：任务栏在顶部时 Dock 仍占用底边 AppBar，并不再显示快速设置/通知磁贴（它们在菜单栏里）。

顶部菜单栏沙盒原型（便携 Windhawk + 用户已编译的 Taskbar/Start Menu/Notification Center Styler DLL + 从官方源码编译的 Taskbar on top 1.3，源码 sha256 CA124DD3…83B2；Explorer 符号钩子需要联网，故菜单栏沙盒开网络）：任务栏移到顶部、透明、只剩托盘（输入法、网络、音量、电池、时钟）；开始菜单从顶部居中弹出（LiquidGlass2 主题），Dock 同时缩小；Win+A 快速设置在右上（LiquidGlass）；Win+X 从顶部弹出（浅色 Win32 菜单，跟随 Windows 浅/深色模式）；**Win+N 通知中心与日历仍在右下**（Taskbar on top 在此版本未移动它们）。截图 `.artifacts/ydesk/menu-bar-sandbox/`。
- 生产应用脚本：`scripts/Native/Set-MenuBar.ps1`（需先在 Windhawk 里点 Install 安装 Taskbar on top，由 Windhawk 自己编译加载——此前直接注册到注册表的 local@ mod 在生产中未生效；脚本 -Apply 提权：Taskbar on top=Top 并启用、Styler 菜单栏配置、Start/NC Styler 切到 LiquidGlass、关闭自动隐藏，全部写入 `%LOCALAPPDATA%\YDesk\menu-bar.json`；-Restore 还原；`Set-CleanDesktop.ps1 -Restore` 会先还原菜单栏）。已 dry-run，正确提示 taskbar-on-top 未安装。待用户批准。
- 构建脚本 `Build-NativeDockMod.ps1` 新增 `-Source/-OutDir`，可编译第三方官方 mod 供沙盒使用；`New-YDeskSandbox.ps1 -MenuBar` 搭建菜单栏沙盒。

### 18.5 顶部菜单栏已在生产机应用（2026-11-02 23:18，用户批准并亲自在 Windhawk 安装 Taskbar on top）

- 用户在 Windhawk 中安装 “Taskbar on top for Windows 11” 1.3（`taskbar-on-top_1.3_584687.dll`，启用，默认 Top）；随后一次 UAC 运行 `Set-MenuBar.ps1 -Apply`（transcript `%LOCALAPPDATA%\YDesk\menu-bar-apply.log`，日志 `%LOCALAPPDATA%\YDesk\menu-bar.json`）。
- 只读核实：Shell_TrayWnd [0,0–2560,72]（顶部）、自动隐藏关闭、工作区 [0,72–2560,1453]（顶部菜单栏 + 底部 Dock AppBar）；Start Menu Styler 主题 LiquidGlass2、Notification Center Styler 主题 LiquidGlass、Taskbar Styler 15 项菜单栏配置。截图 `.artifacts/ydesk/menubar-top.png`（透明菜单栏，只剩托盘：隐藏图标、输入法 中/拼、网络、音量、电池、时钟）、`menubar-dock.png`（Dock 已去掉快速设置/通知磁贴）。
- 未在真实桌面上用合成按键验证 Win、Win+A、Win+N、Win+X（沙盒结果见 18.4：Win+N 通知中心/日历在本 Windows 版本仍在右下）。
- 还原：开始菜单 → YDesk → “Restore Windows taskbar and desktop”（先还原菜单栏再还原干净桌面）；仅撤销菜单栏：`scripts/Native/Set-MenuBar.ps1 -Restore`；Taskbar on top 由用户在 Windhawk 中安装，可在 Windhawk 中禁用/卸载。

### 18.6 菜单栏只做状态栏、Dock 行为规则、圆角、Launchpad 翻页（2026-11-03 00:41，安装版 sha256 C140ECC4…276E）

用户反馈：顶部变成了第二个任务栏；要像 macOS 一样左侧放 ⊞ 菜单（含右键任务栏的 Task Manager / Taskbar settings）和 File Explorer，右侧托盘/控制中心/时间缩小整齐，高度减到 macOS 菜单栏；Win、Win+X 等快捷界面全部回到下方 Dock；所有界面统一液态玻璃且圆角与 Dock 一致，最大化窗口也要同样圆角；最大化应用默认缩小 Dock、Launchpad 打开时缩小（保留），截屏/录屏与全屏视频、按 Win 时都不要缩小；Launchpad 要 macOS 式左右翻页、滚轮翻页，图标锯齿太重；透底延迟太高，要实时。

已实现（真实桌面只读截图验证 + 沙盒合成输入验证）：
- **Dock 规则**（`dock.h` StageFor/UpdateStage，前台窗口事件 + 位置变化事件 + 60 ms 轮询）：截屏/录屏层（全屏、置顶）与 Windows Start/Search 等外壳界面 → 不变；无边框全屏应用/视频、独占全屏游戏、演示模式 → 隐藏；最大化或贴到 Dock 的窗口、Launchpad 打开 → 缩小。右键 Dock → “When an App Is Maximized” 可选 Shrink（默认）/ Keep（`settings.ini [dock] maximized`）。底部 AppBar 只预留缩小后 Dock 的高度，最大化窗口直接到 Dock 上方。沙盒连续 5 次最大化/还原、置顶覆盖层、Launchpad 开关的状态全部正确。
- **实时透底**：壁纸 30 fps、Dock 下窗口 60 fps；窗口移动/出现/层级变化事件即时更新；同一帧内多次重绘合并为一次；只捕获与屏幕上实际玻璃区域（含缩小状态）重叠的窗口；壁纸合成表面只在 Launchpad/圆角需要时复制。空闲 CPU 1.15% 单核（之前 10 fps 时 0.16%；未合并/范围过大时 6%）。
- **最大化窗口圆角**（`corners.h`）：工作区四角各一个点击穿透小窗，用实时壁纸画出 Dock 同半径（26 dip）圆角之外的部分；仅在有最大化窗口时显示，全屏/Launchpad 时隐藏。
- **Launchpad 翻页**（`launchpad.h`）：分区内容按页排列（跨页时重复分区标题），滚轮一格/方向键/拖动/点页点翻页，横向滑动动画；图标改为从 256 px 源高质量缩小，边缘平滑。
- **菜单栏左侧**（`menu_bar.h`）：任务栏在顶部时在其左端叠加 ⊞ 菜单（About This PC、Settings、Taskbar Settings、Task Manager、Lock、Sleep、Restart、Shut Down、Sign Out，重启/关机/注销先确认）与 File Explorer；文字颜色跟随系统浅/深色。
- **挂起问题**：沙盒中出现过一次 UI 线程无响应（最大化 Explorer 后）。原因判断为窗口捕获在动画中被反复开关、捕获回调持有已释放对象的裸指针；已改为按 id 查找 + 离开 3 秒内保留捕获，并加入看门狗（UI 线程 3 秒不响应即在日志记录当时的跨进程调用）。修复后沙盒反复测试未再出现。

沙盒已验证、待生产应用（需用户在 Windhawk 安装 “Taskbar height and icon size” 与 “Taskbar Clock Customization”，然后一次 UAC 运行 `Set-MenuBar.ps1 -Apply`，脚本已支持在已有日志上再次应用，并记录新涉及项的原值）：
- Taskbar on top 的 `ExcludeCustom=StartMenuExperienceHost.exe|SearchHost.exe` → **Start/Search 回到底部、从 Dock 上方居中弹出**，Dock 不缩小（沙盒截图确认）。
- 菜单栏高度 30（macOS 式细条），时钟单行 “Tue Nov 3   12:33 AM”（无网络内容；Styler 隐藏空的日期行并垂直居中）。

仍未完成：Win+X 仍从顶部弹出（它是 Explorer 自己的菜单，跟随任务栏位置）；Win+V、Win+Space 位置与主题未处理；Start/快速设置/通知中心用 LiquidGlass 主题但圆角尚未与 Dock 统一；YDesk 自己的菜单仍是深色 Win32 菜单，不是液态玻璃。

### 18.7 菜单栏第二次应用、生产环境挂起与自动恢复（2026-11-03 00:52–00:58，安装版 sha256 D1FFFA3B…0096D）

- 用户两次表示已安装 “Taskbar height and icon size” 与 “Taskbar Clock Customization”，但 `HKLM\SOFTWARE\Windhawk\Engine\Mods` 与 `C:\ProgramData\Windhawk\ModsSource` 均无这两个 Mod，Windhawk 也没有在编译（只有 `-tray-only` 进程）。因此 00:52 以一次 UAC 应用了不依赖它们的部分（日志 `%LOCALAPPDATA%\YDesk\menu-bar-apply.log`，原日志 journal 保留，新增 `onTopExcludeCustom` 原值 = 无）。
- `Set-MenuBar.ps1` / `y-menu-bar.json`：控件样式可标 `"needs": "<mod>"`；两条单行时钟样式（隐藏 DateInnerTextBlock、垂直居中）只在 Clock Mod 安装时写入，否则原生时钟的日期会被隐藏。
- 验证（只读）：`taskbar-on-top` 的 `ExcludeCustom=StartMenuExperienceHost.exe|SearchHost.exe` 生效——该 Mod 的 DLL 已从正在运行的 StartMenuExperienceHost / SearchHost 中卸载（仍在 explorer 中）；Styler 只剩 5 条托盘样式；Start/通知中心主题 LiquidGlass2 / LiquidGlass。截图：顶部栏左侧 ⊞ + File Explorer、右侧托盘与两行时钟（高度仍 72 px，因缺 height Mod）；底部 Dock 透出 Chrome、最大化窗口圆角正常；工作区 `0,72 – 2560×1437`（底部为缩小后 Dock 预留）。按 Win 键 Start 是否从底部弹出尚待用户在真机确认（不在真机做合成输入）。
- **生产挂起**：00:45:32 起 YDesk UI 线程无响应，看门狗记录 “behind windows: finding windows” 持续 240 s 以上，00:49–00:50 进程消失（无 WER 崩溃/挂起事件，推断被任务管理器结束）。此时任务栏已不显示应用按钮，用户实际上没有 Dock。原因（推断，未能复现）：窗口事件钩子直接在回调里调用 `BehindWindows::Update`，而开始/关闭 WGC 捕获时线程会处理消息，导致 Update 重入、第二次调用修改捕获列表，使外层清理循环的迭代器失效；另外用 `GetWindow(GW_HWNDNEXT)` 实时遍历 z 序在窗口重排时可能无限循环（MSDN 明示）。
- 修复：事件钩子与轮询只投递一次 `kBehindMessage`，由消息循环调用 Update；Update 有重入保护；z 序改为 `EnumWindows` 快照；关闭捕获单独标记 “closing a window capture” 且不会抛出。
- **自动恢复**：看门狗在 UI 线程约 30 s 不响应时启动新的 `ydesk.exe --after <pid> --restarts n`（等待旧进程结束后再取单实例锁），并结束卡住的进程；同一链最多 3 次。真机验证：外部挂起 UI 线程（SuspendThread，产品内无测试代码）后 30 s 新实例响应、旧实例已结束，日志 “restarting YDesk (restart 1 of 3)”。

仍待：两个 Windhawk Mod 实际安装后再运行一次 `Set-MenuBar.ps1 -Apply`（细菜单栏 + 单行时钟）；18.6 列出的玻璃统一、Win+X、Win+V/Win+Space。

### 18.8 Dock 只要有最大化窗口就保持缩小（2026-11-03 01:05，安装版 sha256 5EE68DBA…9F23）

用户反馈：Dock 乱动——前台换成未最大化的窗口时 Dock 变回原大，即使后面仍有最大化窗口；要求只要有一个应用最大化就一直保持缩小。并称“所有更新都没有生效”。

- 核实：顶部栏仍在（`Shell_TrayWnd` 0,0–2560,72，ABM edge=top，工作区 y=72 起），用户截图只截了任务栏以下的区域。两个 Windhawk Mod 仍未安装，所以仍是 72 px、两行时钟。
- 新规则（`dock.h` StageFor/IsShellSurface，`window_order.h` AnyMaximized）：Dock 所在屏幕上任何最大化窗口（含在其他窗口后面；不含最小化、其他虚拟桌面、工具窗口、穿透层、YDesk 自身），或贴到 Dock 的可调整大小窗口（左右分屏）→ 缩小；Start/Search/通知/快速设置、Alt+Tab/任务视图、托盘溢出、菜单（Win+X 等）、任务栏、截屏/录屏置顶层、YDesk 自己的窗口在前台 → 保持当前状态不变（从全屏隐藏状态则恢复）；无边框全屏应用/视频 → 隐藏；Launchpad → 缩小。圆角也用同一个 AnyMaximized。
- 其余 z 序实时遍历（Dock 的 TaskbarAbove、菜单栏的 Follow）都改为 `IsAbove`（EnumWindows 快照）。
- 验证：沙盒合成输入 + trace——最大化 Explorer → 1；另一普通 Explorer 到前台 → 仍 1（旧逻辑为 0）；Win → 仍 1；Esc；最小化最大化窗口 → 0；截图对比确认缩小/原大。真机：最大化 Chrome 时 Dock 为缩小状态（截图），CPU 0.78% 单核（20 s），响应正常。真机未做“普通窗口在前、最大化在后”的合成输入测试。
- Start 是否从底部弹出：Start/Search 关闭时没有窗口可读，只能由用户按 Win 确认。

未完成 / 未验证：托盘与顶部菜单栏（方案见 `PLANS/NATIVE_MENU_BAR_CHANGE_2026-11-02.md`，需用户批准：安装 Windhawk `taskbar-on-top` 1.3，Styler 改为只留托盘的玻璃菜单栏，Start/通知中心 Styler 换 LiquidGlass 主题，可选深色模式）；在真实桌面上的拖动/右键/开始让位未由我操作验证（只在沙盒验证）；Win+V 面板无可用 Styler；Apps 分类是名称推断，可能有误分。
