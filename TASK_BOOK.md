# Y Windows Desktop Customization — 正式开发任务书（v1.0）

> 2026-11-06：新的用户方向与本轮执行范围见 [范围决定](SCOPE_DECISION_2026-11-06.md)，完整路线见 [统一产品方案](PLANS/YDESK_UNIFIED_PRODUCT_PLAN_2026-11-06.md)。下方 11-01 执行优先级与冻结项保留作历史记录；不要据此把现有 C++ YDesk 当作未实现，或覆盖已部署的 Win 键修复版。

日期：2026-11-01  
状态：**M0 研究已完成；现按用户最新决策重新界定 M1 范围，旧 M0 任务章节保留为历史审计。**  
执行方式：**Codex Desktop UI 交互会话**，不要使用 Codex CLI。  
项目性质：Windows 11 用户空间美化与操作效率整合方案；独立原创项目。  
工作目录：`D:\Users\JCLXJ\Documents\AI Project\Y Windows Desktop Customization`

## 当前执行优先级（2026-11-01 生效）

**以 [SCOPE_DECISION_2026-11-01.md](SCOPE_DECISION_2026-11-01.md) 为最新产品范围权威说明。** 下方 A–G 保留立项和 M0 研究时的历史正文；其中“Chrome/Explorer/Start/Notification 当前 P1 计划”“Windhawk 必须优先”“M0 尚未开始”均已被新决定覆盖。

当前 M1：验证完整桌面体验、可交互的自研透明 Dock＋All Apps/Launchpad，比较不依赖 Windhawk 的技术路线与可选原生任务栏适配；音乐/时钟模块的体验布局提前设计，PowerToys 与多模块打包从一开始确定契约但不抢先安装。系统全面玻璃化暂缓。M0 的研究文件不删除。Codex Desktop 的下一条重规划提示见 `CODEX_DESKTOP_M1_REPLAN_PROMPT.txt`。

## A. 我们为什么开发它

实际体验反馈：
- Mac Island & Dock：浮动 Dock 动效很优秀，功能很丰富，但它仍然无法解决“原生 Windows 桌面图标挤满屏幕、桌面操作还是老样子”的体验问题。顶部 Island 的大黑色胶囊在最大化 Chrome 标签栏上方看起来很违和，影响视觉统一。
- GlassBoard / GlassDesk：完整的桌面启动台与玻璃组件更接近理想的**桌面使用逻辑**，尤其是 Dock 的 All Apps / 应用收纳，能在桌面隐藏图标时仍方便访问应用。缺点是软件覆盖层、稳定性、资源及窗口层级问题。
- Windhawk：存在已验证的系统界面 Mod 和动效方案，是可参考的**原生任务栏增强技术**，不等于不产生进程或资源消耗。
- PowerToys：已有功能丰富，但不该无差别打包所有功能；挑选能提高日常效率的模块。
- Wallpaper Engine：现有壁纸引擎继续沿用，项目不需要重建壁纸子系统。

**愿景**：用一份可安装、可配置、可回滚的桌面美化集合包，获得风格统一、操作舒适、类似 macOS 但不机械仿制的 Windows 桌面。用户打开 Windows，拥有干净的壁纸、透明悬浮 Dock、All Apps、自由摆放的玻璃音乐组件，以及与之匹配的 Explorer / Chrome / 系统 UI 视觉层。

## B. 必须坚持的边界
1. **不替换** Windows Shell/Explorer/DWM，不更改 Winlogon，不关停正常窗口和背景服务。
2. **不删除、不移动**用户桌面文件或快捷方式。隐藏图标需要明确确认和一键恢复，不将桌面目录当作应用索引。
3. **不复制第三方代码与资产**作为产品实现。参考效果、研究可观察行为。涉及 REA 逆向时仅用于合法技术/兼容性研究和独立实现；不规避 DRM、权限、反篡改或开源授权要求。
4. **不在本轮研究中修改**已安装的 Windhawk/PowerToys/Wallpaper Engine/GlassBoard，也不注入新的 Mod；先读和设计，执行开发需新的明确指令。
5. “一键安装”是**用户交互体验**，不意味着所有功能要注入 explorer.exe 或单个进程。
6. 默认顶部 Island 关闭，不遮挡最大化 Chrome、游戏或浏览器标签栏。
7. 框架、窗口布局、交互逻辑和视觉资源严格分离；第一版起中英可本地化、字体支持替换，主题资源可扩展。
8. 兼容性和回退先于酷炫动效；省电、透明度关闭、高对比度、DPI、游戏全屏可降级。

## C. 功能模块、优先级与完整验收

### P0. Desktop × Floating Dock × All Apps 闭环
- 一个悬浮、柔和、半透明且紧凑的 Dock；支持收藏/运行应用、指示器、窗口切换与必要的动画，不出现第二条抢焦点的任务栏。
- Dock 内明确有“全应用”入口，支持一键展开按需运行的 Launchpad；Esc / 点击空白处可退出。
- 自动发现 Windows Start Menu/注册的程序、UWP/MSIX、必要的桌面快捷方式；支持搜索、分类、文件夹、拖拽排序、重复项与失效快捷方式处理；便携程序允许手动添加。
- 桌面图标可选隐藏，但文件仍在原地，退出、异常和恢复流程可靠；不因桌面整理而破坏 Explorer 与 Wallpaper Engine。
- 核心用例：打开桌面 → 点击全应用 → 搜索 → 打开程序 → 自动回到桌面／目标窗口。

### P1. Glass Widgets
- 玻璃音乐卡片（歌名、封面、进度、播放/暂停/上一首/下一首），Windows 系统媒体会话优先。
- 时钟与可扩展组件体系；自定义摆放、尺度、透明度、主题，不抢正常程序焦点。
- 全屏游戏 / 视频时降低或暂停组件动画；非启用组件不启动或加载。

