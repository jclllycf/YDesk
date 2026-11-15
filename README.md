# Y Windows Desktop Customization

**项目状态：Dock收纳与动效增量已实现，构建0警告/0错误、核心测试17/17；玻璃视觉尚未通过。** Windhawk非必需依赖，未部署生产桌面。最终只留悬浮Dock，隐藏原任务栏前再确认。
**目标平台：Windows 11（首轮验证 Windows 11 Pro Build 26200）**  
**愿景：Make Windows Feel Personal — 一键获得整体协调、可控、可恢复的桌面美化与效率体验。**

Y Windows Desktop Customization 不是 Windows Shell Replacement，也不是简单的 Dock 或 GlassBoard Fork。项目把 GlassBoard 的桌面交互理念、Windhawk 的原生界面扩展能力、精选 PowerToys 功能和统一视觉设计结合为**一个用户视角的产品**；其代码可以由多个可独立启停的模块组成。

## 主要体验
- 清爽桌面：显示 Wallpaper Engine / 静态壁纸，原桌面文件保留，用户可选择隐藏图标并随时恢复。
- 透明悬浮 Dock：常用/运行应用、状态、macOS 风格动画、**All Apps** 单击入口。
- All Apps / Launchpad：发现已安装程序和现有桌面快捷方式，搜索、分类、文件夹、排序、启动与关闭。
- 桌面玻璃组件：音乐（封面/进度/控制）、时钟，后续可扩展；可拖动、自由开关。
- 当前统一视觉：**先统一我们自研的 Dock、Launchpad、桌面 Widget 和设置面板**。Explorer、Chrome、Start、系统通知及设置的额外玻璃化推迟至未来阶段。
- 效率增强：在 PowerToys 已存在时复用 Command Palette、FancyZones、Peek、PowerRename 等符合场景的能力。
- 安装器：用户选择主题/模块、一键应用、备份、预览、回滚、卸载；用户不需手动了解注入与 Hook。

## 硬边界
- **不替换 Explorer，不替换系统 Shell，不要求关闭 Windows 原生机制**。
- 用户文件不能因“桌面整理”被删除或移动。隐藏只是可逆的 UI 选择。
- Chrome / 第三方应用**不能保证全窗口透明**；各类应用分级支持，失败回退原样。
- 不同时启用两个会冲突的任务栏 Dock 实现；默认无顶部黑色 Island，后者只能是可选且不挡住应用。
- 研发遵循先证据/POC/回退，后注入与全量安装。所有破坏性行为均需用户确认。
- 参考软件只作为体验/技术研究对象。必要的 REA 静态/动态分析用于兼容性和实现原理研究，默认 clean-room 自主实现，不抓取、复制或再分发第三方专有代码与素材。

## 2026-11-01 新方向
- **不再要求依赖 Windhawk**：自研 WinUI 3 / Win32 的 Dock+Launchpad 方案与可选 Windhawk 原生任务栏适配并列评估。
- **一个安装入口可管理多个独立组件**：Core、Widgets、Productivity（PowerToys 适配）、可选 Native Adapter。第三方依赖需单独授权、检测和恢复。
- 原始 M0 研究保存在 RESEARCH/，最新范围见 [SCOPE_DECISION_2026-11-01.md](SCOPE_DECISION_2026-11-01.md)。

## 最新状态：收纳／动效候选，玻璃仍待修复
- [运行与人工验收入口](docs/R1_USER_REVIEW.md)、[本轮实现／测试记录](PLANS/GLASS_DOCK_IMPLEMENTATION_2026-11-01.md)、[依赖与资源清单](DEPENDENCIES/README.md)。早期R1报告保留作历史检查点。
- 已编译WinUI 3 Dock／桌面收纳／真实时钟／音乐预览，读取118个桌面入口、中文搜索和收藏、邻项联动动效。真实入口仅显式点击才打开；本轮测试未启动真实程序。Active日志下仍捕获近黑Dock，最小WPF／DWM对照仍灰，均不算玻璃成功；中文IME、透明边缘及完整共存尚未验收。
- 默认独立 `.local/glass-preview/`，保留原 `.local/r1-preview/` 设置；可选 `-MaterialProbe` 仅创建本程序彩色测试窗口。原任务栏和桌面图标不变。
- [M1-R1 开发边界](PLANS/M1_R1_DEVELOPMENT_GATE_2026-11-01.md)：允许源码/测试，禁止生产系统修改。
- [Codex Desktop R1 启动指令](CODEX_DESKTOP_M1_R1_START.txt)：开始实际 UI 原型开发，不再重复研究。
- SDK经单独批准装在项目内 `.tools/dotnet`，无全局安装。项目普通权限终端执行 `& './scripts/Start-Preview.ps1'`；退出用界面按钮或 `& './scripts/Stop-Preview.ps1'`。Git尚未配置作者身份/首次提交。

## 目录入口
- [SCOPE_DECISION_2026-11-01.md](SCOPE_DECISION_2026-11-01.md)：**当前最高优先级产品方向与新阶段范围**。
- [PLANS/M1_RESCOPED_PLAN.md](PLANS/M1_RESCOPED_PLAN.md)：**当前M1实施建议、首版布局、技术取舍、验收及M2/M3安装路线**；目前仅规划完成。
- [CODEX_DESKTOP_M1_REPLAN_PROMPT.txt](CODEX_DESKTOP_M1_REPLAN_PROMPT.txt)：**Codex Desktop M1 重规划专用提示词**。
- [CODEX_DESKTOP_START_HERE.md](CODEX_DESKTOP_START_HERE.md)：历史 M0 Codex Desktop UI 操作说明。
- [CODEX_DESKTOP_PROMPT.txt](CODEX_DESKTOP_PROMPT.txt)：桌面端可直接复制的启动消息。
- [TASK_BOOK.md](TASK_BOOK.md)：正式产品需求和 M0 研究任务书。
- [CURRENT_STATE.md](CURRENT_STATE.md)：当前项目恢复入口。已废弃的 Project Brain 文档仅作为历史资料。
- [PRODUCT_VISION.md](PRODUCT_VISION.md)：产品体验、范围与用户旅程。
- [DESIGN_SYSTEM.md](DESIGN_SYSTEM.md)：统一外观与交互风格。
- [ARCHITECTURE_OPTIONS.md](ARCHITECTURE_OPTIONS.md)：备选架构及技术边界（未定稿）。
- [ROADMAP.md](ROADMAP.md)：分阶段任务与验收。
- [CODEX_DESKTOP_RESEARCH_BRIEF.md](CODEX_DESKTOP_RESEARCH_BRIEF.md)：委托 Codex 的独立研究任务。
- [AGENTS.md](AGENTS.md)：参与本项目的代理执行规则。
- [SOURCES.md](SOURCES.md)：参考仓库、授权及验证来源。

## 与历史研究区分
以前的 Desktop-Glass-Lab 位于：
`D:\Users\JCLXJ\Documents\AI Project\Open Source Contributions\Desktop-Glass-Lab`

该目录是第三方软件实验/对照材料，**不是本项目的实现仓库**，不得向参考仓库提交本项目代码或改动它们的源码。暂不创建远程 GitHub 仓库/发布安装包，直到完成独立研究和首轮技术裁决。
