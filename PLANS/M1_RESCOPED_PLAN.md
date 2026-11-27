# M1 重规划：先交付完整、可交互的桌面体验

> 2026-11-20 的 Windhawk 退出范围以 [YDesk 退出 Windhawk 迁移](WINDHAWK_EXIT_2026-11-20.md) 为准。该决定将原先的可选 Windhawk 路线改为独立实现与逐项退役。

> 2026-11-06 更新：以下为保留的 11-01 历史计划，其“尚未实现”和原先 C#/WinUI 首选不代表当前状态。新的产品方向、现有原生 C++ 实现与分阶段工作包以 [统一产品方案](YDESK_UNIFIED_PRODUCT_PLAN_2026-11-06.md)、[最新范围决定](../SCOPE_DECISION_2026-11-06.md) 和 [CURRENT_STATE](../CURRENT_STATE.md) 为准。

日期：2026-11-01（America/Los_Angeles）  
依据：[用户范围决定](../SCOPE_DECISION_2026-11-01.md)、[本轮提示](../CODEX_DESKTOP_M1_REPLAN_PROMPT.txt)。  
状态：**规划已完成；原型实现、构建、运行、安装及生产试用均未开始。** 本文提出唯一首选路线和有界备选实验，不构成系统操作授权。M0 七份研究文档保持历史原文。

## 1. 本轮裁决与新旧变化

**推荐路线 A：原创 C# / WinUI 3 DesktopHost，包含常驻浮动 Dock、按需创建的 Launchpad 和小型管理器；Catalog 与 Windows 适配逻辑分离；选装独立 WidgetHost；PowerToys 为可选适配模块；未来由一个签名安装入口编排各模块。Windhawk 不列为依赖，也不列为 M1 必须完成的实现。**

理由是本项目首先需要掌握桌面布局、All Apps 收纳、组件和视觉迭代。Windhawk 能帮助保留原生任务栏语义，却不能替代这些产品能力，且会把第一轮验证牵引到 Explorer 内部结构和现有 Mod 的协调。它值得保留为单独的原生任务栏模式，暂不值得让所有用户为此承担依赖和更新成本。该判断是基于已读资料的工程建议，**不是已经做过 A/B 跑分的结论**。

| 事项 | 旧 M0 推荐 / 旧 M1 计划 | 新 M1 计划 |
|---|---|---|
| 第一眼看到什么 | 普通固定 All Apps 入口、应用网格 | 浮动透明 Dock、All Apps 网格、可选时钟/音乐卡片构成一个桌面画面 |
| Dock 主路线 | 最小 Windhawk 原生增强优先，自绘仅备用 | 自绘 Dock 优先，Windhawk 为后续可选原生模式 |
| 顺序 | 索引和基线通过后再做动效 | 小规模受控数据先打通布局、悬停、点击与退出，同轮接入真实目录 |
| All Apps 入口 | 用户固定任务栏是前置步骤 | 自有 Dock 自带入口；普通启动入口作为恢复路径，固定任务栏不是前置步骤 |
| Widgets | 全部延后 M2 | M1 首次视觉评审就展示真实时钟和明确标记的音乐预览；M1 内尝试公开媒体会话 |
| 图标隐藏 | M2 才考虑 | 继续保留到 M2；M1 先证明应用与桌面物品都有可靠访问入口 |
| 主题 | 占位 token，后续调参 | 首轮确定尺寸、颜色、字体、动效和降级规则，见设计系统 |
| 常驻成本 | Launcher 可空闲退出 | Dock 启用时 DesktopHost 常驻；关闭 Launchpad 释放视图，但不能宣称零后台 |
| PowerToys | 主要放在后期效率阶段 | M1 定义管理器入口与能力契约，M2 接入选定功能，缺失依赖不自动安装 |
| 安装 | 原 M5 再做 | M1 定义模块/所有权/恢复契约，M2 验证便携包边界，M3 做统一安装器 |
| 全局外观 | Explorer/Chrome/Start 等后续计划 | 全部冻结，既不实施，也不成为 M1/M2 阻断项 |
| 退出门 | 完整 28 项覆盖后整合 | 核心闭环、安全和基本桌面共存必须过；完整兼容矩阵分 M2/M4，不让次要功能拖死首版 |

本文覆盖旧计划和 M0 ADR-002、004、010、012、014 的**阶段顺序与默认路线**；保留文件安全、公开 API 优先、来源追踪、三方恢复等约束。旧结论没有被悄悄改写，旧计划仍见 [M0 M1 快照](../RESEARCH/M1_POC_PLAN.md)。

## 2. 两条架构的实质比较

以下 F 表示公开接口事实，H 表示 M0 历史读取，P 表示本次建议，U 表示待运行验证。

| 维度 | A：原创 Dock＋Launchpad＋Widgets | B：原生任务栏适配＋原创 Launchpad/Widgets | 判断 |
|---|---|---|---|
| 运行机制 | 自己的顶层 HWND / XAML 内容，Explorer 外进程 | 自有 UI 外进程；任务栏视觉部分在 Explorer 内修改 | A 是桌面应用，不是 Windows 内部 Shell 框架（F） |
| 视觉与布局 | Dock 尺寸、All Apps 按钮、分组、卡片可统一设计 | 受任务栏 XAML、尺寸、现有按钮布局制约 | 产品方向更适合 A（P） |
| 覆盖/工作区 | 要自己处理层级、最大化、边缘触发、Win+D | 更接近原任务栏，但 Mod 仍可能改坏工作区/命中 | A 的首要风险，必须早验（U） |
| 原任务栏共存 | 第一轮保留；Dock 放在工作区内，不重叠；存在双入口视觉代价 | 只改一条原任务栏，较少重复，但须停用冲突的增强 | B 对“只要一条原生任务栏”有优势（H/P） |
| 点击与切换 | Catalog 启动＋运行窗口映射；多窗口用自有列表；不保证所有应用分组等价 | 可沿用 Windows 点击、分组、预览、Jump List，但动画后命中仍要回归 | A 首版要明确受支持的应用集合（U） |
| 托盘/通知 | 原系统托盘保持可达，不复制其按钮/弹出层 | 保留原托盘，改布局可能挤压或遮挡 | 两者都不能承诺通过普通 SDK 重建全部托盘语义 |
| 全屏/游戏 | 收起自己的窗口和动画；不向游戏加载代码 | 原生任务栏退场有基础，Mod 可破坏自动隐藏 | A 故障影响边界更小；都需真机场景（P/U） |
| 启动/进程 | Core 一进程；启用 Widgets 再一进程；管理器首版复用 Core | 除自有宿主外还依赖 Windhawk 与 Explorer 内适配 | 不凭进程数量判断性能；测总增量（P） |
| Windows 更新 | 主要依赖公开窗口/激活接口；Shell 身份差异仍需兼容 | 还依赖 Explorer 私有符号、布局、其他 Mod 版本 | A 维护边界较小；不是免测试（P） |
| 崩溃/退出 | 关闭自有进程即可撤掉默认 UI；原任务栏/桌面仍在 | 适配异常可能波及 Explorer；恢复需验证旧配置和原布局 | 默认 A 的恢复成本较低（P） |
| 第三方冲突 | 不改任务栏样式，但视觉区域/快捷键仍可能冲突 | 本机 M0 读到 Taskbar Styler、Background Helper 等，存在同一能力多所有者 | B 不能在当前桌面直接叠加（H） |
| 安装与许可 | 第一方代码/资产＋核准 SDK 依赖 | 另有 Windhawk、Mod 来源/许可/安装与兼容记录 | IPC 不能自动免除第三方许可责任 |

