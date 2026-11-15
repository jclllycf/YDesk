# Roadmap — Y Windows Desktop Customization
更新时间：2026-11-01。**Dock收纳与动效增量已有源码和编译候选，核心测试17/17；可见玻璃未通过，M1未整体通过。** 实际状态见 [本轮实现记录](PLANS/GLASS_DOCK_IMPLEMENTATION_2026-11-01.md)。下一项集中解决背景采样／合成、命中和IME；最终单Dock，隐藏原任务栏前再确认。决策依据：`SCOPE_DECISION_2026-11-01.md`；原M1计划与M0保持历史原文。

## M0 — 技术研究（已交付，历史报告保留）
- [x] 七份 RESEARCH 研究成果：混合技术路线、风险、源索引、验收设计。
- [x] 对本地 GlassBoard / GlassDesk / Mac Island & Dock 和 WinUI/Windows APIs 的初步源码/官方文档研究。
- [ ] 产品实现和运行测评（属于下一阶段；不是 M0 已完成的事项）。
**退出状态：** M0 文档交付完成。最新用户产品决策调整了技术选型优先级。

## M1 — 自研桌面体验原型 / Desktop Experience First
- [x] Codex Desktop按新范围交付 `PLANS/M1_RESCOPED_PLAN.md`：首选原创自绘Dock；Windhawk为可选原生模式；记录窗口层级/托盘/分组/预览的边界，未做运行A/B对照。
- [x] R1原创源码/锁定构建候选、14项Core测试、依赖清单和人工预览入口；SDK仅在单独批准后放入项目。窗口初始化/材质日志/正常退出已有证据。
- [ ] R1真实玻璃、鼠标边缘、中文IME及用户视觉批准；截屏异常不得当作通过证据。
- [ ] 在项目目录实现原创 Dock 与 All Apps Launchpad 的可交互视觉骨架；先验证“Dock → All Apps → 搜索 → 启动 → 关闭”，不修改原有系统桌面。
- [ ] App Catalog 分离启动身份、已安装应用和桌面实际文件；支持基本 Win32/UWP/MSIX，便携应用显式添加。
- [ ] 提前设计玻璃音乐/时钟 WidgetHost 的位置、主题与生命周期；可用模拟数据验证视觉，再按公开 GSMTC 验证真实媒体。
- [ ] 视觉 Token / 主题 / 布局 / 字符串与应用逻辑分离；中英可切换、可更换图标与字体。
- [ ] 验证窗口焦点、任务栏共存、Win+D、Alt+Tab、缩放、全屏、Wallpaper Engine 以及单实例与资源数据。
- [ ] 明确第一轮只在获准的开发/测试环境构建与运行；不自动注入生产 Windhawk。
**执行顺序：** R1完整桌面视觉交互样片 → R2真实Catalog/启动/媒体 → R3共存、资源和故障退出。具体阻断项与允许披露的首版限制见新计划；不要求先完成Windhawk注入才能交付A。

**Exit:** 一套能点击、输入、启动和退出的连贯桌面原型；两种Dock架构有来源/接口证据支持的取舍（B未运行须明示）；用户手动视觉验收。透明效果未在目标硬件验证时仅称交互原型。产品界面不是全套Windows Shell替代。

## M2 — 清爽桌面与组件可用性
- [ ] 可恢复的图标显隐（仅在 App Catalog、桌面物品访问和恢复入口通过测试之后，且用户同意）。
- [ ] 音乐和时钟玻璃组件完整集成、可选安装/运行/关闭，媒体源无封面等能力时正确降级。
- [ ] Dock 悬停/运行状态/窗口预览/自动隐藏的一致性；多屏与游戏全屏专项。
- [ ] 适配 Wallpaper Engine，完善桌面风格预设和可访问性。
- [ ] 审查 PowerToys 实用模块，并通过官方能力/入口整合选定功能。
**Exit:** 能在安全测试环境形成“干净桌面—Dock—应用库—组件”的真实体验。

## M3 — 模块化一键安装原型
- [ ] 按模块 manifest 描述 Core、Widgets、Productivity、可选 Native Taskbar Adapter。
- [ ] 统一依赖检测、用户预览/确认、版本/hash/签名、下载/独立安装、配置备份和失败补偿。
- [ ] 对已装 PowerToys/Windhawk 的设备优先复用，不覆盖用户原配置；未装依赖需用户明示。
- [ ] 实测 Lite/Core、Core+Widgets、Complete (+Productivity) 的安装与卸载。
- [ ] 通过 before/applied/current 三方比较，保护用户安装后新修改的设置。
**Exit:** 在干净测试环境中可重复地选择模块、安装、更新和恢复。

## M4 — 稳定性、发布与社区
- [ ] 功耗、CPU/GPU、内存、动画帧时间与崩溃/热重启测试。
- [ ] Windows 构建版本、DPI、多屏、HDR、游戏、RDP 与高对比度矩阵。
- [ ] 开源许可证、原创素材、依赖 SBOM、安装包签名和第三方通知。
- [ ] 用户手动视觉 QA，公开发行和一键入口的最终安全验收。
**Exit:** 经过实际可重复测试后才对外宣传一键安装/完整回滚。

## Future / Deferred — 全局应用外观
Chrome、Edge、Explorer、Start、Notification、Settings 的统一主题**暂时冻结**。M0 技术报告和证据保留，后续用户明确决定新阶段时再研究，不能作为 M1/M2 的开发阻断项。

## 持续验收基线
- 同机同壁纸 A/B/A，真实 CPU/GPU/内存/延迟；不能将性能预算当作实测。
- 用户真实桌面文件不移动不删除；测试前保存用户设置，未知冲突时降级。
- Windows Shell 保持正常，多个 Dock 永不同时接管屏幕。
- 开发与视觉资产分离，最终视觉由用户本人确认。

## M1-R1 开发批准（2026-11-01）
本轮已评审 Codex 的新 M1 计划，允许在项目根目录实际编写和测试非安装式原创 UI 样片；范围详见 `PLANS/M1_R1_DEVELOPMENT_GATE_2026-11-01.md`。不得据此推导出 Windows 系统设置/工具安装/新 Windhawk 注入授权。实际完成后必须形成 `PLANS/R1_IMPLEMENTATION_REPORT.md`。
