# M0 技术可行性矩阵

日期：2026-11-01。所有路线均为研究结论，未在生产桌面实施。F＝源码/官方文档事实；P＝推荐；U＝需要运行验证。开销与维护等级是比较判断，不是跑分。源编号均在 [证据索引](SOURCES_INDEX.md) 中给出 URL、版本或本地位置。

## 1. 模块多路线比较

| 模块/路线 | 可实现范围 | API/机制与必要条件 | 开销/维护成本 | fallback | 排序与证据 |
|---|---|---|---|---|---|
| Dock A 原生任务栏＋固定入口 | 保留原生运行窗口、托盘、预览、All Apps | 普通应用快捷方式/AUMID；固定由用户确认 | 新增入口低；Launchpad 开销另计；维护低 | 继续使用原生 Start | **M1 首选基线**；F W05，U 重复点击语义 |
| Dock B 最小 Windhawk 改造 | 浮动背景、有限布局、悬停放大与邻项位移 | 私有任务栏视图/符号，单一布局所有者 | 帧内 hook/重排；维护高 | 关闭新适配并恢复原 taskbar 配置 | **最终体验首选候选**；F L08/W01，U 26200.9711 |
| Dock C 独立 AppBar/窗口 | 自由形状、玻璃、动画和应用入口 | 自行管理窗口列表、AUMID、屏幕工作区/全屏 | 增加宿主；重建原生语义成本很高 | 不隐藏原任务栏；退出覆盖层 | 备用；P，不宣称托盘完全等价 |
| Dock D Command Palette Dock | 命令固定、网格页面、文件/URL入口、多屏 | CmdPal 后台与官方扩展模型 | 复用现有框架但仍有后台进程 | 关闭 Dock，保留 CmdPal 快捷调用 | 对照；F P01/P02，不默认双 Dock |
| Launchpad A 原创 WinUI 3 | 中英搜索、分组、文件夹、独立材质与 UIA | Windows App SDK＋Shell catalog；能力检测 | 中；需验证冷启动、列表虚拟化、打包 | 实色/基础列表；WPF 候选 | **首选**；F M03/D01，U 原型 |
| Launchpad B WPF | 成熟窗口交互、布局和扩展 | .NET/WPF＋Win32 backdrop 互操作 | 中；材质、DPI 和现代样式需额外工作 | 实色 WPF | 二选备选；F L03/L05 |
| Launchpad C CmdPal Grid 扩展 | 目录搜索及网格命令 | 进程外 COM/WinRT、package manifest | 自研量较少；受 host 能力与 UX 约束 | 标准列表页 | 对照；F P01，不是只支持列表的旧模型 |
| Launchpad D 原生 Start/AppsFolder | 已有应用列表、搜索启动 | Windows 自己管理 | 最低维护；不能完成自定义文件夹/玻璃体验 | 原生默认 | 可靠退路；W05/A01 |
| Catalog A Shell/Known Folder 聚合 | 快捷方式＋当前用户注册应用/包应用 | Shell item、AUMID；异步枚举、启动描述 | 有界缓存与增量更新，中维护 | 未发现条目允许手动添加 | **首选**；A01/A02，P 数据契约 |
| Catalog B 注册表＋全盘 exe 扫描 | 可发现安装线索和便携文件 | Uninstall 元数据、文件扫描 | 大范围扫描慢/噪声高/隐私风险 | 注册表只做补充，便携显式添加 | 不作为主索引；F L03 搜索实现、P 限制 |
| 桌面 A 用户使用原生显隐菜单 | 文件位置不变，最少代理权限 | 用户明确选择，独立桌面物品入口 | 低 | 原生菜单恢复 | **M1 不隐藏；M2 安全基线** |
| 桌面 B Shell folder flags | 可设计程序化显隐 | IFolderView2/FWF_NOICONS；需获取正确桌面视图 | 中；不同 shell 状态需验证 | 停止接管，回到原生菜单 | U；A03，不证明所有版本行为一致 |
| 桌面 C HideIcons/窗口广播 | 历史程序实际使用过 | 注册表＋窗口/消息；恢复日志及租约 | 高；Wallpaper Engine 黑帧/重排风险 | 原值恢复；不盲目覆写外部改动 | 不选默认；F L03/H L02 |
| 音乐 A GSMTC | 系统会话、曲名/封面/允许的控制 | globalMediaControl 能力与实际会话支持 | 事件驱动，低至中；有界封面 | 无会话/无时长显示不可用 | **首选**；M05 |
| 音乐 B 私有 NPSM/UIA/播放器适配 | 补充部分播放器信息 | 私有接口/目标结构，额外版本与许可审计 | 高维护；不是通用保证 | 回到 GSMTC | Alpha 不采用；F L03 |
| Widget 层级 A 普通工具窗口 | 小卡片、拖动、可关闭、不抢焦点 | 非全局 Topmost；桌面/全屏/会话可见性管理 | 中；无 Shell 父窗口依赖 | 隐藏或退出组件 | **首选**；P，U Win+D/多屏 |
| Widget 层级 B WorkerW 子窗口 | 可能获得更强桌面锚定 | 非公开桌面结构、跨进程父子关系 | 高；Explorer/壁纸重建风险 | 撤销自有窗口绑定并退出 | 不默认；U，需单独批准实验 |
| Explorer A 原创最小 Styler 预设 | 命令/导航/标签区颜色、玻璃背景 | WinUI selector＋DWM/GDI 适配；版本锁 | 中高，增加 Explorer 内工作 | 关闭此模块并恢复旧预设 | **M3 条件首选**；W01–W04 |
| Explorer B 官方系统主题 | 原生深浅色、强调色、系统支持背景 | Windows 自己的设置 | 低，但透明能力有限 | 系统默认 | 保守预设；M01–M04 |
| Explorer C 叠加多种 blur/injection | 更大样式覆盖的可能性 | diagnostics/绘制竞争 | 高且不可控；有实际冲突提示 | 不启用多重所有者 | 拒绝默认；W01 |
| Chrome/Edge A 主题/内置外观 | 色彩、图片、tint、部分外框 | 官方浏览器主题安装途径 | 低至中；浏览器升级仍需检查 | 原浏览器主题 | **首选**；B01/B02 |
| Chrome/Edge B 外部 DWM 工具 | 部分窗口 frame 的材质 | 浏览器是否暴露非客户区、重建与重绘 | 中高；作用范围不稳定 | 撤回效果，保留默认 | 只作隔离实验；M04/B03 |
| Chrome/Edge C 注入/私有 flag | 某版本可能改变自绘行为 | 私有实现＋升级/安全边界 | 极高 | 不采用 | 不属于产品默认路线；U 当前 Mica flag |
| 网页 A 保留网站绘制 | 可读性、视频、Canvas/DRM 正常 | 不改变 WebContents | 最低 | 网站自身视觉 | **首选**；B01/B02，I 合成边界 |
| 网页 B 全站 CSS/整窗 alpha | 可以改页面配色或整窗淡化 | 不等于背景实时模糊，文字也会透明 | 兼容/隐私/无障碍风险高 | 移除扩展/还原 alpha | 不采用作为全局玻璃 |
| Start A 已有 Styler 适配 | 支持 selector 的 UI 部分 | 独立宿主、布局、已有配置审计 | 中高 | 原有 Start | M3；本机安装 F、功能 U |
| Start B Windows 原生个性化 | 官方支持的颜色/布局选项 | 系统配置 | 低，覆盖少 | 默认 | 保守路线 |
| 通知 A Notification Styler | 通知/快速设置视觉部分 | ShellExperienceHost/ShellHost 版本 | 中高；不接管消息数据 | 现有通知 UI | M3；W06 |
| 通知 B 原生配色 | 有限风格协调 | 官方主题能力 | 低 | 原样 | 默认 fallback；不造重复通知中心 |
| Settings A Settings Styler | 支持区域的风格 | SystemSettings.exe、XAML | 中高 | 原有设置 | M3 可选；W07 |
| Settings B 深浅色/主题一致 | 大范围可靠配色 | Windows 与应用原生机制 | 低 | 系统默认 | 保守默认 |
| PowerToys A CLI/现有入口 | 支持的动作、模块状态、布局 | 按本机文件/版本做 capability probe | 低中；退出要求需尊重 | 打开第三方原设置 | **首选**；P03/P04/L09 |
| PowerToys B CmdPal 扩展 | 项目命令与数据页面 | 进程外 WinRT 扩展，不是通用外部控制 SDK | 中；需单独打包身份 | 普通入口 | 可选；P01 |
| PowerToys C 热写 JSON/复制模块 | 可能短期改配置或复用实现 | 并发写/schema/许可/多进程耦合 | 高 | 不采用 | P03/P04 明确限制 |
| Theme A 语义 token＋adapter | 自研 UI 完整统一，外部有边界映射 | 版本化 schema、目标能力表、部分应用状态 | 中；清晰可维护 | 不支持字段跳过/实色 | **首选**；P |
| Theme B 全局 DLL/单一全局 Shader | 看似一致但无法跨所有绘制器可靠生效 | 跨进程/合成层侵入 | 极高 | 不采用 | 与项目安全目标矛盾 |
| 安装 A 便携自包含 | 无注册原型、隔离易清理 | .NET 与 App SDK 分别部署验证 | 包体较大，M1 简单 | 关闭程序/保留数据导出 | **M1 首选**；D01/D02 |
| 安装 B 纯 MSIX | Host 身份、升级、卸载管理 | package/capabilities/签名 | 宿主管理好；不能自动还原外部配置 | 单独恢复外部事务 | Host 可选；D03 |
| 安装 C 签名引导安装＋模块包 | 统一预览、依赖、验证、恢复 | 本产品事务引擎，按操作提权 | 初期工程成本高 | 反向补偿与独立恢复入口 | **M5 推荐**；P |
| 卸载 A before/applied/current 三方比较 | 还原我们仍拥有的改动 | journal、schema、版本/hash、补偿 | 中高，但能保护用户后续修改 | 冲突单独列出，保留当前值 | **首选**；P |
| 卸载 B 整份注册表/设置覆盖 | 恢复旧快照很快 | 忽略共享配置/后续修改 | 数据破坏风险高 | 不采用 | 违反项目边界 |