**B 的启用条件**：A 经一次有界改进仍无法满足用户明确要求的原生多窗口/预览语义，或用户把“只保留一条增强原任务栏”置于自由布局之前，才提出隔离 B 原型。届时只使用同一 Catalog/Launchpad 契约，单独授权测试 Mod；B 作为主 Dock 时关闭 A 的 Dock 窗口，Core 仍可提供 Launchpad/管理器。未知 build 或冲突未解时，B 不加载，保留 Windows 原样。

**本次不编写 B、不开启 Mac Island、不关现有 Mod。** M1 对 B 允许交付“接口/源码证据＋未运行说明”，不把生产注入设为 A 退出的条件。若未来需要完整实时对照，单列 B 实验及成本，不能用纸面比较宣称已验证兼容。

## 3. 第一版应当具体长什么样

### 3.1 桌面与 Dock

画面主体是用户现有壁纸。Dock 是底部居中的小块浮动玻璃，不是一条横贯全屏的黑条；系统任务栏仍保留原样。首版默认主屏一个 Dock，放在该屏工作区底边向上 16 DIP 的位置；工作区包含了系统任务栏避让，**绝不把坐标硬编码为屏幕高度减某个常数**。

```text
┌──────────────────── 用户现有桌面/壁纸 ────────────────────┐
│ 原有图标仍在原位置                          ┌────────────┐ │
│                                           │  10:24     │ │
│                                           │  周日      │ │
│                                           └────────────┘ │
│                                           ┌────────────┐ │
│                                           │ 封面  曲名 │ │
│                                           │  ‹  ▶  ›   │ │
│                                           └────────────┘ │
│          ┌─────────────────────────────────┐              │
│          │ 全应用 │ 收藏应用 · 运行应用 │ ⋯ │              │
│          └─────────────────────────────────┘              │
├────────── 系统任务栏/通知托盘保持可访问 ────────────────────┤
└───────────────────────────────────────────────────────────┘
```

首次启动只固定“全应用”和菜单入口；受控演示配置可带 4–6 个明确标识的示例收藏。接入真实索引后由用户收藏，不替用户扫描并固定所有程序。运行应用区有上限和溢出列表，不把 Dock 拉长到覆盖屏幕。悬停放大、运行指示点、应用名提示、收藏/运行分区从首次演示就出现。

菜单最少包含：显示全应用、显示/隐藏组件、外观与语言、退出。正常退出停止 Core 及它启动的 WidgetHost；没有隐藏系统任务栏和桌面图标需要补救。另有普通可执行入口能重新打开管理器，恢复不依赖 Dock 本身。

### 3.2 All Apps / Launchpad

用户点击 Dock 的“全应用”后，在同一屏出现居中玻璃面板。默认目标 960×640 DIP，宽高分别不超过可用工作区的 88% / 80%；小屏用紧凑网格和内部滚动，关键控件不得离屏。不是全桌面透明遮罩，也不改壁纸。

```text
┌────────────────────────────────────────────────┐
│ 全应用 / All Apps              [搜索应用……]  × │
│ [全部] [收藏] [文件夹] [桌面物品]               │
│                                                │
│   图标      图标      图标      图标      图标  │
│   名称      名称      名称      名称      名称  │
│                                                │
│   图标      文件夹    图标      图标      图标  │
│   名称      4 个应用  名称      名称      名称  │
│                                                │
│  目录状态/错误提示                 添加应用  ⚙ │
└────────────────────────────────────────────────┘
```

采用 5–8 列响应式网格，正常尺寸图标 48 DIP、单元约 104×100 DIP，支持两行名称与完整名称提示。首版有中文/英文搜索、收藏、一个层级的逻辑文件夹及排序；右键菜单/按钮完成添加收藏和移动分组，复杂拖放到 M2。空结果、索引中、无权限、失效入口都有明确状态；不把未扫描到的应用判为不存在。

“桌面物品”是单独类型：首版至少能打开用户桌面和公共桌面的原位置，并在已授权真实目录试验中显示可访问条目；不把文档变成 App、不迁移文件。完整云占位/重定向覆盖和隐藏桌面模式留到 M2。M1 界面显示“桌面图标保持原样”，不放一个实际尚不能恢复的隐藏开关。

### 3.3 可选组件和小型管理器

- 首次视觉演示可以手动开启两张卡片：真实本地时钟（分钟更新，默认无秒动画），音乐预览（原创色块封面、明确“预览数据”标签）。没有播放器时仍可评审布局，不启动播放器来凑验收。
- M1 后半段尝试公开 GSMTC：正确显示实际可用会话、标题、封面与能力控制；找不到会话显示“暂无媒体”，无封面用原创占位，无时长不编造进度。预览与真实模式不能混写或混淆。
- WidgetHost 只有至少一个组件启用时才运行；组件可拖动、关闭，坐标以显示器身份＋相对工作区保存，热拔插夹回可见范围。完整多屏自由布局放 M2。
- 管理器是一张按需窗口，首版只有“外观 / 组件 / 效率 / 关于与退出”。外观含深浅色、系统/实色材质、减少动画、中英；效率页 M1 只呈现能力契约或明确标识的演示状态，M2 才真实启停/调用。
- 用户界面不展示 HWND、Hook、IPC 等术语；模块缺失显示“未安装”“需要设置”“暂不可用”，技术详情放可展开诊断。

精确 token、字体、尺寸、组件状态和动效规格见 [DESIGN_SYSTEM.md](../DESIGN_SYSTEM.md)。这里给出的排布是原创第一轮提案，不是复制 GlassBoard 截图或素材。

## 4. 最小用户旅程与真实语义

| 旅程 | 首版交互 | 成功标准 / 失败处理 |
|---|---|---|
| J1 看见并打开 | 手动启动原型 → Dock 出现 → 点击全应用 | Dock/面板可见、可点、输入框取得用户触发的焦点；不是静态截图 |
| J2 查找并启动 | 输入中英文 → 选择 Win32 或包应用 → 打开目标 | 保留启动参数/工作目录/身份；Shell 接受请求后收起；失败留在面板说明 |
| J3 切换窗口 | 点击运行指示的应用 → 单窗口激活，多个窗口列出名称供选择 | 只对当前桌面可验证目标操作；失效 HWND 重新确认，不误开另一应用 |
| J4 收纳 | 收藏、建立逻辑文件夹、排序 → 退出重开 | 自有布局持久化；原快捷方式和文件路径/内容不变 |
| J5 组件 | 开启时钟/音乐 → 拖到安全区域 → 关闭 | 不自动启动播放器，不遮全屏；关闭所有组件后宿主退出 |
| J6 退出与恢复 | 菜单退出或原型崩溃 → 继续使用 Windows → 重新启动 | 原任务栏与桌面入口仍在；无透明挡板、幽灵窗口、自动拉起循环 |

