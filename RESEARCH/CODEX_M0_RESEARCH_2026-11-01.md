# M0：全面技术研究与架构可行性评估

研究日期：2026-11-01（America/Los_Angeles）  
执行入口：本项目 Codex Desktop 会话。状态：**研究交付完成，等待用户评审；没有进入实现或部署。**

## 1. 技术裁决

建议采用**以原生 Windows 为基础的分层混合架构**：独立原创的按需 Launchpad 是产品核心；任务栏只承担固定入口、运行窗口和有限动效；玻璃组件在独立、可退出的宿主中运行；统一主题通过各目标自己的适配器表达；安装与恢复采用独立事务管理。原生任务栏改造成完整 Dock 属于需要通过隔离测试的增强模式，不能成为启动台可用的先决条件。

最值得先验证的不是又一套透明桌面，而是：**现有任务栏固定 All Apps → 单击 → 搜索/文件夹 → 启动真实应用 → 正确退出及交还焦点**。这个基线不依赖新 Hook，可以先暴露索引、应用身份和焦点问题。之后再将同一入口用于自研的原生 Dock 适配层，验证 magnification、邻项位移和托盘兼容。

核心建议：

1. 自研 Host 首选 **C#＋WinUI 3＋Windows App SDK 稳定版本**；WPF 是有明确退路的备选。首轮稳定 SDK 候选为官方页面当前列出的 2.6.4，不在本轮安装，也不把文档可用性当作本机编译通过。C++ 仅用于必要的任务栏适配边界。[官方版本证据](https://learn.microsoft.com/en-us/windows/apps/windows-app-sdk/downloads)
2. **保留原生任务栏窗口管理语义**，不重做托盘、通知中心、缩略图和 Jump List；不默认启用顶部 Island。需要模糊的瞬态 Launchpad 用 Desktop Acrylic；持久设置页和退化模式用 Mica/实色。
3. **Explorer 分区域可实现玻璃效果，Chrome/Edge 不承诺整窗透明**。浏览器优先主题色、边框与原生外观，网页正文保持可读；网页 CSS 不是桌面背景模糊接口。
4. PowerToys 优先官方 CLI、现有交互入口和 Command Palette 扩展；其新 Dock/Grid 能力纳入对照，避免重复开发效率功能，但不能据此声称它已经完整替代原生任务栏。
5. 每个系统适配器按 **OS build＋UBR＋目标二进制版本＋Mod 版本** 启用。新版本未知时停用对应增强，独立 Launchpad 仍可使用。
6. GlassBoard/GlassDesk/Mac Island 仅作机制与交互参考；不移植它们的源码、图标、Shader 或主题配置。本轮读取了源码，不能据此声称已完成严格人员隔离的 clean-room 开发。

配套文件：[可行性矩阵](FEASIBILITY_MATRIX.md)、[风险清单](RISK_REGISTER.md)、[M1 计划](M1_POC_PLAN.md)、[架构决策日志](DECISION_LOG.md)、[证据索引](SOURCES_INDEX.md)、[只读与文件变更核对](READ_ONLY_AUDIT.md)。

## 2. 研究范围、证据等级与真实基线

### 2.1 本轮实际完成什么

完整阅读根目录 12 份任务/设计/启动文档和 `.gitignore`；核验 Git；只读检查 Desktop-Glass-Lab 四份历史记录、三个源码仓库及 Mac Island 试验源文件。查阅 Microsoft Learn、Chrome 官方文档、Chromium、Windhawk、PowerToys 官方源码和许可。没有运行第三方产品、启动预览、构建产品、安装 SDK、进行 Hook 或性能压测。原对话两张截图不在当前会话附件中，本轮只读取历史文字描述，**没有声称重新目视验收截图**。

证据分为：**F**＝本轮直接读取/官方源码事实；**H**＝历史记录，未重现；**I**＝由事实得出的推断；**P**＝建议与验收目标；**U**＝尚待实验。F 不等于目标机器的运行验证。

### 2.2 Git 与版本

| 项目 | 本轮只读结果 | 含义 |
|---|---|---|
| 本项目 | `main`，无提交、无 remote，初始 13 个未跟踪文件 | 没有产品代码；普通 `git diff` 不展示未跟踪文件 |
| Windows | CurrentBuild=26200、UBR=9711、DisplayVersion=25H2 | 按 26200.9711 设计首轮测试；ProductName 字符串仍显示 Windows 10 Pro，不能用它覆盖 build 证据 |
| Windhawk | 文件版本 1.7.3；发现运行进程 | 不能从进程存在推导每个 Hook 已加载 |
| Mac Island | 注册版本 2.1.0，Disabled=1 | 当前未启用配置状态；未动态验证其效果 |
| 任务栏 | Taskbar Styler 1.10、Background Helper 1.2 均 Disabled=0 | 新 Dock 不能直接叠加 |
| 系统 Styler | Start 1.7、Notification 1.8 均配置启用 | 需要保留现有自定义值 |
| PowerToys | 安装记录及文件版本 0.102.3001.0，路径 `D:\AI\Apps\PowerToys` | 安装与启用配置存在；检查时未发现 PowerToys/CmdPal 进程，不自动启动 |
| 浏览器 | Chrome 156.0.8078.80；Edge 156.0.4314.50 | 文件版本，未读取用户 Profile 内容或改变设置 |
| Wallpaper Engine | 发现 wallpaper32 进程 | 共存测试对象，未修改其配置 |
| 桌面 | 当前 HideIcons=0 | 图标隐藏开关未启用；未枚举个人文件内容 |
| .NET 工具链 | 找到 dotnet.exe；标准 SDK 目录未列出 SDK，未发现 PATH 上的 cl/msbuild | 不声称能编译；M1 需确认独立测试环境的 SDK/构建工具 |