## 2. 目标 Windows 与能力等级

| 系统/场景 | 计划支持程度 | 必须验证 | 未通过处理 |
|---|---|---|---|
| Windows 11 x64 25H2 26200.9711 | 第一目标，**未运行认证** | 独立 Host、当前任务栏与计划 Mod 组合 | 只保留基础入口 |
| Windows 11 x64 24H2 26100＋具体 UBR | 第二测试目标 | taskbar/Explorer XAML 变体、pin 能力 | 关闭未验证 adapter |
| 22621/22631 | API 可用与仍受支持的产品环境分别判断 | 官方 DWM 具备基础能力，但不据此保证 Mod | 不列 Alpha 支持承诺 |
| Insider、新 build 或新 UBR | 未知 | 签名兼容清单、目标组件版本 | 风险模块默认不加载 |
| ARM64 | 延后 | 多个所读 Styler 仅声明 x86-64 | 不以模拟运行推导注入可行 |
| Windows 10 | 不作为首发产品目标 | 有些 API 可用不代表产品支持 | 不启动系统增强 |
| RDP/VM | 功能与恢复测试；实色可接受 | 透明 fallback、断连、重连、DPI 变化 | 实色；不强行开启 GPU 材质 |
| 100/125/150/200% DPI、多屏、旋转 | 必测 | 命中区域、工作区、不同 DPI 拖动 | 关闭放大效果；重置到可见区域 |
| HDR/SDR 混合 | 真实设备专项 | 色彩、对比度、模糊采样/功耗 | 原生主题或实色 |
| 游戏/全屏/反作弊 | 不向游戏进程加载 | 自有 UI 隐藏、热键不干扰、无性能回退 | 整体暂停增强；原生任务栏保留 |