Dock 点击语义首版限定：无已识别窗口则启动；一个已识别窗口则恢复/激活；多窗口显示文本列表；已前台的窗口不再次最小化（避免自制任务栏逻辑扩张），提供“新开窗口”明确操作。未识别运行状态显示未知/普通启动入口，不显示虚假的“未运行”。完整 Jump List、原生缩略图、托盘代理、文件拖入目标应用均不属于 M1。

Launchpad 的 Esc 先退出文件夹/清空搜索，再次 Esc 关闭；关闭按钮始终一步退出。点击面板外或失焦收起时不吞掉用户原本的目标点击；通过失焦通知处理，不创建覆盖全屏的点击拦截层。Win+D、锁屏和切换到受保护全屏时关闭面板，不主动重新夺回输入。用户点击后的激活也可能被系统拒绝，记录并提供再次选择，不发送 Alt、不调整系统前台超时。[S06]

## 5. 自绘窗口的技术边界与第一轮试验

### 5.1 窗口、层级和全屏

公开 AppWindow 能控制非激活显示、系统切换器可见性及工具窗口呈现，但**没有“变成原生桌面层”的承诺**。[S01–S03] 初始策略如下：

| 表面 | 默认策略 | 已知代价与降级 |
|---|---|---|
| Dock | 无标题栏工具窗口，初次 Show 不激活，不常设全局 Topmost；只占自身紧凑矩形 | 普通应用可盖住它；用户从普通入口/经冲突检测的自有快捷键唤出；快捷键未注册成功时明确显示 |
| Launchpad | 用户调用后激活，可输入；关闭后释放视图和焦点 | 不把 WS_EX_NOACTIVATE 用于搜索输入框；不靠 Topmost 解决 IME 问题 |
| Widgets | 小工具窗口，常态不争焦点；拖动/控件操作由用户触发 | Win+D 后可能被隐藏；需要用户再次显示，不能假装已经可靠锚定桌面 |
| Manager | 普通可访问窗口，提供返回/退出入口 | 它可以出现在任务切换器；隐藏 Dock 不使设置失联 |

Dock 在一般窗口遮挡时不反复前置。目标屏幕最大化/全屏时优先隐藏自己的 Dock/Widgets；初版不实施隐形全屏热区或与原任务栏竞争的底边自动唤出。需要从工作中随时访问时，由用户明确调用的快捷键/普通入口打开 Launchpad；快捷键值可配置、默认不抢占 Win 键保留组合。

全屏检测组合采用前台窗口边界/显示器范围、可见和 cloaked 状态、进程外事件通知、锁屏状态；通知抑制 API 仅是补充信号，不能单独用作逐显示器全屏检测，它不会为每次全屏进出发送通知。[S07–S09] 不能把 Wallpaper Engine 的壁纸窗口当作全屏游戏，也不能仅凭进程名豁免所有该进程窗口。初期不确定时收起自有 UI，允许手动再次调用；隐藏后停止动画和不必要轮询。受保护桌面不显示。

M1 不注册占用工作区的 AppBar。官方 AppBar 可协商边缘空间、处理全屏通知，代价是保留一条矩形工作区及处理自动隐藏冲突；浮动外观不等于不占空间。M2 若“在应用中长期可达”成为硬需求，可对照 AppBar 和用户自行设置的系统任务栏自动隐藏，但不能暗中改变任务栏。[S05]

### 5.2 输入、放大与材质

首个技术样片必须同时包含：固定尺寸玻璃背板、3 个可点击图标、一个悬停放大、All Apps 弹出搜索、时钟卡片。尺寸与可点区域一起验证，不能先做视频效果再补交互。

透明像素不自动等于跨进程点击穿透；HTTRANSPARENT 文档的转发范围是同一线程，不能当作“穿过窗口点到桌面”的通用实现。[S10] 优先让 HWND 边界紧贴真实面板，将 hover 动效约束在预留槽位内。圆角外透明部分若仍拦截底层点击，需要检验窗口区域/合成方案及其材质代价；解决前使用可见且可预期的紧凑边界，不留下大块隐形挡板。不可通过给整个 Dock 设置点击穿透而失去按钮。

Glass 模式优先验证 Desktop Acrylic。WinUI 普通 AcrylicBrush 只模糊应用内部；Mica 是壁纸取色的不透明材质，不能替代“真实透出后方”的验收。[S11] 系统 Acrylic 面向短时表面；把小面积常驻 Dock/卡片做成 Acrylic 是本产品需要验证的取舍，不能从官方可调用推出长驻视觉/功耗已合格。

公开 SystemBackdropConfiguration 的 IsInputActive 是**材质状态输入**，不是获得系统键盘焦点。可以研究失焦时的材质表现，但不得将“设了材质 active”写成窗口前台成功，也不得为了透明反复激活 Dock 或绕过高对比度/关闭透明设置。[S12] 需要明确记录：实际激活/失焦、系统透明开关、材质 Active/Fallback/HighContrast、真实壁纸是否透出。失焦实色 fallback 可保证可用，但如果目标硬件上 Dock 始终不能达到用户所需玻璃效果，**视觉核心尚未通过**，必须触发备选或明确调整目标，不能宣告透明 Dock 完成。

### 5.3 运行窗口识别与 Catalog

Catalog 和 WindowTracker 是不同领域：前者发现可启动条目，后者观察现有窗口。EnumWindows 并不是“所有 UWP/所有运行应用”的完整目录。[S07] WindowTracker 过滤自身/工具/不可见或已隐藏窗口；优先可靠的包身份/AUMID与启动身份映射，进程路径只能辅助，不能把一个 exe 的所有 Profile 都强行合并。

M1 的运行切换承诺只覆盖 gold set 中已验证的 Win32 与包应用；不能识别的窗口保留原生任务栏访问。仅使用公开 IVirtualDesktopManager 检查当前虚拟桌面，不调用私有接口把窗口固定到所有桌面、不自动切换用户工作区。[S09] HWND 必须搭配进程身份/生命周期复核，不能持久保存为稳定 AppId。

发现源沿用 M0：当前用户/公共 Start Menu Known Folders、Shell 应用条目和可启动包身份；便携程序显式添加；桌面物品另行分类。索引后台构建，可取消、超时、增量更新，图标缓存有界。Shell 扩展解析可能阻塞，涉及不可信/慢路径时使用短命工作进程边界；不在 UI 线程等待 COM、文件或网络，也不启动所有应用来验证目录。失败保留条目和原因，不自动删除。

## 6. WinUI 3、WPF 与更底层方案

