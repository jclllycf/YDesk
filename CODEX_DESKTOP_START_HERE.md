# Codex Desktop UI — 启动本地项目

项目名：**Y Windows Desktop Customization**  
项目根目录：`D:\Users\JCLXJ\Documents\AI Project\Y Windows Desktop Customization`  
当前阶段：**M0 自主技术研究**。尚未授权实施、修改系统或安装插件。

## 1. 从 Codex Desktop 打开
1. 打开电脑上的 **Codex Desktop**（ChatGPT/Codex 桌面客户端中用于本地开发项目的界面）。
2. 新增项目或选择打开本地文件夹；**工作目录选上面整个项目根目录**，不是 `Desktop-Glass-Lab`，也不是某个研究文档。
3. 在这个项目下创建**新的对话 / 研究任务**。你可以使用默认模型，复杂研究任务建议选择可用的较高思考强度。
4. 粘贴下面“启动消息”（也可以直接从 `CODEX_DESKTOP_PROMPT.txt` 复制）。允许 Codex 读取工作目录和历史参考项目；**研究阶段禁止给它系统修改权限**。
5. 在 Codex 输出首轮报告后，核对 `RESEARCH/` 中生成的文件，检查 `git diff`、未决策问题，再决定是否进入开发原型。

不需要运行任何 `codex` CLI 命令。不需要让 ChatGPT 本轮自动调用或托管 Codex。

## 2. 启动消息（复制整个引用块后粘贴到 Codex Desktop 对话）

> 我们正式启动独立项目 **Y Windows Desktop Customization**。本轮工作是 **M0 独立深入研究与技术路线裁决**，不是实现，也不是修改当前生产 Windows 环境。
>
> 请先完整读取本工作目录下的 `PROJECT_BRAIN.md`、`AGENTS.md`、`TASK_BOOK.md`、`README.md`、`PRODUCT_VISION.md`、`DESIGN_SYSTEM.md`、`ARCHITECTURE_OPTIONS.md`、`ROADMAP.md`、`SOURCES.md` 和 `CODEX_DESKTOP_RESEARCH_BRIEF.md`，核验本地 Git 和文件真实状态。
>
> 随后只读检查邻近参考目录 `D:\Users\JCLXJ\Documents\AI Project\Open Source Contributions\Desktop-Glass-Lab` 的 GlassBoard、GlassDesk、Mac Island & Dock 实验资料以及可用源码。它们只提供技术和视觉行为参考；我们不直接复制其源码/资产。必要时提出 clean-room REA 逆向研究设计，遵守合法使用、授权与互操作限制。
>
> 产品最终目标：以 GlassBoard 的“干净桌面 + 透明悬浮 Dock + 全应用收纳入口 + 音乐等玻璃组件”为交互基准，吸取 Windhawk 的成熟系统 UI 改造与流畅 Dock 动效，PowerToys 只选实用能力；进一步研究将文件资源管理器 Explorer、Chrome/Edge 和 Windows Start/通知/设置等界面尽可能统一为克制的毛玻璃、半透明、圆角、协调动效风格。**不替换 Windows Shell，绝不破坏文件或用户配置。**
>
> 请独立回答真实的技术可行性、Chrome 与 Explorer 的具体边界、候选架构比较、成本/性能/稳定性、Windows Build 兼容、版权与分发风险、安装/回滚，列出清晰的技术裁决和十项以上风险。不要假设“Windhawk 注入无资源消耗”，不要假设能让所有应用真正透明，也不要默默使用第三方私有源码。
>
> 请把完整中文报告和可行性矩阵、风险清单、M1 原型计划、决策日志，**写入本项目的 `RESEARCH/` 目录**；仅限项目文档文件可写。研究资料应标明来源/日期/关键代码或 API 与已验证/待验证状态。更新 `PROJECT_BRAIN.md` 记录本轮结果。
>
> **严格禁止**修改正在使用的 Windhawk Mod、Explorer、Wallpaper Engine、GlassBoard、PowerToys、Chrome 配置；禁止安装/卸载/升级软件、注入 Hook、修改注册表、重启 Explorer、隐藏/移动桌面文件、推送 GitHub 或直接进入代码实施。你可以调查现有文件和 Git 历史，但涉及任何系统修改的操作一律留到下一轮另行批准。
>
> 输出完成报告后请列明实际交付文件、证据、Git diff、已知限制、M1 最小原型建议和需要我亲自决定的视觉/交互取舍。我的视觉验收由我本人进行，避免自动循环反复评价审美。

## 3. 使用方式提示
如果 Codex 的 Desktop 会话询问是否允许执行系统写操作，**本轮不要批准**。允许它在选定工作目录下写 `RESEARCH` 调研结果与更新 `PROJECT_BRAIN.md`。若项目需要被初始化提交或创建 GitHub 远端，也留到 M0 完成后单独处理。

## 4. 调研完成后的检查清单
- `RESEARCH/CODEX_M0_RESEARCH_2026-11-01.md`
- `RESEARCH/FEASIBILITY_MATRIX.md`
- `RESEARCH/RISK_REGISTER.md`
- `RESEARCH/M1_POC_PLAN.md`
- `RESEARCH/DECISION_LOG.md`
- `PROJECT_BRAIN.md` 中的最新研究状态
- 没有任何参考仓库、系统配置、Windhawk 模块受到修改

## 5. 权限与来源
目标机操作系统和第三方软件配置是受保护的生产环境。参考目录可以只读；实现代码和最终产品项目在当前项目根目录内独立维护。正式发布前需要进一步法务/许可证审核。
