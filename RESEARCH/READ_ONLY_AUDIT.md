# M0 只读边界与文件变更核对

日期：2026-11-01（America/Los_Angeles）。这是范围核对，不是全盘取证或系统运行稳定性证明。

## 1. 实际改动范围

- 新增 `RESEARCH/` 下7份Markdown：主报告、可行性矩阵、风险清单、M1计划、决策日志、证据索引及本核对记录。
- 更新 `PROJECT_BRAIN.md`：首段阶段状态、恢复入口，新增第10节；按文本行比较38行新增、2行替换删除，原历史内容保留。
- 原有其余12个根文件SHA256不变。没有新建产品源码、项目工程、安装器或可执行文件。
- 没有 git add/commit/fetch/pull/push，没有创建分支/remote。
- 没有向参考仓库、安装程序目录或系统设置发出写操作；没有启动第三方预览、注入、重启Explorer、隐藏/移动/删除桌面文件。

## 2. Git 实际输出和限制

执行了 `git --no-optional-locks status --short --branch`、`diff --stat`、`diff --check`、`remote -v`。最终状态如下，所有文件仍未跟踪：

```text
## No commits yet on main
?? .gitignore
?? AGENTS.md
?? ARCHITECTURE_OPTIONS.md
?? CODEX_DESKTOP_PROMPT.txt
?? CODEX_DESKTOP_RESEARCH_BRIEF.md
?? CODEX_DESKTOP_START_HERE.md
?? DESIGN_SYSTEM.md
?? PRODUCT_VISION.md
?? PROJECT_BRAIN.md
?? README.md
?? RESEARCH/
?? ROADMAP.md
?? SOURCES.md
?? TASK_BOOK.md
```

`diff --stat`、`diff --check` 与 `remote -v` 都没有输出。仓库没有HEAD提交且文件全未跟踪，所以空diff不能证明没有修改，也不能证明新Markdown通过了Git的空白检查。本记录使用会话读取的原文本、SHA256和独立链接/文档结构检查补充证据；没有为制造diff而暂存或提交文件。

## 3. 原有根文件

PROJECT_BRAIN.md：

- 修改前SHA256：`4C0A6AF79593AE56F070594346ABA30CB729CB0B71C2E174380229F2AB1645FB`
- 修改后SHA256：`4148FF6BFF60962032BE4F89AF8627BC249F663C9925AC8AA0D18D8E868033E6`
- 归一化换行后的文本行数：67 → 103。

- `.gitignore`：SHA256 前后相同。
- `AGENTS.md`：SHA256 前后相同。
- `ARCHITECTURE_OPTIONS.md`：SHA256 前后相同。
- `CODEX_DESKTOP_PROMPT.txt`：SHA256 前后相同。
- `CODEX_DESKTOP_RESEARCH_BRIEF.md`：SHA256 前后相同。
- `CODEX_DESKTOP_START_HERE.md`：SHA256 前后相同。
- `DESIGN_SYSTEM.md`：SHA256 前后相同。
- `PRODUCT_VISION.md`：SHA256 前后相同。
- `README.md`：SHA256 前后相同。
- `ROADMAP.md`：SHA256 前后相同。
- `SOURCES.md`：SHA256 前后相同。
- `TASK_BOOK.md`：SHA256 前后相同。

<details>
<summary>PROJECT_BRAIN 内容差异（省略未变上下文；不是可直接应用的patch）</summary>