| 候选 | 本项目优势 | 需要承担的工作 | 采用方式 |
|---|---|---|---|
| C# + WinUI 3 + 少量公开 Win32 互操作 | Windows-only；标准材质、XAML、输入/可访问性/资源系统；新 UI 风格直接 | 非激活窗口、透明边界、Win+D、包/运行时部署和内存仍需实测 | **首选**，同一 UI 栈做 Dock/Launchpad/管理器及独立 Widgets |
| C# + 当前受支持 .NET WPF + Win32 | 工具窗口、成熟数据绑定/控件与非矩形窗口路径；业务库可复用 | 自己连接现代 backdrop、DPI和主题；AllowsTransparency 不等于毛玻璃，不能假定 layered 路径与 DWM 任意组合 | **唯一首轮备选**，只做小型对照，不直接移植 net48 GlassBoard |
| C++/Win32/Composition | 窗口和渲染控制最细，可能降低局部开销 | UIA、IME、列表、文本和主题成本高，团队维护门槛高 | 局部互操作或最终性能瓶颈专项，不从第一天重写全部 UI |
| WebView2 / Electron | Web 布局和动画熟悉 | 浏览器宿主/桥接、透明与输入边界、资源和安装依赖额外增加 | 当前不选，不因视觉演示方便引入第二渲染系统 |

WPF 官方的 AllowsTransparency 要求 WindowStyle=None，提供的是窗口透明能力；这既不能证明 Acrylic，也不能依据 Windows XP 旧资料断言现代 WPF 一定软件渲染。性能按当前 .NET/OS/GPU样片测。[S13]

**选型检查点 R1（约 1–2 工程日预算，非期限保证）**：上述小样片测试真实失焦玻璃、hover 命中、中文输入、重复开合、任务栏/Alt+Tab、普通窗口共存。若 WinUI 出现可复现的框架特有关键阻碍，先限定一次修正，再用相同 token 与样本制作 WPF 小样对照（额外约 1–2 日）。业务层不重写，不并行造两个完整产品；根据可重复证据选择一个。若两者都只在 Win+D 永久锚定上失败，问题是层级目标，不是再换 UI 框架能保证解决，应回到产品取舍。

工具链在获准实施后锁定：SDK/runtime/package 精确版本、目标架构、依赖锁和构建记录。2026-11-01 官方下载页 Stable 表列 2.6.4 / 2026-10-27，页标题仍为 Windows App SDK 2.0；以实际包身份及 release notes 复核，不能仅抄页面标题当 NuGet 版本。[S14] 不在本轮安装或验证构建工具。首验 Windows 11 x64 26200 系列；M0 机器 26200.9711 是历史采样，不是本次运行认证。其他 Windows build、ARM64、RDP/HDR 后续记录支持状态。

## 7. 逻辑模块、进程与 IPC

```mermaid
flowchart LR
    User[用户点击或主动调用] --> Core[DesktopHost: Dock / Launchpad / 小型管理器]
    Core --> Catalog[Catalog 与用户布局]
    Core --> Platform[Windows 激活 / 窗口观察]
    Core --> Theme[主题与中英资源]
    Core <-->|版本化受限 IPC| Widgets[可选 WidgetHost]
    Widgets --> Media[公开 GSMTC / 本地时钟]
    Widgets --> Theme
    Core --> PT[可选 PowerToys Adapter]
    Install[按需 Installer / Recovery] --> Manifest[模块清单 / 所有权日志]
    Manifest --> Core
    Manifest --> Widgets
    Manifest --> PT
    Native[未来可选 Windhawk 模式] -.替代自绘 Dock 展示.-> Core
```

M1 默认 **一个常驻 Core**，Launchpad 和管理器按需创建窗口/释放内容；不用独立索引服务。启用组件才有第二个常驻 WidgetHost。同进程是首轮降低冷启动/焦点/IPC成本的选择，逻辑边界仍可测试；若 Shell 解析确需隔离，只增加短命 helper。所有组件关闭时不启动 WidgetHost；没有外部持久状态修改时不启动恢复守护。后续拆分 Launchpad 进程必须用故障/资源收益说明理由。

计划目录（本轮仅描述，没有创建产品目录或源码）：

```text
src/
  DesktopHost/           # Dock、Launchpad、小型管理器的组合根和窗口
  Core.Contracts/        # AppEntry、WindowRef、能力/错误/IPC版本
  Core.Catalog/          # 发现、去重、搜索、图标缓存
  Core.Layout/           # 收藏、文件夹、排序；不操作源文件
  Platform.Windows/     # 公共 Win32/WinRT 互操作、窗口/媒体适配
  Presentation/          # ViewModel与交互状态；不内嵌主题数值
  Widgets.Host/          # 一个可选宿主、clock/music两个内置组件
  Adapters.PowerToys/    # 版本能力探测/官方入口，不嵌入第三方UI
  Orchestration/        # 模块计划、所有权、事务；首轮仅最小自有状态
ui/
  layouts/              # 结构布局/尺寸引用
  themes/               # semantic tokens、dark/light/solid
  assets/               # 原创资源、来源清单
  strings/zh-CN/        # 独立字符串资源
  strings/en-US/
packaging/              # M2 payload清单、M3安装器及签名清单
adapters/windhawk/      # 后续可选；M1不建有效注入实现
tests/                  # 关键业务、窗口验收、故障/安装测试
```

配置分为 Catalog cache（可重建）、Layout/Profile（用户数据）、Capabilities（版本/探测时间/结果）、ModuleState、RecoveryJournal。使用 schemaVersion、原子写入与上一份有效配置；损坏后只回退自有配置，不覆盖外部设置。存储位置实施时按便携/安装模式固定，诊断与个人布局不提交 Git。原型可在指定运行目录保存自己的数据，但不写生产应用目录。

IPC 从首版定义协议 v1：当前用户＋登录 session 限制的本地命名管道，校验连接者和消息边界，不开放网络端口；大小初限 64 KiB、调用超时与 requestId 去重。允许 ToggleLaunchpad、ShowManager、SetWidgetVisibility、GetCapabilities、QuitOwnedHosts；Launch 请求传已验证 EntryId，禁止接收任意 shell 命令/任意下载地址。图标/封面不塞入命令 JSON；通过有界自有缓存引用传递。窗口进程不能同步等待慢 IPC。UI 进程普通权限；未来提权 helper 只接固定安装动作，不能成为通用管理员执行代理。

WidgetHost 与 Core 互相识别会话，Core 正常退出发关闭请求，失联后有宽限期自行退出；若将来支持独立运行组件，作为显式模式而非误留后台。Core 崩溃不无限重启它。日志不采集搜索词、窗口标题、曲目和桌面路径正文；测试需要时用合成数据，诊断导出单独预览。

## 8. 从第一天定义多模块安装与恢复

### 8.1 产品边界与安装选项

