# Y Windows Desktop Customization — 2026-11-01 Scope Decision (v1.1)

状态：**用户确认的产品范围调整**。高于早期 M0 研究文档中的“Windhawk 原生 Dock 为唯一优先路线”推荐；M0 七份研究报告和 16 项 ADR 保留作历史证据，不编辑、不声称已经经过新的运行验证。**本文件不是生产环境安装/注入授权。**

## 1. 已确定的目标（用户在本轮明确）
真正交付的是一个**独立原创、面向普通用户的一键式 Windows 桌面美化与效率集合产品**，并非 Windhawk 插件本身，也不是替换 Winlogon / Explorer / DWM / Windows Shell。

以 GlassBoard 的用户体验为目标：干净桌面、透明浮动 Dock、Dock 内的 All Apps 收纳入口、可搜索/分类/文件夹化的 Launchpad、媒体玻璃卡片和时钟等小组件。借鉴 Mac Island & Dock 的流畅动画和原生窗口管理，但**不默认启用顶部 Island**。保持 Wallpaper Engine 共存，桌面用户文件不得移除。

**现阶段冻结** Explorer/File Explorer Styler、Chrome/Edge、Start/Notification/Settings 等第三方与系统全局视觉改造。历史 M0 对它们的可行性分析保留，以后立项子模块时再启动。新阶段首个可见原型必须体现桌面体验，而非只做另一个普通应用列表。

## 2. 技术与产品约束
- **不强制依赖 Windhawk**。比较 A：自有 WinUI 3（必要时 WPF/原生 Win32 互操作）Dock/Launchpad/WidgetHost；B：WinUI 3 Launchpad + 可选 Windhawk 原生任务栏适配。两者须比较焦点、真正的运行窗口、托盘、任务栏、点击、层级、游戏、性能、回退和视觉。选择通过实验而非预设。
- WinUI 3 是应用 UI 框架，不是替换系统桌面渲染框架。自绘 Dock 仍需一个或多个 Windows 窗口/HWND 与运行宿主；**不是零进程/零资源**。禁止把自绘 Dock 当作已实现 Windows 原生任务栏。
- 桌面“清爽模式”先验证 App Catalog 和桌面物品入口，再让用户选择隐藏原有图标；不复制/删除/移动桌面文件与快捷方式；可恢复是硬要求。
- 一个产品可以由多个进程和组件组成；**统一安装器/管理器不要求只有一个 exe**。运行与安装结构分开：Dock/Launcher、WidgetHost、PowerToys Adapter、可选 Windhawk Adapter、Theme Profiles、Installer/Recovery。
- UI 逻辑、空间布局、主题资产与数据索引分离；中英文资源独立、可替换字体和图标；优先深蓝/低饱和玻璃/自然动效，最终视觉由用户验收。
- 未经批准不复制/搬运 GlassBoard/GlassDesk/Mac Island 专有源码、材质、图标和资源。REA 仅合法技术研究/互操作，必要时使用独立实现规范，保留权属记录。

## 3. 模块形态与安装策略
| 安装选择 | 交付/职责 | 是否必选 | 生命周期 |
|---|---|---|---|
| Core Desktop | 桌面视觉协调、Dock、All Apps / Launchpad、App Catalog、设置与主题 | 必选 | Dock 根据启用状态后台存在；Launchpad 按需显示 |
| Glass Widgets | 音乐、时钟、将来日历/天气等卡片 | 可选 | WidgetHost 仅在有组件启用时运行 |
| Productivity | 配置与调用选定 PowerToys 功能、快捷入口；也可存在轻量自研替代 | 可选 | 先检测已有 PowerToys；优先官方接口/独立安装器 |
| Native Taskbar Enhancement | Windhawk 插件或自研经批准的有限系统样式适配 | **可选实验模式** | 与自绘 Dock 主模式互斥，避免双 Dock |
| Installer/Recovery | 预览、检测、下载（需同意）、校验、安装、启停、备份、恢复、升级 | 发布必需 | 按需运行，持久更改记录事务日志 |