```diff
+更新时间：2026-11-01。项目已正式成立；**Codex Desktop M0 研究文档已完成，待用户评审；尚无自己的产品实现，未获 M1 实施或生产部署授权**。
-更新时间：2026-11-01。项目已正式成立；**目前处于研究准备阶段，尚无自己的产品实现**。
+1. 先读本文、AGENTS.md、TASK_BOOK.md，以及 RESEARCH/CODEX_M0_RESEARCH_2026-11-01.md、RESEARCH/DECISION_LOG.md、RESEARCH/M1_POC_PLAN.md；再按需读取其余设计文档。
-1. 先读本文、AGENTS.md、PRODUCT_VISION.md、ROADMAP.md 和最近一份 research report。
+
+## 10. 最新状态：Codex Desktop M0 研究交付（2026-11-01）
+
+本节更新前文的“研究准备/待执行”历史状态。TASK_BOOK、ROADMAP 和第9节保留立项时原记录；它们不表示本轮研究尚未执行，也不代表 M1 已批准。
+
+### 实际输出与恢复入口
+
+- [完整研究报告](RESEARCH/CODEX_M0_RESEARCH_2026-11-01.md)：推荐架构、参考实现、Explorer/浏览器边界、Catalog/Widgets/PowerToys、安装恢复和性能预算。
+- [可行性矩阵](RESEARCH/FEASIBILITY_MATRIX.md)：逐模块多路线、Windows目标与现有Mod重叠。
+- [风险清单](RESEARCH/RISK_REGISTER.md)：24项风险、缓解、恢复及验证门槛。
+- [M1原型规划](RESEARCH/M1_POC_PLAN.md)：3个候选、3轮迭代、14项任务、28项验收；**尚未实施**。
+- [架构决策日志](RESEARCH/DECISION_LOG.md)：16项ADR，区分已确认约束和待评审建议。
+- [证据索引](RESEARCH/SOURCES_INDEX.md)：官方URL、源码提交/blob、本地行号、Context7实际请求及证据缺口。
+- [只读与文件变更核对](RESEARCH/READ_ONLY_AUDIT.md)：Git状态、文件变更和受保护对象抽样哈希核对。
+
+### 推荐架构（待用户评审，非已批准实现）
+
+首选原创 C#/WinUI 3 按需 Launchpad＋Catalog；普通任务栏固定 All Apps 先验证交互，之后在隔离环境评估最小 Windhawk 原生 Dock 动效；可选独立 WidgetHost；语义主题token＋版本化adapter；按需事务管理与恢复。WPF是Host备选，CmdPal Grid/Dock是实质对照；不默认独立覆盖Dock或顶部Island。
+
+### 关键新增证据
+
+- 本机只读基线为 Windows 25H2 26200.9711；Windhawk文件1.7.3；Mac Island 2.1.0 Disabled=1，Taskbar Styler 1.10与Background Helper 1.2仍启用。配置启用不等于Hook运行验证。
+- PowerToys安装/文件版本0.102.3001.0，位于D:\AI\Apps\PowerToys；本轮未检测到其进程。官方Settings CLI和本机bin文件已核对，启停需退出PowerToys，不能热写JSON。当前CmdPal文档已有Grid/Dock。
+- 本地GlassBoard HEAD为5141a59a8d6f9f2c9bd24dc684f040ccfb481287，实际目标net48/WPF；GlassDesk 1.4是net10/WPF，不能混用历史构建结论。
+- Explorer Styler在线1.7.2有XAML diagnostics单消费者冲突和传统绘制Hook；LiquidGlass主题宣布停更；本机未试装/验透明。
+- Chromium在线源码对若干frame/toolbar/tab主题色强制opaque。Chrome/Edge优先官方外观，不承诺整窗穿透；本机156版Mica开关尚未核实。
+- Mica不等于实时透视，Acrylic支持场景及fallback必须逐表面验证。官方页面省电描述存在差异，实色降级为设计基线。
+- 源码可见不等于可复制；本轮分析者已读取参考源码，后续若要求严格clean-room，需要规格与实现人员/上下文隔离，不能宣称本轮已经完成隔离开发。
+
+### 已完成与未完成
+
+已完成：完整文档阅读、本地历史与源码只读研究、官方资料/许可交叉核对、M0文件交付。当前仓库仍为main、无提交、无remote；未git add/commit/push。
+
+未完成：原型代码/构建、实际UI/性能/兼容测试、人工视觉验收、最终许可证选择、M1测试环境与系统操作授权。预算与架构只是建议，不是实测成功。没有修改生产Windows、Mod、PowerToys、Wallpaper Engine、GlassBoard或浏览器设置，没有部署/注入/重启Explorer/隐藏移动删除桌面文件。
+
+下一轮先由用户评审ADR与M1范围。推荐明确允许编写无注入All Apps原型，并指定隔离测试目标；任务栏Mod试验、工具安装、真机测试各自需要具体范围，不能从M0研究授权中推导。视觉默认值、Widget层级取舍及发布许可证继续由用户决定。
```

</details>

## 4. 参考仓库与受保护配置

三个参考仓库的前后 `status --porcelain=v1` 都为空，HEAD未变化：

| 仓库 | HEAD |
|---|---|
| GlassBoard-Source | `5141a59a8d6f9f2c9bd24dc684f040ccfb481287` |
| GlassDesk-Original-1.4 | `b1eb58c2d7205fca57e192e45d363872ced55624` |
| GlassDesk-Plus | `5e8ab97c09494699e0c6fda2a570dbfe87d7524c` |

在文档写入前和文档主体完成后，对下列文件做只读SHA256核对：