| 逻辑安装模块 | 包含内容 | 生命周期/依赖 | 卸载规则 |
|---|---|---|---|
| Core（必需） | Dock、Launchpad、Catalog、主题与管理器 | 第一方包；普通用户；Dock 开启时常驻 | 关闭自有窗口，撤销自己的入口/启动登记；布局可导出/选择保留 |
| Widgets（可选） | 时钟、公开媒体卡片 | 依赖兼容 Core.Contracts；未启用不运行 | 独立移除宿主与自有资源，不动播放器 |
| Productivity（可选） | 我们的 PowerToys 适配/菜单 | PowerToys 本体是独立第三方依赖 | 删除自己的适配；保留原装 PowerToys及个人配置 |
| Native Taskbar Adapter（高级可选） | 后续经过验证的任务栏模式 | Windhawk独立依赖；与自绘Dock展示互斥 | 依所有权撤销我们的配置；不删除共享 Windhawk/其他Mod |
| Installer / Recovery | 模块选择、验证、事务、恢复入口 | 按需，不作为日常常驻服务 | 恢复不依赖 Dock；剩余冲突清楚列出 |

用户预设：**Core/Lite**、**Core + Widgets**、**Complete（+ Productivity）**。Complete 不表示启用所有 PowerToys 模块，也不包含默认 Windhawk 注入。依赖模块可单独升级；移除 Core 前提示依赖组件一起关闭/移除，不能留下不能启动的宿主。

### 8.2 Manifest 契约（定义，不是本轮实现）

从 M1 记录字段语义：moduleId、version、schemaVersion、payloadHash、architecture、minimum/tested OS、requires/conflicts、capabilities、ownedPaths/ownedSettings、configMigration、source/license/NOTICE、publisher/signaturePolicy、installScope、requiredPrivilege、detectionRule、healthCheck、uninstallAction、rollbackAction。外部依赖另记录官方来源/固定版本/下载大小/期望签名主体/核准 hash，保留 installedBefore 与 introducedByUs，不能用“装在同一目录”推导所有权。

状态区分 NotInstalled、Installed、Enabled、Running、Unsupported、Unknown、Failed、RebootRequired、NeedsAttention；“检测到路径”不等于可用，“禁用”不等于卸载。状态由探测结果和事务记录共同确定，恢复工具不盲信上次退出码。

### 8.3 安装器选择与阶段路线

**推荐产品形态：一个签名 EXE 安装入口，优先当前用户范围，编排独立的第一方模块和官方第三方安装程序。** 它是界面/事务入口，不是把所有功能塞进一个进程。M1 只写契约，M2 做便携、自包含 payload 验证，M3 再落具体安装器工具和包格式。

| 路线 | 可取之处 | 限制 | 本项目位置 |
|---|---|---|---|
| 便携目录 / 自包含 payload | 适合隔离原型，退出可见，不要求用户先装开发 SDK | 启动项/更新/卸载登记要另做；体积和运行库完整性仍需验 | M1/M2 首选候选 |
| 第一方 MSIX | 包身份、注册和自身生命周期更规范 | 不能自动回滚第三方设置，外部依赖/多种安装范围仍需编排 | M2 只在身份/API需要时作对照，M3可作为子包 |
| 签名 EXE bootstrapper＋子包 | 一个普通用户入口，适配现有依赖和不同安装器 | 必须自己管理日志、校验、取消、提权与补偿；不能以静默命令冒充事务 | M3 推荐集合包架构 |
| WinGet 脚本作为全部安装器 | 有包管理能力，适合高级用户 | 不覆盖我们跨模块的所有权/设置/恢复要求 | 可作为官方依赖获取的可选渠道，不是产品主安装体验 |

Windows App SDK 自包含与 .NET 自包含是两项不同设置；不能只携带应用 exe 就宣称无依赖。还要核验原生运行库、架构、包身份和所用 API。第一方宿主是否需要包身份，尤其真实 GSMTC 访问，需在干净测试账户验证；若必要，在测试目标显式注册包，不暗中注册生产环境。[S15–S16]

具体 installer 引擎在 M2 末做有界比较：许可证/构建可复现性、per-user 支持、包签名、模块选择、退出码/重启处理、取消恢复、离线包。现阶段不指定未经核对的 WiX/Inno 等版本、收费条件或命令行参数；架构不绑定该选择。普通用户安装最终不要求开发 SDK、源码构建、手改注册表或预装 Windhawk。

### 8.4 PowerToys 的统一入口与保留原配置

先探测安装范围/架构/版本/官方能力，允许“未找到”和“无法确认”分开。已有兼容版本默认复用，旧版不自动升级；不兼容时说明所需能力并给用户选择保留 Core、打开原设置或以后升级。

管理器按能力展示：FancyZones 布局/编辑入口、Color Picker 已配置快捷键、Peek 使用入口、PowerRename 原上下文操作；Command Palette 是可选命令入口，不能再默认开第二个 Dock。OCR 明确选择后再接入；LightSwitch 等全局外观动作不因其属于 PowerToys 而绕过本项目冻结范围。没有经过验证的 CLI/入口时打开原设置和说明，**不假造 API，不对前台窗口盲发快捷键**。

官方 Settings CLI 当前可读模块状态、修改启用标志；它不是所有设置的统一 API，启停修改要求先退出 PowerToys，且组策略值不能改。M2 的每次此类动作应在预览中说明退出影响，经用户主动应用后执行和复核，不热写共享 JSON。[S17]

未安装时提供明确未勾选的“从官方来源安装 PowerToys”选项，展示版本、大小、许可、范围、权限和额外依赖；只取官方 Release/Store 等经过核对的渠道。固定下载资产，核对受信签名、版本/架构和核准 hash（hash来自我们的签名清单/核验流程，不假定上游每次发布独立校验文件）；禁止可替换的 latest 链接执行任意新版本。执行前重新确认实际安装计划，完成后再探测。[S18]

PowerToys 安装器可能继续获取 WebView2 等依赖；预览需包含这类联网/共享组件成本，不能把我们的下载成功当成整个依赖安装成功。需要重启、用户取消和部分安装各有终态。任何共享依赖，即使由我们首次引入，卸载时默认保留；只有独立选择且确认依赖关系才提出删除。

### 8.5 可恢复事务

流程为 Preflight → 用户选择模块 → Plan/权限预览 → Snapshot → Apply → Verify → Commit；失败按完成步骤逆序补偿。文件下载失败不碰现有版本，签名不符不执行；先写日志再做动作，重跑能够检测已完成步骤。第一方升级先暂存与验证，保持上一有效版本到新版本健康检查结束，schema 迁移有副本和失败回退。

外部设置按 before/applied/current 三方比较，只在 current 仍等于 applied 时自动恢复 before；否则保留用户新值并报告冲突。恢复包括原值是否存在、类型、版本与所有权。用户预先安装的软件不列为自动卸载对象；不整份导回旧注册表，不为恢复而自动重启生产 Explorer。

“完整卸载”指撤回我们仍拥有的变化，清除第一方程序/自有启动登记，保留用户文件及后续修改，列明无法自动处理项；不宣称把整机恢复到历史快照。M3 要真实测中断/拒绝 UAC/断网/磁盘满/升级失败/外部配置后改，而不是只测安装成功。

