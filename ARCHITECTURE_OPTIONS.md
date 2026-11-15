# Architecture Options — Rescoped 2026-11-01

> 当前技术目标以 `SCOPE_DECISION_2026-11-01.md` 为准。以下均为候选，**尚未运行验证**；M0 原研究留在 RESEARCH/ 内作为历史对照。

## 路线 A — 完全原创桌面 UI 套件（当前必须优先评估）
- WinUI 3（或必要时 WPF＋Win32）绘制自己的轻量浮动 Dock 和按需 Launchpad。
- Core/App Catalog 分离；Dock 提供运行应用识别、启动、窗口激活和 All Apps 入口。
- 独立/可选 WidgetHost 显示音乐和时钟，GSMTC 读取真实媒体。
- 管理器和主题 Token 为所有自有 UI 提供统一配置。
- **不依赖 Windhawk**，优点是视觉可控、发布和迭代相对独立；主要风险是仍为独立 HWND 窗口、焦点层级、原系统任务栏共存、窗口预览/Jump List/托盘等不能天然与任务栏完全等价。不可把 WinUI 3 称为新的 Windows Shell 显示框架。
- 需要评估正式产品是否保留原任务栏、主动收起、还是只提供浮动快捷启动条；默认不直接强制隐藏系统任务栏。

## 路线 B — 自研 Launcher 与可选 Windhawk 原生 Dock
- 同一自有 App Catalog/Launchpad/WidgetHost/UI Token。
- Windhawk 仅处理受限的任务栏布局、毛玻璃背景、图标悬停动画等，尽量保留 Windows 本身的运行应用/托盘/预览语义。
- 优点是 Windows 原生语义保留更多；缺点是版本敏感 Hook、配置冲突、Explorer 稳定性和 Windows 更新维护风险。
- **只有经隔离测试并明确用户启用才选择**，不能与自绘 Dock 同时当主 Dock。

## 路线 C — PowerToys Command Palette / Dock 组合对照
- 用 CmdPal Grid、Dock 和标准应用搜索作为对照；可省掉部分搜索和命令 UI。
- 不等价于用户想要的完整可自由布局桌面，因此优先作为效率集成而非取代视觉核心。

## 明确拒绝
- 把 Dock、音乐、完整 Launchpad、搜索、网络、全部 PowerToys 功能注入 explorer.exe 一个巨型 Mod。
- 复制 GlassBoard 的全桌面覆盖 Shell 和强制隐藏原任务栏，又保留另一个 Dock。
- 不具备 API 依据的全局应用透明化、任意程序强制注入。
- 用户无感知地覆盖第三方软件、注册表和桌面文件。

## 架构模块（逻辑划分，非已实现进程）
1. `Core/DockHost`：浮动 Dock，初始独立窗口；或替换为可选任务栏适配展示。
2. `Core/LaunchpadHost`：按需显示的应用网格、搜索、文件夹；首屏不等待全量索引。
3. `Core/Catalog`：仅以已知 Windows Shell 启动来源为主，便携程序显式加入；桌面物品是单独数据类型。
4. `Modules/WidgetHost`：可选音乐、时钟和其他玻璃卡片，不把复杂界面注入 explorer。
5. `Modules/PowerToysAdapter`：探测用户安装与官方能力，有限可控调用，无热改共享 JSON。
6. `Modules/WindhawkAdapter`：完全可选、按兼容矩阵启用，在测试阶段不修改生产配置。
7. `Theme/Profile`：透明度、模糊、圆角、图标、字体、动画、布局，跨模块一套 Token、可迁移。
8. `Installer/Recovery`：一个入口选择多个子包/组件，版本和来源校验，原设置 snapshot，撤销只恢复仍属于我们的变化。

进程数量由实际性能测试决定；一个产品可有多个进程和更新域。Widget 未安装则不运行，Launchpad 可按需启动/隐藏，Dock 因常驻可有低开销进程；不承诺后台资源为零。

## 安装实现思路
- Launcher/Core 为第一方原创；Widgets 为第一方模块化安装包；PowerToys/Windhawk 是**第三方可选依赖**。
- 安装器先检测本机已有版本；缺少时在用户确认后使用官方安装入口/下载。依赖可以独立更新，但我们必须提供版本兼容和恢复提醒。
- Bundle 由统一 manifest 管理，可选 Core/Lite、Core+Widgets、Complete/效率增强等；安装/卸载保留用户已安装的第三方应用和其个人设置。
- 定义 Preflight → Preview/Diff → Snapshot → Apply → Verify → Commit/Rollback，逐字段 before/applied/current 审核，不能盲目导入全份注册表。
- 未取得权限/SDK/运行兼容证据时仅交付自有便携原型，不宣称一键安装已完成。

## 研究/开发范围
**当前：** Dock、Launchpad、Widgets、PowerToys 适配、模块打包设计。
**未来独立阶段：** Explorer/Chrome/Edge、Start、通知、Settings 视觉适配（冻结）。
**开发技术/许可：** 以公开 Windows API、WinUI 3/必要的 Win32 为基础；参照第三方可观察行为/效果，原创实现，记录来源与许可证边界。