### P1. 全局视觉一致性
- 统一视觉 Token：深蓝/柔和亮色、透明度/模糊、边框、高光、圆角、阴影、间距、字体、图标、动画曲线。
- Explorer：首先调研 File Explorer Styler 的 XAML/主题兼容，保留文件管理、右键和拖放。
- Chrome/Edge：重点研究真实边界。浏览器 UI（标签、标题栏、菜单）与网站正文是不同绘制主体；优先官方主题/非侵入式方法。不是所有窗口都能安全地变成透明玻璃。
- 系统 UI：Start Menu / Notification Center / Settings 在兼容时按主题应用，失效时回退默认。
- 其他第三方应用：能力分级，不承诺任意 Win32 程序完全改变内部 UI。

### P2. PowerToys 精选效率
- 扫描已安装版本与用户设置，不静默替换。
- 评估 Command Palette、FancyZones、Peek、PowerRename、Color Picker、OCR 等功能的真实使用价值；只接入有用部分，统一快捷键，避免冗余。
- 支持按模块关停和独立更新。

### Release. 面向普通用户的集合包
- 安装：设备检测 → 依赖与权限确认 → 原状态备份 → 选择预设/模块 → 应用 → 自动验收。
- 回滚：中断恢复、失败撤销、卸载恢复 Windows/其他 Mod 原有状态。
- 建立版本兼容与依赖记录，安装包与资源有清晰的许可证，禁止未经用户确认捆绑第三方闭源包。
- 用户无需知道 REA、Windhawk 注入细节，也能选择轻量/标准/完整方案。

## D. Codex M0 调研任务（第一轮，只读）

参照 `CODEX_DESKTOP_RESEARCH_BRIEF.md`，**先独立检查，再提出具体裁决**。

1. **恢复项目上下文**：阅读 `CURRENT_STATE.md`、`AGENTS.md`、`README.md`、本任务书与所有根目录设计文档；核对 Git 状态。**不要假定项目已有代码实现。**
2. **参考项目对照**：只读审查 `Desktop-Glass-Lab` 的源码与记录（GlassBoard-Source、GlassDesk 1.4、GlassDesk Plus、Mac Island Dock Trial），建立交互/视觉特征与已知缺陷矩阵。
3. **深入独立研究**：针对 Dock、All Apps、Widgets、Explorer、Chrome、Start/Settings、PowerToys、主题引擎、一键安装分别比较至少两种可行路径；写出为什么选择和拒绝它们。
4. **技术路线验证**：Windhawk 原生任务栏 XAML Hook 与独立启动台能否协作？如何避免与现有 Mod 冲突？Explorer 样式可达到什么程度？Chrome 能通过官方主题、DWM、窗口处理实现什么程度的玻璃感？
5. **系统安全**：Desktop 图标隐藏和恢复、文件索引不丢数据、浏览器隐私、全屏游戏、Explorer 崩溃恢复、任务栏丢失、升级失效、性能及电池。
6. **REA 与许可研究**：可观察机制、互操作/clean-room 研究规划、证据边界、不可复制的代码/资源、GPL/Apache/PolyForm 的适用风险。明确“参考视觉不等于无需遵守法律”。
7. **性能与测试设计**：定义同机基准、CPU/GPU/内存、启动响应、动画帧、DPI、多屏、HDR、全屏、待机/唤醒、开机启动、回滚；先提出测试方案，不在本轮直接修改系统测性能。
8. **产品工程化**：代码目录方案、任务拆分、模块与 IPC、状态管理、设置和主题迁移、用户体验、国际化、安装器与版本控制。

## E. M0 交付物（全部在本项目内）
- `RESEARCH/CODEX_M0_RESEARCH_2026-11-01.md` — 中文完整调研报告，含资料链接、关键代码位置与事实/假设区分。
- `RESEARCH/FEASIBILITY_MATRIX.md` — 各模块多路线技术可行性/兼容性/维护性/开销比较。
- `RESEARCH/RISK_REGISTER.md` — 至少十项风险，影响、触发、缓解、回滚、验证方法。
- `RESEARCH/M1_POC_PLAN.md` — 第一轮原型范围、2～3 个候选实现、具体任务与验收标准。
- `RESEARCH/DECISION_LOG.md` — 推荐选择、尚需用户决策的问题及技术证据。
- 更新 `CURRENT_STATE.md` 的“最新状态”与“下一次恢复入口”；不要将尚未验证的方案写成既定事实。

## F. M0 验收标准
- 方案明确区分 **所需视觉** 和 **实际运行机制**。
- 对 Explorer/Chrome 的统一透明设定有可靠的边界说明；不夸口“所有应用直接透明”。
- 至少对 3 种 Dock 架构及 Launchpad 方案做实质对照。
- 技术/授权/兼容性/可回滚方案齐全，能直接进入下一轮 POC，不是泛泛总结。
- 发现与既有需求矛盾之处要列入待决策清单，不自行修改核心产品目标。
- **本轮绝不执行系统 UI 注入、软件部署、Windows 设置修改、清理桌面文件。**

## G. Codex Desktop 工作方式
- 在 Codex 桌面应用中选定**本项目根目录**，开启新的项目会话。
- 粘贴 `CODEX_DESKTOP_START_HERE.md` 中给出的启动消息。
- 只读研究先行，工作目录内文档输出可按正常 Codex Desktop 文件写入审批流程处理。
- 用户本人进行视觉审美验收；不需要让代理反复进行“是否好看”的循环。
- 研究结束要输出：完成文件、来源、真实 Git diff、未完成部分、下一步实施建议。

**暂不发布 GitHub；无远端推送；无正式实施代码。**