## 9. 分阶段实施与合理退出门槛

**本轮到此仍是文档。** 下轮用户明确允许实现后，可先写项目内代码；启动产品窗口、注册包、安装构建工具、全屏/Explorer故障试验分别遵循获准的测试范围。优先隔离 VM/测试机，真机玻璃/Wallpaper Engine 专项需指定目标。现有 SDK 可用性未在本轮重测，不假设可以构建。

| 迭代 | 首要交付 | 依赖与预估工作量 | 退出条件 |
|---|---|---|---|
| R1 桌面视觉交互样片 | Dock＋All Apps＋时钟＋音乐预览，少量受控条目；深蓝/实色/中英；点击悬停和退出 | 工具链/测试目标明确；约1–2工程日，必要时追加WPF小样1–2日 | J1、关闭/不挡系统通过，用户能看见完整方向；记录玻璃真假和框架选择 |
| R2 真实应用闭环 | Catalog、收藏/文件夹、真实启动、运行状态/多窗口选择；公开媒体试验 | 复用R1表面；约3–5工程日 | J2–J5基本路径，类型化启动/IME/错误有据；模拟与真实数据明确区分 |
| R3 可交接原型 | 单实例、基础共存、资源初测、故障退出；运行/退出说明、模块契约 | 约2–3工程日 | 下表阻断项通过；限制和未知逐项记录；用户一次集中视觉评审 |

约6–10工程日为规划量级，不是交付承诺；不含工具/设备等待和重大返工。不会为了达时间目标用普通列表替代 Dock，也不因暂缺播放器或某个动画细节阻止评审。R1 先展示审美方向，R2/R3 再形成可称为 M1 的完整原型；R1 截图不等于 M1 完成。

**硬阻断**：误启动/误激活、写错用户文件、不可退出、持续抢焦点、覆盖关键系统交互或全屏且无法退场、数据丢失、崩溃循环、来源不明复制。发生时修正或停止该路径，不能只降低视觉要求掩盖。

**首版允许但必须披露**：没有原生缩略图/Jump List、只覆盖已验证运行窗口集合、主屏为主、Widget 在 Win+D 后需重新显示、某播放器不提供媒体信息、RDP实色、次要动效不够细腻。若这些限制与用户的核心使用方式冲突，列为产品决策，不默认接受。

**玻璃核心门**：受支持的目标硬件至少一次看到并验证 Dock 后方内容真实变化、边界命中正确且可读。仅 VM/实色时只能交付“交互原型待真机视觉验收”，不能写成“透明桌面完成”。用户审美不通过时整理具体反馈做下一轮，禁止自动截图打分反复循环。

## 10. M1 验收步骤与证据

每次使用固定 RunId、程序/OS版本、DPI/显示器和壁纸状态。只测明确获准的目标；切换系统辅助功能、终止测试进程、Explorer 故障注入均不是当前规划轮的动作。

| ID | 操作 | M1 通过标准 | 级别/证据 |
|---|---|---|---|
| N01 | 手动启动，连续20次打开/关闭 All Apps | 同session单Core；真实Dock和面板可点，无全屏隐形挡板 | 阻断；进程/窗口及操作记录 |
| N02 | 图标中心、边缘、放大中点击；DPI100/150% | 命中正确目标，提示不截断；不存在可见放大却点到邻项 | 阻断；坐标/动作表 |
| N03 | 输入中文IME、英文、无结果，Esc/点击外部 | 合成输入不误提交；失焦关闭不吞底层动作，不再抢焦点 | 阻断；键盘与前台状态 |
| N04 | gold set至少12条：Win32、包、同名不同参数、便携、坏链 | 预期条目/启动身份可解释；坏链拒绝可见；真实正常程序各类至少一次启动 | 阻断；期待/实际表；不启动所有索引项 |
| N05 | 单窗口/同app两窗口/关闭窗口/管理员目标 | 已验证集合能正确选择和激活；拒绝/未知有降级，不能误激活 | 阻断；真实窗口观察；不提升整个Core权限 |
| N06 | 收藏/分组/排序/重开 | 布局持久；受控目录的路径/文件内容不变；只删除逻辑引用 | 阻断；自有配置与测试文件前后对照 |
| N07 | Win+D、Alt+Tab、最大化、全屏视频、锁屏 | 无持续遮挡/抢焦点，原任务栏/托盘仍可用；显示限制记录 | 阻断；操作表；游戏全面覆盖到M2 |
| N08 | 双屏混合DPI、断开副屏（目标具备时） | 不离屏、不误点击、可退回主屏；无设备标Not tested | 冒烟；完整矩阵到M2/M4 |
| N09 | Clock、预览音乐、真实媒体可用/无会话 | 清楚区分数据；真控件只发受支持动作；停用后无Widget后台 | 阻断基本生命周期；播放器覆盖到M2 |
| N10 | 正常退出、受控终止Core/Widget、再次打开 | 系统原样可用、无重启循环、配置可恢复、不遗留挡板 | 阻断；故障与恢复记录 |
| N11 | zh-CN/en-US、键盘、Narrator、200%文字、实色/减少动画 | 关键入口有名称/可达，不因NOACTIVATE损害键盘路径 | 核心阻断；次要排版列问题单 |
| N12 | 空闲/打开/搜索/100次开合 | 有真实资源与趋势数据，无持续空闲高频动画或无界泄漏 | 指标见下；初测不等于长期稳定 |
| N13 | 检查产品与资源来源、运行环境差异 | 不复制参考实现；未改生产软件/桌面文件/外观设置；证据可追溯 | 阻断；来源表与差异核对 |
| N14 | 用户评审桌面、Launchpad、音乐布局、动效 | 用户给出通过/具体反馈/暂缓；非代理审美评分 | 产品门；真机/VM证据明确区分 |

进程外 WinEvent 通知虽然 API 名称带 Hook，使用 OUTOFCONTEXT 时回调不映射到目标进程；若实现使用这一方式，应在测试清单注明，不能和 Windhawk 注入混称，也不能在本轮提前注册。[S08]

资源初始**目标**（P，非实测）：Core 空闲工作集 ≤180 MiB；打开Launchpad时 Core ≤250 MiB；Core＋单媒体/时钟宿主合计工作集 ≤350 MiB；同时记录 private bytes，框架共享页不能简单相加当真实独占内存。空闲全机归一化新增CPU目标≤0.5%；GPU逐engine/DWM差分约1个百分点作为预警，不能相加伪造总值。暖打开P95≤250ms、Core进程冷启动到可点击≤1.5s、2000条合成目录搜索P95≤100ms；60Hz交互帧以16.7ms预算看掉帧和长帧，不能用平均FPS掩盖卡顿。