| 抽样对象 | SHA256 | 复核 |
|---|---|---|
| Desktop-Glass-Lab/GlassBoard-Source/src/GlassBoard/DockWindow.cs | `7DA63073F39B556655D7C7B45399EE1693BD0EEC24917E273F33249B76E19F09` | 相同 |
| Desktop-Glass-Lab/GlassBoard-Source/src/GlassBoard/DesktopVisibility.cs | `E7166000246F815F7EDA5F3F90E1A3CB0591F37BA01D942BF0FB911687153DF3` | 相同 |
| Desktop-Glass-Lab/GlassBoard-Source/src/GlassBoard.MediaBridge.ps1 | `8C26C7172E359DBF07ECE83FDBF993CFF41031EF9F85454F53604CFA94E2F3F4` | 相同 |
| Desktop-Glass-Lab/GlassDesk-Original-1.4/docs/LICENSING.md | `8AF169C0B06F0ADB91E61C6A554929F71A955C7FE6C59BA7041C1E146BD62A37` | 相同 |
| Desktop-Glass-Lab/GlassDesk-Plus/NOTICE | `C925D31FB12DC5B75ED2B41ABA0CE2116A06529EF3ED8DEA5BA8E7AEA54ED7C8` | 相同 |
| Desktop-Glass-Lab/Mac-Island-Dock-Trial/mac-island-dock.wh.cpp | `F132025D352C3DEA7D127F843251B3CBD5AC467EEA9023DC2E70461B7E8EDD15` | 相同 |
| C:/Users/JCLXJ/AppData/Local/Microsoft/PowerToys/settings.json | `1F4ADC9C23F353D1C6EE0845768B9B1512B533474B9B1C74A250D47A04D2ED8C` | 相同 |

Windhawk `HKLM\SOFTWARE\Windhawk\Engine\Mods` 子键和值经确定顺序序列化后，在内存计算SHA256；只保留摘要，不导出原配置：

- 前后均为 `DB6318DF3BB28DE9DC96C6456EC10821205189E85CE7E43FDFC8F48B6CA44EC4`。
- 方法：递归子键按Name排序；每键值名排序；ConvertTo-Json -Depth 15 -Compress；UTF-8 SHA256。
- 摘要核对涵盖该读取范围，不涵盖整个注册表、Windhawk内部状态或所有运行进程内存。

桌面HideIcons只读值为0。读取进程发现Explorer/Windhawk/Wallpaper Engine，未检测到PowerToys/CmdPal/GlassBoard；这仅是采样时刻，不能阻止用户或系统自行改变状态。没有对浏览器/Wallpaper Engine全配置或个人目录做全量hash，也没有读取账户/浏览记录；因此不声称获得整机逐字节不变证明。可确认的是本轮没有执行针对它们的变更操作，所列抽样证据前后相同。

## 5. 研究交付物清单

以下为最终文档主体的UTF-8文件指标；本记录不自列hash，以免自引用改变摘要。

| 文件 | 行数 | 字节 | SHA256 |
|---|---:|---:|---|
| CODEX_M0_RESEARCH_2026-11-01.md | 328 | 38874 | `D008C68C6C89B7946B6B83599058AAE299A8020F219AFDFB5A49500AEE448DA1` |
| DECISION_LOG.md | 137 | 9127 | `0F8A106E8E395BAE14D0AB8A2991768985026382AEA7E28F911A5CB539FDBD5B` |
| FEASIBILITY_MATRIX.md | 81 | 11843 | `DF14BA05AA31D4A7B5D8F1F79CD8FDB66F53D24F972C928AAE9BAD7418D930F2` |
| M1_POC_PLAN.md | 137 | 13020 | `A0AE124667980F9D0D6D21B139548EF8E808423C2C96EE4C0EBA9A760EF1234D` |
| RISK_REGISTER.md | 38 | 8590 | `51DE7496C889685FA1720DB80F337F6B16A9F34F9357FD1415BE5042C906BF21` |
| SOURCES_INDEX.md | 156 | 19964 | `61903541419590264944E989F1122A1E8B29050948D37A5C615A0EF8EF1C1A05` |

## 6. 文档验收与证据边界

最终检查应覆盖本文件在内的7份研究文档和PROJECT_BRAIN：Markdown本地链接指向真实文件、代码围栏成对、无冲突标记；风险编号R01–R24、任务T01–T14、验收AT01–AT28和ADR-001–ADR-016完整。主报告包含架构、交互状态及任务图；未运行Markdown图形渲染器，Mermaid是否在具体阅读器显示由其支持决定。

在线File Explorer Styler固定提交的blob已再次验证为 `0717ded22b919986109debd194a7b62687a722c2`，与读取正文一致。所有本地参考文件链接已按绝对路径检查；网页访问失败/空正文情况保留在证据索引，未视作成功。

本轮没有性能测试结果、产品单元测试/编译结果、运行视觉验收或系统兼容通过声明。M0完成的是有证据的研究和可实施规格；用户评审及M1授权仍在后续阶段。

文档结构与链接检查状态：**通过**。最终检查8个文件、46个本地链接（含引用行号），24项风险、14项任务、28项验收、16项ADR；缺失链接、越界行号、不配对围栏、表格列数不一致、合并冲突标记均为0。最终`git status --porcelain=v1 --untracked-files=all`列出原有13个根文件和新增7份研究文档，没有产品代码文件。