对其他开发者或普通用户，“一键安装”指一个可信入口编排多个**可拆装模块**。不能承诺绕过 UAC、浏览器扩展同意或任务栏固定确认，也不应强行将 PowerToys/Windhawk 的所有二进制文件静默合并。优先**复用已有已安装版本**；若用户选择缺失依赖，经展示来源/许可证/大小/权限后下载或调用独立官方安装器，版本、哈希、签名、退出码需核对。单独卸载本产品时不能删用户原来装的 Windhawk、PowerToys 或其配置。

安装流程草案：Preflight → choose modules/profile → show plan and permissions → snapshot owned settings → install/verify per component → commit; failure reverse compensation; before/applied/current 三方比较避免覆盖用户后来的选择。

## 4. 新阶段优先顺序（替换早期 M1 的实施优先级）
**M1 — Desktop Experience First / 同机可交互 POC**
1) 自研 **Dock + Launchpad** 两个可见视图建立原型，先模拟/受控应用目录，随后接真实 Start Menu/Shell App Catalog（不全盘扫描）。
2) 首批测试包括窗口激活、鼠标悬停、应用运行状态、焦点、Win+D/Alt+Tab、任务栏不重叠、全屏/多屏回退；桌面图标仍保留原状。
3) 做小型 **音乐/时钟 WidgetHost 视觉与公开 GSMTC** 兼容样例；非核心缺项可暂标未实现，但空间布局提前定型。
4) 对比“原创 WinUI 自绘 Dock”与“Windows 原生任务栏 + 可选 Windhawk”两种架构的开销和体验。先比较技术可行性，不能在生产机自动注入。

**M2 — Coherent Desktop / 可用性**
- 完整 App Catalog、收藏/文件夹、可恢复桌面清爽模式、多屏/游戏/Wallpaper Engine、Widget 管理、主题 Token 与中英国际化。
- PowerToys 实际用量审查、统一入口和快捷键冲突整理；只接入真正有价值的功能。

**M3 — Bundle & Recovery Prototype**
- 从工程第一天定义模块 manifest、配置 schema、状态所有权和 recovery contract；M3 做用户可选择多个模块的**安装管理器原型**与撤销测试。
- 预装 PowerToys 的机器与未安装机器各做依赖检测/用户确认；第三方保持独立更新；不能热写其整个 JSON。
- Lite/Core、Core+Widgets、Complete(+Productivity) 三套可配置预设，组件可单独关停。

**M4 — Stability & Distribution**
- 兼容矩阵、性能、权限和供应链验证、异常/断网/断电恢复、签名与许可证审计、正常 Windows 更新/卸载复原；通过后再对外发布。

**Deferred — Cross-App Theme Expansion**
- Explorer、Chrome、Edge、Start、Notifications、Settings 的外观统一暂时不开发；未来开启独立技术研究与适配测试；不阻塞 M1–M4。

## 5. 需要 Codex Desktop 立即重新规划，但不直接实施系统修改
先阅读本文件、CURRENT_STATE.md、TASK_BOOK.md、RESEARCH 中的 M0 报告/ADR/M1 旧计划。以新范围独立评估**自有 WinUI 3 Dock/Launcher 是否能形成符合美学要求的连贯桌面，与 Windhawk 版本相比的优缺点**；提出新 M1 可执行任务分解与测试、组件打包和 PowerToys 接入顺序。

M0 原始 14 tasks / 28 acceptance 留作旧计划，不得直接宣称继续按其 Windhawk-first 次序实施。新任务书可以新增 `PLANS/M1_RESCOPED_PLAN.md`，或在根目录新建 M1 v2，不需要篡改历史研究文件。

完成本轮规划时：本项目文档可写；系统配置、Windhawk Mod、PowerToys、Wallpaper Engine、GlassBoard、真实桌面文件均不可擅自更改；Codex 必须在 Desktop UI 内运行（不用 CLI）。