先做固定壁纸/前台状态的 A/B/A，每段至少5分钟、开合/搜索至少30次，资源采样与录屏分开；发现偏离再用10分钟或更长复验。记录测量工具自身开销、逻辑核数、GPU引擎和冷启动定义。原 M0 “按需 Launcher 150MiB”预算不再适合直接作为新常驻产品硬门；新目标需按实际同机基线校正并保留解释。一次超目标先定位，严重持续占用/增长不交付，轻微偏离可带问题单评审，不暗中改数字。

## 11. M2 / M3 与当前风险

**M2：把首版变成能日常使用的桌面组合。** 完善应用身份/目录与桌面物品、逻辑拖排、Widget位置/媒体能力、Win+D/多屏/游戏/Wallpaper Engine共存、性能。隐藏图标只在完整访问与恢复路径验证后由用户主动选择；需要外部状态恢复的模式单列事务和必要的租约/恢复入口，不能靠主进程 finally 保证强杀恢复。主题切换只作用于自有表面。接入 PowerToys 已验证官方入口。做便携 payload 和更新/schema演练，确认最终包身份与安装器引擎。

**M3：集合包安装原型。** 在干净环境验证三种预设、已有/缺失/不兼容PowerToys、标准用户/不同安装范围、网络和权限失败、模块单独卸载、版本迁移、用户后改配置、失败回滚；固定官方来源和签名策略。Native Adapter 仍可缺席，不能使 Core 安装失败。M4 才进入完整支持矩阵、公开发布与长期更新声明。

| 风险 | 早期信号 | 对策/退路 | 所属阶段 |
|---|---|---|---|
| 双入口视觉违和 | 用户觉得Dock与保留任务栏重复 | 如实演示；选择桌面优先模式，后续讨论原生模式/用户自行自动隐藏 | M1产品取舍 |
| 失焦玻璃退化 | Dock不操作时变实色 | 公开材质试验、记录状态；比较WPF小样，或承认核心视觉未达 | R1 |
| 输入边界不一致 | 放大错点、透明区域挡桌面 | 固定背板/预留槽位、缩小HWND、跨进程命中验收 | R1 |
| Win+D/层级不可保证 | 卡片消失或重新显示抢焦点 | 普通入口恢复、不自动反抢；永久桌面锚定另列决策 | R1/M2 |
| 应用分组误判 | 同exe不同身份合并、窗口消失 | 类型化身份、运行集合覆盖表、原生任务栏退路 | R2 |
| 资源偏高 | 静止仍高频刷新、多宿主大缓存 | 事件更新、释放视图、有界图标/封面、小面积材质 | R1–M2 |
| SDK/媒体包身份不满足 | 干净环境失败、GSMTC拒绝访问 | 明确依赖与包模式，缺失按能力降级，不改权限硬闯 | R2/M2 |
| Windhawk/其他Dock竞争 | 同区域多个主Dock或同能力多个Mod | 自绘/原生互斥；只在未来隔离实验验证，无默认部署 | 可选B |
| 第三方升级改变接口 | CLI缺失/状态schema未知 | 能力探测、Unknown、打开原设置；不强制降级共享软件 | M2/M3 |
| 所有权误判导致误卸载 | 把已装软件当新依赖清理 | installedBefore＋三方比较＋保留共享依赖 | M3 |
| 参考实现污染 | 把可见源码当自由素材 | 独立规格/API实现，记录来源；严格clean-room需隔离实现上下文 | 所有阶段 |

## 12. 新决策记录与需用户决定的取舍

| 编号 | 本次推荐/约束 | 状态与复查条件 |
|---|---|---|
| M1-RD01 | A作为首选，B为独立可选增强 | 推荐；若A核心语义无法接受再开B实验 |
| M1-RD02 | 首版必须出现自绘Dock＋Launchpad＋早期卡片 | 用户范围；普通列表不能替代 |
| M1-RD03 | 一个Core进程、可选一个WidgetHost；UI按需创建 | 推荐；以资源和故障证据决定进一步拆分 |
| M1-RD04 | 保留原任务栏，默认不占AppBar工作区、不隐藏桌面 | 推荐且符合当前边界；双入口取舍需用户评审 |
| M1-RD05 | WinUI首选，WPF有界小样备选 | 推荐；选择门在最早窗口/材质验证 |
| M1-RD06 | 模块和恢复契约前置，M3做签名集合安装入口 | 推荐；具体安装器工具M2末定 |
| M1-RD07 | 原创代码/资源；全局外观冻结；用户人工视觉验收 | 用户约束，不由框架便利性覆盖 |

下一阶段只有以下实质选择需要用户决定，不影响本轮文档完成：

1. **原任务栏与独立 Dock 的取舍**：建议接受 M1 保留任务栏、Dock 在工作时可退场。若必须始终只有一条常可达的 Dock 且完整保留原生预览/托盘，应提前把 B 作为单独实验；不承诺 A 无成本达到任务栏替代。
2. **Widget 的桌面层级**：建议接受首版不保证 Win+D 后自动重新出现；若必须永久像壁纸组件一样存在，需增加有风险且可隔离的层级研究，不能暗中挂 WorkerW。
3. **下一轮执行范围**：是否开始编写原型，以及哪一个测试目标允许构建/运行、是否允许缺失SDK安装或包注册。计划批准不自动等于生产环境部署批准。
4. **视觉及发布策略**：先评审深蓝样片的透明/放大程度；开源许可证可到发布准备时定，当前继续零移植，不为规划添加最终 LICENSE。

无需重新询问是否冻结浏览器/系统外观、是否强制Windhawk、是否先做完整桌面；这些已有用户决定。

## 13. 证据索引、检索范围与本轮变更

本轮重新读取用户范围/提示、Brain、任务书、产品/架构/路线图/设计/启动/来源文档，以及 M0 完整主报告、旧 M1、决策日志。M0 的机器与第三方源码读取继续标 H，本次没有重跑生产产品、读取浏览器Profile或重新做逆向。使用本地 frontend-design 规格指导布局/token；ui-skills CLI 未在 PATH 找到，按禁止安装约束未安装，改用已有本地技能。规划不是运行或视觉验收证据。

Context7 本次先 library 后两次 docs，共三条请求，使用已有 ctx7 0.8.2 缓存和已有 node，不执行可能下载工具的 npx @latest。命令意图为：

```text
library "Windows App SDK" "WinUI 3 AppWindow OverlappedPresenter non activating floating dock popup tool window z order taskbar switchers"
docs /websites/learn_microsoft_en-us_windows_windows-app-sdk_api_winrt "AppWindow Show(Boolean activateWindow) IsShownInSwitchers OverlappedPresenter CreateForToolWindow IsAlwaysOnTop non activating desktop floating window limitations"
docs /websites/learn_microsoft_en-us_windows_windows-app-sdk_api_winrt "DesktopAcrylicController non activated window SystemBackdropConfiguration IsInputActive system transparency high contrast fallback"
```

实际 CLI：`D:\AI\Cache\NPM\_npx\994969d313f873a5\node_modules\ctx7\dist\index.js`；node：`D:\Program Files\nodejs\node.exe`。三次均成功，随后核对以下官方原文；查询不含用户文件或配置。SDK下载表与API页面版本展示不完全同粒度，故实施仍需锁包并实际编译。