本地参考仓库均无工作区修改：GlassBoard `5141a59a8d6f9f2c9bd24dc684f040ccfb481287`；GlassDesk 1.4 `b1eb58c2d7205fca57e192e45d363872ced55624`；GlassDesk Plus `5e8ab97c09494699e0c6fda2a570dbfe87d7524c`。没有 fetch/pull，不能把本地远端跟踪信息当作远端最新状态。

### 2.3 文档检索方法

按项目 Context7 要求先执行 `library`，再分别查询材质和部署，共三次请求。为遵守不安装工具、不在其他目录写文件的边界，直接调用已缓存的 ctx7 0.8.2 CLI；没有执行可能下载更新的 `npx @latest`。查询成功，具体命令见证据索引。随后读取官方原文交叉核对。

检索发现官方材质概览与 Mica 专页对 Battery Saver 的描述不完全一致，Context7 也可能包含旧版片段。产品不能依赖“一定保持透明”的推断：以锁定 SDK 的能力检测、实色 fallback 和真实省电/RDP 测试为准。

## 3. 参考产品的价值与不可照搬部分

| 参考 | 已核对机制/交互 | 可提炼的独立需求 | 不采用的耦合与风险 |
|---|---|---|---|
| GlassBoard | WPF，当前 csproj 为 net48；Dock 的应用面板入口、独立窗口、桌面显隐状态；GSMTC bridge 另有 NPSM 补充 | 单一 All Apps 入口、搜索与文件夹、可关闭玻璃音乐组件 | 不复制全控制中心、HideTaskbar、私有媒体补丁、源码及资源 |
| GlassDesk 1.4 | WPF/.NET 10，多模块源码；全屏检测排除桌面窗口 | UI/核心/平台层分离；记录全屏判定理由 | 不因模块化就认为资源低；新增部分有非商用限制 |
| GlassDesk Plus | enhanced README 描述 .NET startup hook 和按控件名/文案适配 | 说明外部 UI 适配必须有版本条件 | 不采用用户级 DOTNET_STARTUP_HOOKS；文案/控件结构变化会失效；README 不等于运行证据 |
| Mac Island 2.1 | 本地源码明确 Dock 在 explorer.exe，Island 在 windhawk.exe；明示不与任务栏重样式/自动隐藏类 Mod 叠加 | 复用原生任务栏、适度悬停放大、邻项响应 | 不默认顶部 Island、媒体/通知数据库/网络功能；不把 GPL 源码移入自研库 |

GlassBoard README 仍写 0.9.20.0、自动分组等内容，历史记录已指出源码演进与文档滞后。报告使用实际 csproj、代码位置和 commit，不以 README 宣传作稳定性结论。历史 31–47 MiB 短时工作集及 Dock 出现记录仅是 H 级点测；自启动卡死、真实点击、Win+D、多屏和复原均不能由 `Responding=true` 证明。

证据：[L02–L08](SOURCES_INDEX.md)。

## 4. Dock：四种架构及选择理由

### A. 原生任务栏＋普通固定 All Apps（M1 基线）

保留现有运行窗口、预览、分组、托盘、Win+D 和系统热键。原创 Launcher Entry 作为普通应用入口被用户固定；点击启动/唤醒唯一 Launchpad。成本主要在应用身份、单实例、激活和 UI，不先碰任务栏内部布局。外观仍是当前任务栏，不能把此基线宣传为完整 macOS Dock。