## 3. 现有 Mod 的兼容假设表

| 已安装 Mod | 新原生 Dock 关系 | M1 隔离测试策略 |
|---|---|---|
| windows-11-taskbar-styler 1.10 | 背景/布局重叠，高风险 | 对照时仅保留一个布局所有者；记录完整原值，不在生产切换 |
| taskbar-background-helper 1.2 | 背景与 DWM 所有权重叠 | 新材质候选与它互斥测试 |
| mac-island-dock 2.1.0 disabled | 作者明确禁止同类 Dock 叠加 | 保持禁用；若单独对照则先批准并独立快照 |
| taskbar-button-click 1.0.9 | 点击语义可能影响 All Apps/分组 | 先独立基线，再逐项叠加；验证切换/最小化 |
| taskbar-empty-space-clicks 2.6 | Dock 几何改变空白命中范围 | 验空白与按钮边界；不能把空白动作移到图标上 |
| taskbar-volume-control 1.3.1 | 滚轮/hover 区域可能重叠 | 验手势路由，无抢占才兼容 |
| explorer-details-better-file-sizes 1.6 | 与 Explorer 绘制可能交叉 | M3 检查列渲染/排序；未证明冲突或兼容 |
| modernize-folder-picker-dialog 1.0.0 | 文件对话框范围独立又有交叉 | M3 按对话框类型单测 |
| Start/Notification Stylers | 不同宿主或 UI 树不等于无共享影响 | 按进程与 diagnostics 通道逐项确认 |
| chrome-wheel-scroll-tabs 1.3.1 | 浏览器输入增强 | 不触碰；单独记录现有外部注入基线 |

本表是测试顺序和风险分组，**不是已经通过的兼容列表**。本轮只读了安装状态，未切换任何 Mod。