| 来源 | 当前核对URL / 证据范围 |
|---|---|
| S01 | [AppWindow.Show](https://learn.microsoft.com/en-us/windows/windows-app-sdk/api/winrt/microsoft.ui.windowing.appwindow.show)：可选择非激活显示，非永久不激活保证 |
| S02 | [CreateForToolWindow](https://learn.microsoft.com/en-us/windows/windows-app-sdk/api/winrt/microsoft.ui.windowing.overlappedpresenter.createfortoolwindow)：浮动工具窗初始参数；默认非Topmost，边框等仍需配置 |
| S03 | [IsShownInSwitchers](https://learn.microsoft.com/en-us/windows/windows-app-sdk/api/winrt/microsoft.ui.windowing.appwindow.isshowninswitchers)：Alt+Tab/任务栏呈现，不保证桌面层 |
| S04 | [Extended Window Styles](https://learn.microsoft.com/en-us/windows/win32/winmsg/extended-window-styles)：NOACTIVATE 对键盘/辅助技术的影响；不能把此标志到处加 |
| S05 | [AppBar](https://learn.microsoft.com/en-us/windows/win32/shell/application-desktop-toolbars)：工作区协商、自动隐藏竞争与全屏通知 |
| S06 | [SetForegroundWindow](https://learn.microsoft.com/en-us/windows/win32/api/winuser/nf-winuser-setforegroundwindow)：前台权限和拒绝条件 |
| S07 | [EnumWindows](https://learn.microsoft.com/en-us/windows/win32/api/winuser/nf-winuser-enumwindows)：顶层桌面应用窗口枚举范围 |
| S08 | [SetWinEventHook](https://learn.microsoft.com/en-us/windows/win32/api/winuser/nf-winuser-setwineventhook)：OUTOFCONTEXT 回调不映射入目标进程 |
| S09 | [IVirtualDesktopManager](https://learn.microsoft.com/en-us/windows/win32/api/shobjidl_core/nn-shobjidl_core-ivirtualdesktopmanager)、[SHQueryUserNotificationState](https://learn.microsoft.com/en-us/windows/win32/api/shellapi/nf-shellapi-shqueryusernotificationstate)：当前桌面/不自动切换、通知抑制不是完备全屏事件 |
| S10 | [WM_NCHITTEST](https://learn.microsoft.com/en-us/windows/win32/inputdev/wm-nchittest)：HTTRANSPARENT 的同线程范围 |
| S11 | [系统Backdrop](https://learn.microsoft.com/en-us/windows/apps/develop/ui/system-backdrops)：Mica/ Desktop Acrylic 与使用范围；M0索引补充材质指南 |
| S12 | [SystemBackdropConfiguration](https://learn.microsoft.com/en-us/windows/windows-app-sdk/api/winrt/microsoft.ui.composition.systembackdrops.systembackdropconfiguration)、[BackdropState](https://learn.microsoft.com/en-us/windows/windows-app-sdk/api/winrt/microsoft.ui.composition.systembackdrops.systembackdropstate)：Context7返回的官方材质状态契约 |
| S13 | [WPF AllowsTransparency](https://learn.microsoft.com/en-us/dotnet/api/system.windows.window.allowstransparency)、[WPF 渲染](https://learn.microsoft.com/en-us/dotnet/desktop/wpf/graphics-multimedia/wpf-graphics-rendering-overview)：透明/渲染，不作为现代硬件跑分 |
| S14 | [SDK 下载](https://learn.microsoft.com/en-us/windows/apps/windows-app-sdk/downloads)：当前Stable表记录，不替代包锁和运行验证 |
| S15 | [自包含部署](https://learn.microsoft.com/en-us/windows/apps/package-and-deploy/self-contained-deploy/deploy-self-contained-apps)：App SDK 与 .NET 自包含分别处理 |
| S16 | [未打包且依赖框架的部署](https://learn.microsoft.com/en-us/windows/apps/windows-app-sdk/deploy-unpackaged-apps)：运行库/初始化；不能把所有部署模式混为一谈 |
| S17 | [PowerToys General / Settings CLI](https://learn.microsoft.com/en-us/windows/powertoys/general#settings-cli)：状态范围、退出后启停、组策略；本轮未运行CLI |
| S18 | [PowerToys 安装](https://learn.microsoft.com/en-us/windows/powertoys/install)：官方渠道、安装范围、WebView2等依赖 |
| H01 | [M0来源索引](../RESEARCH/SOURCES_INDEX.md)、[M0主报告](../RESEARCH/CODEX_M0_RESEARCH_2026-11-01.md)：参考项目commit/本机版本、GPL/无统一许可边界、GSMTC与Catalog来源；本轮未重测这些产品 |

Git 起点实际为 main、无HEAD提交、无remote、22个未跟踪文件。`git rev-parse --verify HEAD` 返回无可解析版本符合未提交状态；空的 `git diff` 不能证明没有变化。本轮文件变化用开始/结束 SHA-256 和实际新增清单核对，不执行 git add/commit/push。

本轮产物：新增本文；更新 DESIGN_SYSTEM.md 的可实施布局/token，PROJECT_BRAIN.md 的恢复入口与结论，ROADMAP.md 的重规划完成状态，README.md 的入口。开始/结束SHA-256核对确认：4个既有文档变更、1个新文档，另18个既有文件不变，无文件缺失。全部RESEARCH七文件保持相同，校验值如下。文档相对链接、围栏配对和替换字符检查通过。最终Git仍为main、无提交、无remote、23个未跟踪文件；普通git diff/stat为空不代表这些未跟踪文档没有变化。

| 保留的M0文件 | 本轮前后相同的SHA-256 |
|---|---|
| CODEX_M0_RESEARCH_2026-11-01.md | D008C68C6C89B7946B6B83599058AAE299A8020F219AFDFB5A49500AEE448DA1 |
| DECISION_LOG.md | 0F8A106E8E395BAE14D0AB8A2991768985026382AEA7E28F911A5CB539FDBD5B |
| FEASIBILITY_MATRIX.md | DF14BA05AA31D4A7B5D8F1F79CD8FDB66F53D24F972C928AAE9BAD7418D930F2 |
| M1_POC_PLAN.md | A0AE124667980F9D0D6D21B139548EF8E808423C2C96EE4C0EBA9A760EF1234D |
| READ_ONLY_AUDIT.md | FB5371C83132560258E3A113208068D147E416B63AEA996123F785DA1E8185B5 |
| RISK_REGISTER.md | 51DE7496C889685FA1720DB80F337F6B16A9F34F9357FD1415BE5042C906BF21 |
| SOURCES_INDEX.md | 61903541419590264944E989F1122A1E8B29050948D37A5C615A0EF8EF1C1A05 |

没有产品源码、安装包、系统配置、第三方仓库或桌面内容改动。本轮未做构建、产品运行、性能测试或人工视觉验收。