固定任务栏有明确用户同意要求，官方禁止从安装器直接调用 pin API。当前文档还说明某些旧系统有 LAF 限制，26200.7705/26100.7705 起逐步移除；本机较新 build 仅是具备条件的线索，仍需能力检查。M1 可先由用户手动固定，不使用 Taskband 数据库修改或过时 Shell verb。[任务栏固定官方契约](https://learn.microsoft.com/en-us/windows/apps/develop/windows-integration/pin-to-taskbar)

### B. 最小 Windhawk 原生 Dock 适配（最终首选，待验证）

只调整任务栏背景、有限几何和动效，尽可能沿用 Windows 的按钮与命中测试。All Apps 仍是 A 的普通应用入口；不要第一天往私有 XAML 树塞自定义系统按钮。复杂索引、媒体、文件和 IPC 业务不进入 explorer.exe。

动效要求同时处理可视大小和点击区域；只给图标加 RenderTransform 可能让画面与命中区域分离。必须覆盖任务栏溢出、多屏、125%/150% DPI、hover preview、右键、拖放、自动隐藏和触摸。动画停止时不保留高频定时器。原生任务栏没有公开的“macOS Dock 放大 API”，所以这一路仍是版本敏感适配，非受支持的系统扩展点。

**单一所有者原则**：背景、布局/按钮几何、自动隐藏、点击行为、XAML diagnostics 各有能力所有者。一个 Mod 退出不代表回滚已成功，需要验证原布局与旧配置。现有 Button Click / Empty-space Clicks / Volume Control 不能一概判冲突，但必须分别做行为组合测试；Background Helper 与新材质适配属于高重叠。

### C. 独立 Dock/AppBar 覆盖窗口（备用）

窗口形状、模糊和动效最自由，崩溃可与 Explorer 隔离；但需要重做运行窗口识别、AUMID 分组、激活、托盘关系、work area、自动隐藏、拖放和全屏策略。隐藏原生任务栏会扩大恢复责任；保留它又有双 Dock。只有 B 无法稳定满足核心需求，且用户接受这些取舍时才进入后续候选。M1 不创建覆盖层。

### D. PowerToys Command Palette Dock＋网格扩展（对照）

当前官方文档已有 Dock、多显示器布局、命令固定和 grid pages，适合快捷命令入口。它要求 Command Palette 后台运行；文档描述的是命令工具栏，不是原生运行窗口任务栏的完整等价物。可用作验证应用搜索/命令发现的基准，不能默认同时打开它与本项目 Dock。[Dock](https://learn.microsoft.com/en-us/windows/powertoys/command-palette/dock)、[扩展模型](https://learn.microsoft.com/en-us/windows/powertoys/command-palette/extensibility-overview)

推荐顺序：A 验证闭环 → B 验证增强 → D 做成本/体验对照 → 必要时再评估 C。不是同时交付四条产品线。

## 5. Launchpad 与 App Catalog

### 5.1 入口与焦点状态机

```mermaid
stateDiagram-v2
    [*] --> Stopped
    Stopped --> Starting: 用户点击固定入口
    Starting --> Visible: 单实例与首屏就绪
    Starting --> Failed: 超时或初始化错误
    Visible --> Searching: 输入文字
    Searching --> Visible: 清空搜索
    Visible --> Launching: 选择应用
    Searching --> Launching: 选择结果
    Launching --> Hidden: Shell 接受启动请求
    Launching --> Visible: 请求失败并提示
    Visible --> Hidden: Esc或外部点击或Win+D
    Searching --> Hidden: Esc或外部点击或Win+D
    Hidden --> Visible: 再次调用
    Hidden --> Stopped: 空闲回收
    Visible --> Suspended: 锁屏或受保护全屏
    Suspended --> Hidden: 解锁
    Failed --> Stopped: 退出且保留Windows入口
```

“不抢焦点”应解释为**没有用户调用时不抢焦点**；用户打开搜索器时必须取得输入焦点，否则中文输入法与键盘搜索无法工作。用任务栏点击产生的合法激活链；跨进程激活遵守前台限制，不用反复 Topmost 或模拟 Alt 键强抢焦点。选择应用后，只在启动请求被系统接受后关闭；不能保证应用的网络登录/自更新最终成功。[前台窗口限制](https://learn.microsoft.com/en-us/windows/win32/api/winuser/nf-winuser-setforegroundwindow)

M1 验证“可见再次点击”是切换显隐还是系统最小化；隐藏的 Host 不应留下幽灵按钮，固定入口不能随 Host 退出失效。Entry 与 Host 的 AUMID、窗口样式、快捷方式身份需要一起验收。

### 5.2 数据源和信任边界

| 数据源 | 用途 | 必须避免 |
|---|---|---|
| 当前用户和公共 Programs/Start Menu Known Folders | 主要 Win32 快捷方式来源，保留参数、工作目录、图标和身份 | 硬编码 C 盘、启动所有候选验证、丢掉参数 |
| AppsFolder/Shell app entries、当前用户包的应用条目 | 注册应用及 UWP/MSIX 的 AUMID/激活信息 | 把框架包、资源包和卸载信息都当可启动应用 |
| 卸载注册表 | 补充名称/厂商/安装关联，标记缺少启动入口 | 执行 UninstallString，或把 DisplayIcon 当启动路径 |
| 用户明确添加的便携程序 | 可控补充，保留原路径 | 全盘递归扫描 exe、自动收集开发构建产物 |
| 桌面 Known Folder＋公共桌面 | 单独的“桌面物品”视图；文档/文件夹/链接均保留 | 将所有桌面内容合并进“已安装应用”；触发 OneDrive 云文件下载 |

发现接口候选与启动接口要分开：Shell 激活现有快捷方式，包应用按明确身份启动。IApplicationActivationManager 是 Windows 提供的激活接口；短命 Entry 的 COM 生命周期也需正确处理。[Known Folders](https://learn.microsoft.com/en-us/windows/win32/shell/knownfolderid)、[激活接口](https://learn.microsoft.com/en-us/windows/win32/api/shobjidl_core/nn-shobjidl_core-iapplicationactivationmanager)

独立定义数据模型：稳定 EntryId、来源/原始引用、LaunchKind、显示名/别名、启动描述、图标引用、LastSeen、有效性、用户分组。桌面文档没有 AppId 就保持文件身份。去重依据包身份或经正规解析的目标＋参数＋工作目录，不能只按文件名去重；同一浏览器的不同 Profile 快捷方式应保留区别，但不读取 Profile 内容。

索引后台构建，UI 首屏不等全量枚举；文件变动合并去抖，包变化更新；断链保留可见标记和重新定位入口，不擅自删除用户分组。图标按目标身份、尺寸、DPI、修改时间缓存，限额/LRU；不因读取图标就执行外部程序，Shell 扩展超时必须隔离。持久数据采用用户布局 JSON 与可重建 Catalog cache 分离，M1 不需要独立常驻索引服务。

搜索先保证中英文名称、别名、大小写和 Unicode 规范化；拼音作为独立数据许可明确的可选模块。排序/文件夹只改变本项目逻辑布局，不移动真实文件。Shell 文件拖放与文件操作留到后续独立验收，M1 只做内部排序/分组。

### 5.3 可恢复干净桌面

M1 保持桌面图标可见，展示“桌面物品”入口。后续隐藏模式至少满足：桌面物品发现和访问检查通过、记录原显隐状态、用户主动确认、恢复入口不依赖被隐藏的桌面快捷方式、写前日志与恢复帮助可访问。

候选一是用户通过 Windows 的“显示桌面图标”菜单操作；候选二是经验证的 Shell folder view 接口。公开 `FWF_NOICONS` 标志存在，但这不证明所有 build 上改变桌面视图的行为与恢复都相同。GlassBoard 的 HideIcons＋窗口显隐/广播方案属于被观察到的参考实现，不提升为本项目公共契约；不采用 undocumented command ID、强制关窗口或反复覆盖用户状态。[FOLDERFLAGS](https://learn.microsoft.com/en-us/windows/win32/api/shobjidl_core/ne-shobjidl_core-folderflags)

崩溃后立即自动恢复需要另一个仍存活的恢复进程；主程序的 finally 不足以处理强杀。未来仅在隐藏模式活跃时运行小型恢复守护，使用租约和写前日志。注销/断电场景在下次登录或恢复工具运行时修复，不能承诺断电时即时执行。桌面文件的删除/移动始终不在此功能范围。

## 6. 材质：真正透明与风格相似的边界

Mica 是壁纸取色的不透明材质；Desktop Acrylic 能呈现背后窗口/桌面的模糊影像；WinUI 3 的普通 AcrylicBrush 是应用内部模糊。统一 Tint/Border/Radius 不保证各渲染器呈现相同物理效果。[Mica](https://learn.microsoft.com/en-us/windows/apps/design/style/mica)、[Acrylic](https://learn.microsoft.com/en-us/windows/apps/design/style/acrylic)、[材质 API](https://learn.microsoft.com/en-us/windows/apps/develop/ui/materials)

| 表面 | 推荐材质 | 降级与平台边界 |
|---|---|---|
| 短时 Launchpad | Desktop Acrylic，受控透明内容层 | Windows 11 26200.9711 首验；RDP、VM、节能、无透明/高对比度→实色；不保证 VM 可验真玻璃 |
| 常驻设置 UI | Mica 或实色 | 不能把 Wallpaper Engine 动画实时显示作为 Mica 验收 |
| Dock | 原生背景适配，玻璃效果＋原创边界/动效 | 按任务栏版本验；不支持时保留当前任务栏 |
| 音乐组件 | 小面积系统 backdrop 或不透明卡片 | 非激活窗口的系统 fallback 可能减少透明；不得伪造激活状态抢焦点 |
| Explorer | 分层 Styler＋backdrop | WinUI 与传统绘制分区；按布局与主题验，不是任意子控件都能透明 |
| Chrome/Edge | 官方主题/内置外观＋受支持的窗口边框 | 客户区不透明；失败时保留浏览器默认 |

DWM 的 SYSTEMBACKDROP_TYPE 自 Windows 11 build 22621 提供，表达在窗口后方绘制何种系统背景；它不会自动抹掉应用自己的不透明像素。DWMSBT_MAINWINDOW、TRANSIENTWINDOW、TABBEDWINDOW 代表语义类型，未来 Windows 的材质映射也可能改变。[DWM 官方定义](https://learn.microsoft.com/en-us/windows/win32/api/dwmapi/ne-dwmapi-dwm_systembackdrop_type)

不做全桌面循环截图再模糊的默认玻璃：会增加复制/GPU/隐私和自采集残影问题。玻璃“折射”不等同于系统 Acrylic，也不是把现成 LiquidGlass 名称选中就得到 macOS 材质。每种材质必须能回退到对比度足够的实色。

## 7. Explorer、Start、通知中心与 Settings

### 7.1 Explorer 能实现什么

在线 File Explorer Styler 1.7.2 的固定提交为 `12b5a5cebac0d359e06df2efdb1aa0c4014c86a2`。源码提供整窗/Explorer frame 区域选项、XAML 样式和多种 backdrop；同时挂接 GDI/主题绘制/DWM 等函数，说明“整窗玻璃”不是仅靠 WinUI 样式。1.7.2 变更明确排除 legacy frame Explorer 和旧控制面板的背景效果，不能把现代 Explorer 结果泛化到所有文件对话框。[固定源码](https://github.com/ramensoftware/windhawk-mods/blob/12b5a5cebac0d359e06df2efdb1aa0c4014c86a2/mods/windows-11-file-explorer-styler.wh.cpp)

MicaBar 只解决命令栏 Mica 风格；WindowGlass 默认 Acrylic，但作者说明主要样式范围为 WinUI、针对 24H2、浅色仍不完全兼容，并有分辨率限制；LiquidGlass README 已宣布停止后续维护并可能移除。**不能把这些主题整体直接作为长期产品基线**；它们用于验证技术覆盖，项目应写自己的最小样式和主题 token 映射。[主题证据 W02–W04](SOURCES_INDEX.md)

26200.9711 的判断是“有源码支持的可行候选，尚未本机运行验收”。需要逐个检查标签栏、地址栏、命令栏、树导航、Details/Icon 列表、搜索结果、预览窗格、右键/菜单，以及打开/保存对话框。小窗口、暗/亮主题、不同语言和列宽都是独立变体。

### 7.2 XAML 冲突与数据面

源码 `xamlDiagnosticsHandling` 明示单消费者限制，支持 alert/block/allow；让一个程序抢占会破坏另一个。此限制针对相关进程/框架的 diagnostics 通道，不是宣称整个 Windows 只能运行一个 Styler。对 ExplorerBlurMica、UWPSpy 等工具不能通过“强制 block”伪装成兼容。M1/M3 的正确处理是识别目标、停止应用我们的适配并说明冲突；调试工具与运行测试分开。

源码还包含主题统计定时器与 GitHub release 资源请求（主题名路径、按日节流），并有禁用路径。这里只确认代码存在，未抓包证明本机有发送。公开产品需要分别记录我们和第三方组件的网络行为，不能盲目更改内部键，也不能承诺零联网而默认沿用外部行为。详见 W01 的源码行范围。

### 7.3 系统界面分进程适配

通知 Styler 源码包含 ShellExperienceHost.exe 和 ShellHost.exe；Settings Styler 1.2.1 指向 SystemSettings.exe。Start 的实际宿主、build 布局与现有版本必须在 M3 再采集验证。不能用一套 XAML selector 直接覆盖三个进程，更不能触碰锁屏、登录/UAC 安全桌面。

各适配器输出所覆盖 selector、匹配数量、未支持字段和 fallback。主题应用不是全局事务原子成功：某个系统表面不支持时应保留原状并显示“部分应用”，不修改目标配置来假装一致。

## 8. Chrome/Edge：四层边界

| 层 | 可采取的方式 | 能力边界 |
|---|---|---|
| DWM 非客户区/外框 | 原生深浅色、边框/圆角；少量外部 DWM 处理仅作实验 | 浏览器自绘框架可能覆盖；窗口重建会失效；非浏览器公开扩展 API |
| 浏览器 UI | Chrome theme 的颜色、tint、背景图片；Edge 当前版本可用的内置外观 | 官方主题不提供通用实时桌面透视能力；不能任意重排标签/地址栏 |
| 网页/WebContents | 网站自身 CSS、用户主动安装的网站扩展 | 网页透明背景仍在浏览器合成表面内；改 CSS 不等于透出桌面 |
| 视频、WebGL、PDF、DRM 内容 | 保持原绘制 | 不使用整窗 alpha、禁用硬件加速或注入作为美化前提 |

这不只是推测：Chromium `BrowserThemePack::GetColor` 对 frame、toolbar、背景 tab 颜色显式强制 opaque；Windows browser host 还依据主题选择 native/custom frame。官方 theme 是不带 JS/HTML 的特殊扩展。因此“给主题颜色加 alpha 就让 Chrome 全透明”没有证据支持。[Chrome theme 文档](https://developer.chrome.com/docs/extensions/develop/ui/themes)、[Chromium 颜色处理](https://github.com/chromium/chromium/blob/main/chrome/browser/themes/browser_theme_pack.cc#L890)、[框架选择](https://github.com/chromium/chromium/blob/main/chrome/browser/ui/views/frame/browser_desktop_window_tree_host_win.cc#L510)

注意：这里读取的是在线 Chromium main 文件，blob 已记录；不能与本机 Chrome 156 的确切构建划等号。本轮尝试访问版本对应的旧 Mica 源路径失败，**未核实当前浏览器 Mica flag 或 Edge 专有实现**。不推荐靠旧教程中的 flag 或关闭 Windows custom titlebar 来作为长期产品契约，也不修改真实 Profile 来验证。

浏览器实验只在另行授权的独立测试 Profile 内进行，不复制 Cookies、历史和账号。主题与设置遵循浏览器自己安装/卸载流程；统一主题切换对浏览器可采用“生成主题＋用户应用”，不能声称系统一键应用可静默覆盖 Chrome/Edge 所有设置。已有 chrome-wheel-scroll-tabs 是当前外部 Mod，保留，不扩张为浏览器视觉注入。

## 9. Widgets、GSMTC 与 Wallpaper Engine

GSMTC 能读取参与系统媒体控制的会话及受支持的播放控制；不是所有播放器、所有网页、所有曲目都提供封面、时长和 seek。缺失值显示“不可用”，禁止编造时间或把上一曲封面继续当当前曲。绑定 session identity，处理换源、播放器退出、异步请求过期和锁屏；只有能力标志允许时展示可操作按钮。[GSMTC 官方接口](https://learn.microsoft.com/en-us/uwp/api/windows.media.control.globalsystemmediatransportcontrolssessionmanager)

推荐 WidgetHost 直接使用公开 WinRT 媒体 API，事件更新元数据；进度显示在可见时低频插值，暂停/隐藏停止动画。专辑封面只做本地有界缓存，不上传播放历史、不联网补图/歌词。GSMTC 不提供音频 PCM 频谱；若未来做音量混音或频谱，需要另行评估 Core Audio/loopback 和用户隐私边界。第一版不使用 NPSM 私有接口或 UIA 抓取播放器内部文字。

层级首选普通无任务栏按钮、非全局置顶的工具窗口，用户可拖放；在桌面可见时显示，在目标显示器全屏、锁屏或切换虚拟桌面时隐藏/暂停。其限制是不能先验保证 Win+D 后永远如桌面子窗口般存在。**WorkerW/Progman reparenting 不作为默认实现**：它依赖 Shell 内部结构，可能和 Wallpaper Engine 使用的桌面窗口关系冲突，Explorer 重建后 HWND 还会失效。

如果“永久像桌面原生层一样存在”成为硬要求，需在 M2 单列高风险实验与验收，不把窗口父子关系修改藏在默认路径中。Wallpaper Engine 继续自己管理壁纸和游戏暂停；我们只停止自己的组件，不自动改它的 Performance/Application Rules。[Wallpaper Engine 官方规则说明](https://help.wallpaperengine.io/en/functionality/applicationrules.html)

## 10. PowerToys：统一入口，不接管全部配置

本机已启用配置包括 CmdPal、FancyZones、Peek、PowerRename、ColorPicker；TextExtractor 与 PowerToys Run 未启用。运行快照未发现其进程，因此本轮没有实际调用验证。安装目录 `bin` 确实含 Settings/FancyZones 等 CLI shim，不能只看根目录的实现 exe 名称判断功能不存在。

| 能力 | 优先接入 | 取舍 |
|---|---|---|
| Command Palette | 独立扩展提供本项目命令；可开标准界面 | 进程外 COM/WinRT，单独 manifest；不嵌入 UI 或冒充统一渲染器 |
| FancyZones | 官方 CLI 选择布局，或打开原编辑器/使用已有手势 | 记录当前布局；不热写其 JSON；DPI/显示器组合独立测试 |
| Peek | 原生文件选择上下文或版本明确的调用接口 | 本机 CLI shims 未见 Peek；不能把新闻提及当本机接口验证 |
| PowerRename | 保留原文件上下文菜单入口 | 改名是用户数据变更，不纳入美化自动应用 |
| Color Picker | 显示已配置快捷键/调用已核对命令入口 | 不假定每人使用默认快捷键；焦点失配时不发送盲目组合键 |
| Text Extractor/OCR | 明确启用后再提供入口 | 截屏内容与语言依赖；默认不启用、不上传 |
| Always On Top/Workspaces 等 | 高级可选 | 可能与 Widget 层级、窗口布局冲突，不批量开启 |

官方 Settings CLI 支持 list/status 与 enable/disable，**它只改模块启用状态，不是全量通用设置 API**；修改要求先退出 PowerToys，组策略控制的值不可改。FancyZones 也有官方 CLI，官方明确不建议直接改其配置文件。由此采用“版本能力清单→读取有效状态→用户选择→受支持调用→复核”的 Adapter，而不是统一 JSON 覆写器。[Settings CLI](https://learn.microsoft.com/en-us/windows/powertoys/general#settings-cli)、[FancyZones](https://learn.microsoft.com/en-us/windows/powertoys/fancyzones)

未来若设置动作会退出/重启 PowerToys，要在具体变更预览中明确；本轮不执行。第三方工具的 UI 维持自己的可访问性和主题能力，不要求全部覆绘成项目玻璃。

## 11. 模块、进程和配置架构

```mermaid
flowchart LR
    User[用户主动调用] --> Entry[Launcher Entry]
    Taskbar[Windows任务栏及可选Dock适配] --> Entry
    Entry --> Host[Launchpad Host]
    Host --> Catalog[可重建应用目录]
    Host --> Shell[Windows Shell应用激活]
    Widgets[可选Widget Host] --> Media[GSMTC]
    Manager[按需设置与事务管理] --> Profiles[主题及布局Profile]
    Profiles --> Host
    Profiles --> Widgets
    Manager --> Adapters[版本化系统适配器]
    Adapters --> Taskbar
    Adapters --> Stylers[独立系统Styler]
    Manager --> PT[PowerToys Adapter]
    Manager --> Journal[恢复日志与快照]
```

这是建议逻辑边界，不要求一开始每个方框都有进程：

- Entry：短命激活入口；Host 已存在则传递受限请求，未存在则启动；重复点击不会创建多份窗口。
- LaunchpadHost：目录与 UI 模块分离，初版在同一进程，后台工作线程带取消；隐藏空闲后可退出。若启用全局热键，必须说明注册热键需要一个轻量存活进程，不能同时承诺零常驻与全局唤醒。
- WidgetHost：只在有组件启用时启动，一个宿主管多个组件；故障不导致 Explorer 退出。
- Windhawk Adapter：仅受控任务栏视图/动效；不在 UI 线程同步等待命名管道、磁盘、网络或目录扫描。
- Settings/Orchestrator：按需运行；普通权限为默认，必要安装动作才使用短命、白名单操作的提权辅助程序，不让整个 Launcher 常驻管理员。
- Recovery helper：只为确实修改了持久外部状态的会话提供租约；不为了“保险”无条件常驻全套服务。

IPC 建议当前用户/当前 session 限制的命名管道；请求只包含版本化操作（Show/Toggle/OpenEntry/Status）与大小上限，不能接受任意命令行执行。校验连接身份与会话、防重放/重复应用，超时后回到原生入口。路径解析拒绝越界和不受控重解析点；日志不记录搜索词、文件内容、浏览历史和曲名。

建议将未来代码分为 `src/Launcher.Entry`、`src/Launcher.Host`、`src/Catalog`、`src/Widgets.Host`、`src/Platform.Windows`、`src/Theme`、`src/Orchestrator`、`adapters/windhawk`、`adapters/powertoys`、`profiles`、`tests/acceptance`、`packaging`、`docs/compatibility`。**这些目录本轮未创建，也不是已实现模块。**

WinUI 3 的优势是材质、DPI、可访问性和 Windows API 的直接结合；缺点是 runtime 部署、窗口/焦点互操作和列表性能仍要验证。WPF 在工具窗口和成熟控件方面有价值，但需额外处理 backdrop、现代主题和 DPI；不能因参考项目采用 WPF 就直接选同一方案。WebView2/Electron 会增加渲染宿主与宿主桥接，对这个原生交互核心暂不优先；C++ 全原生可控制资源，但 UI、IME、UIA 与本地化成本较高。

## 12. 视觉统一的工程表达

原创语义 Token：颜色、表面意图、边框、圆角、间距、字体、焦点环、动效、图标尺寸。`SurfaceIntent=TransientGlass` 由每个 adapter 映射为可支持材质；浏览器不能映射时回到对应不透明配色。数值是待用户确认的设计参数，不复制第三方主题配置。

布局、字符串、图标、材质参数分开；中英文资源从首版独立；支持字体替换与长文本。高对比度、减少动画、关闭透明优先于主题预设。HDR/SDR 与不同亮度壁纸下验文字、焦点和图标识别，不以采样到的主题色自动改变所有文字颜色。普通文本目标对比度 4.5:1、大文本 3:1，半透明背景还需多种最坏背景验收；这只是验收目标，不能用单张截图覆盖全部背景。

## 13. 性能、更新与验证成本

所有数字都是 **P 级初始预算，不是本轮跑分**：

| 指标 | M1 初始门槛 | 方法 |
|---|---|---|
| Launcher 暖打开 | P95 ≤250 ms；冷打开 ≤1000 ms | 明确从点击到首个可输入帧，30 次，冷暖分开 |
| 搜索 | 2000 个测试条目下 P95 ≤100 ms | 输入事件到结果可用，含中文 IME；不以 UI 线程空闲代替 |
| 空闲新增 CPU | 全机归一化平均 ≤0.5% | 同机 A/B/A，10 分钟，记录后台噪声与总逻辑核数 |
| 空闲新增 GPU | DWM/Host 合计差分 ≤1 个百分点作为预警线 | 固定壁纸状态；GPU engine 不简单相加 |
| 新增常驻内存 | Launcher 可见工作集初始预算 ≤150 MiB；启用单音乐卡片合计 ≤220 MiB | 同时报告 private bytes、working set、DWM/Explorer 差分，不能只测新 exe |
| 动效 | 60 Hz 下 P95 帧间隔 ≤16.7 ms，P99 ≤33.3 ms | 144/165 Hz 独立报告；录屏与 profiler 分离测开销 |
| 泄漏/抖动 | 100 次开关无重复 Host、增长趋稳 | 预热后差分与对象/handle 趋势，不能单次看内存 |
| 文件安全 | 桌面测试目录路径/内容 hash 不变 | 特意含公共桌面、重定向、云占位、断链 |
| 回滚 | 20 次注入故障测试无未说明残留 | 每一步取消/中断/拒绝提权/磁盘满/配置被外部修改 |

预算未达标时先减少动画与常驻缓存、缩小 alpha 范围，不能静默放宽。VM 适合验证安装/恢复/错误处理，**不能单独证明真实 GPU 玻璃效果、Wallpaper Engine、多屏 HDR 或游戏共存**。这些必须在用户批准的测试机/单独环境完成。

系统更新不能只检查 Windows 主版本：记录 build/UBR、explorer.exe、XAML/相关 DLL、Mod、SDK runtime、GPU 驱动、DPI 和主题组合。更新后没有签署兼容记录就关闭风险适配并保留 Launcher；不自动关闭 Windows Update，不假定一次白名单永久有效。Explorer 重启与崩溃恢复只在未来隔离测试中进行。

## 14. 安装、升级、完整卸载与恢复

比较三条路线：便携目录（M1 无注入基线最简）；MSIX（自研 Host 身份/更新/注册管理）；签名 EXE bootstrapper（整体依赖和外部修改编排）。推荐 M1 便携、自包含候选；产品化后采用签名入口＋自研 Host 的适当打包方式＋独立第三方适配。纯 MSIX 卸载不能自动撤销其他程序配置，WinGet install 也不等于跨软件事务。自包含 Windows App SDK 与自包含 .NET 是两项不同部署选择，需分别确认 payload 与运行依赖。[部署资料 D01–D03](SOURCES_INDEX.md)

事务流程：**Preflight → Plan/Diff → Snapshot → Apply → Verify → Commit**；失败进入反向补偿。Snapshot 保存键是否原本存在、类型/值、源版本、修改前 hash、应用值和适配器版本；先写计划和操作日志，再执行每个动作；只有验证成功才提交。

核心是三方比较：`before`、`applied`、`current`。仅当 current 仍等于我们写入的 applied 时自动还原 before；用户或第三方已经修改则保留 current 并报告冲突，不盲目导入整份旧 HKLM 或覆盖新版本配置。多次应用同一 profile 不累积副本；同一设备/session 使用互斥锁；升级 schema 先迁移副本并验证，可回到旧版。

第三方依赖：优先检测现有版本；需要安装才从官方来源下载、核对版本/hash/签名/许可，由用户在变更预览接受；安装失败记录尚未完成状态。共享 Windhawk、PowerToys、Windows App Runtime、Wallpaper Engine 不是我们卸载时可随意删除的资产。即使是我们引入的共享组件，也要检查其他用途再让用户选择保留/卸载。

完整恢复定义为：恢复本产品实际改过、且仍由本产品拥有的设置；保留原用户文件与后来修改；解除自己的启动项/扩展/快捷方式；可导出用户布局；卸载前出示无法自动恢复的冲突。不意味着回到历史整机快照。浏览器同步主题、系统更新和第三方自更新可能改变状态，必须如实报告。

一键安装允许一个明确预览后执行多个可恢复步骤，但不能省略操作系统要求的固定任务栏同意、UAC 或浏览器主题安装确认。M5 才有资格承诺普通用户“一键”；本轮没有安装包或自动恢复能力。

## 15. 许可、原创发布与 REA

GlassBoard README 的免费公益和第三方 NOTICE 不是覆盖全部作品的再分发许可证；本地未发现根 LICENSE/COPYING。GlassDesk 1.4 对历史 Apache 与新 PolyForm 部分分范围，文件级清单也强调不是逐行权属鉴定。Plus 的 Apache 声明不能自动解决其底层所有版本的来源问题。[L03–L07](SOURCES_INDEX.md)

Windhawk 主仓库与所读 Styler/Mac Island 使用 GPLv3；如果未来复制/改编，需履行对应源码、声明等义务并审查派生边界。独立进程和 IPC 是技术隔离手段，不是自动豁免 GPL 的法律结论。GPL 允许商业分发，不能与 PolyForm Noncommercial 混为一谈。PowerToys 主许可为 MIT，仍需审查独立第三方依赖与商标。项目许可证建议原创核心先考虑 MIT，适配代码按实际来源决策；没有在本轮替用户添加 LICENSE。[许可原文与本地证据](SOURCES_INDEX.md)

本轮没有必要执行 REA：公开源码、元数据和历史记录已足以裁定架构边界。后续只有某个关键机制仍未知且影响路线选择，才做单独的合法行为实验：记录授权版本、hash/EULA、测试输入、可观测输出、API 类别；不破解、不解密受保护资产、不导出反编译实现供复制。

**clean-room 的诚实边界**：本轮分析者已经读到源码，产出属于源码可见研究。下一阶段如果要求严格隔离，应由未接触参考实现的开发者根据功能规格、公开 API 和黑盒验收独立实现；保留规格/实现交接和资产来源记录。本报告不是法律免责证明。公开发布之前必须完成来源、依赖 SBOM、许可/NOTICE、原创图标字体、签名/供应链和商标审查。

## 16. M1 建议、未决策项与 M0 验收

M1 分三轮：①无注入 All Apps 基线；②隔离系统中的最小 Dock 动效与配置恢复；③组合压力/故障/对照评审。具体依赖、任务、预算和 20+ 个验收点在 [M1_POC_PLAN.md](M1_POC_PLAN.md)。音乐卡片、桌面自动隐藏、Explorer/浏览器适配按 M2/M3 延后，不在 M1 同时扩大风险。

用户需要保留的决策：

- 是否接受第一轮仍沿用当前任务栏，先完成 All Apps 再做浮动 Dock；建议接受。
- 独立测试环境与未来测试机改动边界；本轮没有实施批准。
- 默认深蓝主题的透明程度、放大量，以及省电/失焦实色 fallback；视觉最终由用户验收。
- 是否接受 Widget 在高风险层级场景暂时隐藏，而非强制绑定 WorkerW。
- 公开核心许可证和将来是否允许合规复用 GPL 代码；本轮继续零移植策略。

研究质量验收：已完成候选路线实质比较、版本/源码/许可核查、矩阵、风险与恢复方案。**尚未完成的是原型编译、任何运行兼容/性能/视觉验收、合法分发最终审查及用户架构批准**。这些是明确的阶段门槛，不是用研究结论替代的成功项。
