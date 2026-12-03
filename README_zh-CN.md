<div align="center">

# Your Desk (`YDesk`)

**面向 Windows 11 的一体化光学液态玻璃桌面美化、全屏启动台、顶部状态栏与模块化效率套件。**

[简体中文](README_zh-CN.md) · [English](README.md) · [AI Agent 一键部署](docs/AGENT_DEPLOY.md) · [安全与 Defender 排除指南](SECURITY.md)

[![Release](https://img.shields.io/github/v/release/jclllycf/YDesk?style=flat-square&color=0A84FF)](https://github.com/jclllycf/YDesk/releases/latest)
[![Platform](https://img.shields.io/badge/platform-Windows%2011%20x64-0078D4?style=flat-square)](https://github.com/jclllycf/YDesk/releases/latest)
[![Language](https://img.shields.io/badge/built%20with-C%2B%2B20%20%7C%20DirectComposition-5C2D91?style=flat-square)](#从源码构建)
[![License](https://img.shields.io/badge/license-GPL--3.0-2EA043?style=flat-square)](LICENSE)

</div>

---

## 项目简介

**Your Desk（简称 YDesk / ydesk）** 是一款原生 C++20 打造的 Windows 11 桌面美化与效率套件：无需管理员权限、不替换系统 `explorer.exe` 外壳，将悬浮程序坞（Dock）、全屏应用启动台（Apps）、顶部状态栏、自定义开始菜单、Windows 原生面板玻璃化以及精选效率工具统一在同一套实时光学玻璃引擎与设置中心之下。

所有改动均在**当前用户空间内运行，按需模块化安装，且支持随时 100% 一键还原**。

### 核心特性

- **实时光学液态玻璃引擎** — 内置 6 种全局材质（**光学玻璃 · 晶莹 / 剔透 / 柔雾** 与 **果冻玻璃 · 澄澈 / 氤氲 / 朦胧**），实时采样窗口背后动态内容，支持黑白文字自适应可读性增强，原生兼容 Wallpaper Engine 动态壁纸。
- **悬浮程序坞（Dock）** — 流畅悬停放大与邻项联动、运行状态指示、窗口切换与最小化锚点动画、中键关闭 / `Ctrl`+中键强制结束、滚轮调音量、跳转列表、最大化/全屏智能避让，以及按应用自定义的图标底板样式。
- **全屏启动台（Apps）** — 支持拼音首字母的全局快速搜索、手机风格拖拽建立与编辑收纳文件夹、自动同步新装应用与 Steam 游戏库、桌面文件收纳集成与极速图标缓存。
- **顶部状态栏与清爽桌面** — 左侧集成当前应用菜单与桌面文件收纳栏，右侧集成托盘桥接与图标固定、CPU/内存/网速监控、Wi-Fi/音量/电池与时钟；**保留所有原始桌面文件原路径，绝不移动或删除用户文件**。
- **Windows 原生面板统一玻璃化** — 自动将同一套玻璃材质应用到系统控制中心（`Win+A`）、通知中心（`Win+N`）、输入法候选栏、剪贴板/表情面板（`Win+V` / `Win+.`）、语音听写（`Win+H`）、托盘溢出栏及音量/亮度浮层。
- **Ydesk Settings 统一设置中心** — 独立原生玻璃设置应用，支持全局材质一键实时切换、全部模块开关与热键管理、YDesk 进程与内存监控，以及内置 GitHub Releases 一键原地更新。

---

## 三大模块化下载内容（按需自由选择）

Your Desk 将安装包拆分为 **3 个独立组件**。安装程序 `YDesk-Setup` **默认推荐全部勾选**，但你可以按本机情况自由取消可选组件——例如，**如果电脑上已经装有原版 Microsoft PowerToys，可以直接取消勾选组件 2**，省去约 486 MB 下载流量并避免热键冲突。

| 序号 | 组件名称 | 默认状态 | 下载体积 | 包含功能 | 选择建议 |
| :-: | :--- | :-: | :-: | :--- | :--- |
| **1** | **核心美化与桌面接管** (`YDesk-Core`) | **必选** | 约 10 MB | 悬浮玻璃 Dock、全屏 Apps 启动台、顶部状态栏、自定义开始菜单、桌面文件收纳栏、6 种光学/果冻玻璃引擎、系统原生面板玻璃化（`Win+A` / `Win+N` / 输入法 / 音量浮层 / 托盘）、**Ydesk Settings** 设置中心、内置原生 **保持唤醒 (Awake)** 与 **窗口吸附滑行 (Window Arrangement)**。 | 基础必选组件，提供完整的 YDesk 桌面视觉与交互接管。 |
| **2** | **精选 PowerToys 效率工具集** (`YDesk-PowerToys`) | **默认勾选** *（可选）* | 约 486 MB | 作者精选并统一接入 Ydesk Settings（支持按需启动与空闲释放）的 PowerToys 功能：**FancyZones 窗口布局**、**Peek 空格快速预览**、**取色器**、**命令面板 (Command Palette)**、**文本提取 (OCR)**、**高级粘贴**、**窗口置顶**、**窗口裁剪器**、**抓取移动**、**查找鼠标**、**鼠标荧光笔**、**快速重音**、**快捷键指南**、**屏幕标尺**、**资源管理器预览加载项**、**PowerRename**、**调整图片大小**、**File Locksmith**、**New+**、**环境变量**、**注册表预览**。 | **本机已有原版 PowerToys 时建议取消勾选**（安装器也会自动检测并弹出提示），既节省约 486 MB 下载与 1.1 GB 磁盘空间，也避免快捷键冲突。 |
| **3** | **系统注入与交互增强** (`YDesk-Inject`) | **默认勾选** *（可选）* | 约 7 MB | 参考 Windhawk 经典体验自主实现的轻量化增强组件：**资源管理器详细信息显示文件夹大小**（`filesizes`）、**旧程序现代文件夹选择框**（`folderpicker`）、**资源管理器图标/资源重定向**（`resredirect`）、**浏览器标签栏滚轮切换与中键关闭**，以及 **Windows 11 经典右键菜单**。 | 推荐勾选获得完整效率体验；若你不希望向资源管理器加载任何注入 DLL 或已在使用 Windhawk 同类 Mod，可取消勾选。 |

---

## 快速安装与 Windows Defender 排除指引

> **系统要求：** Windows 11（64 位，Build 22621 / 23H2 / 24H2 / 25H2 及以上），支持 Direct3D 11 显卡。全程当前用户权限即可安装。

### 方式一：使用模块化图形安装器（推荐）

1. 前往 [**GitHub Releases**](https://github.com/jclllycf/YDesk/releases/latest) 下载 **`YDesk-Setup-v1.0.2.exe`**（仅约 1.6 MB）。
2. 双击运行 `YDesk-Setup-v1.0.2.exe`，在欢迎页下拉框切换 **简体中文** / **English**。
3. **勾选所需组件：** 默认三项全选；若本机已安装原版 PowerToys，可取消勾选「精选 PowerToys 效率工具集」。
4. **选择下载目录并提前添加 Windows Defender 排除项（关键步骤）：**
   - 点击 **「选择目录…」**，在任意盘符选一个用于存放安装包的文件夹（例如 `D:\YDesk-Downloads`）。
   - 由于 YDesk 涉及系统面板视觉挂载与可选的资源管理器注入，Windows Defender 的行为启发式可能在下载或解压瞬间误报隔离文件。
   - 点击安装器内的 **「打开安全中心排除项」**（直达 `windowsdefender://threatsettings` → 向下滚动至 **排除项 → 添加或删除排除项 → 添加排除项 → 文件夹**），并配合安装器内的快捷复制按钮，依次把以下 **两个目录** 加入排除项：
     1. **① 你选定的下载目录**（例如 `D:\YDesk-Downloads`）
     2. **② 默认安装目录**：`C:\Users\<你的用户名>\AppData\Local\Programs\YDesk`
5. 点击 **「开始下载并安装所选组件」**。安装器会自动从 GitHub Releases 拉取你勾选的模块压缩包，逐一校验 `SHA256SUMS.txt` 完整性，完成部署与权限配置并自动启动 YDesk。

> **离线安装：** 也可以提前在 Releases 下载 `YDesk-Core-v1.0.2.zip`（及按需下载 `YDesk-PowerToys-v1.0.2.zip` / `YDesk-Inject-v1.0.2.zip`）放到同一目录中，安装器会自动识别并离线校验部署。

> **关于代码签名证书与杀软误报：** 商业代码签名证书可以缓解 SmartScreen「未知发布者」弹窗，但无法彻底消除 Windows Defender 对跨进程注入/钩子行为的启发式误报。所有发布文件均开源可自编译且附带 SHA-256 校验，详见 [SECURITY.md](SECURITY.md)。

---

## 让你的 AI Agent 一键自动部署与适配排查

如果你正在使用 **Claude Code、Codex、Antigravity、Cursor、Windsurf** 等本地 AI Agent，直接复制下方提示词发给你的 Agent 即可——它会自动检查本机 Windows 11 适配度与 PowerToys / Windhawk 冲突、引导配置 Defender 排除项、校验哈希完成模块化部署，并在安装后自动巡检和修复异常。

<details>
<summary><b>点击展开可直接复制的中文 AI Agent 部署提示词</b>（完整双语手册与 CLI 参数见 <a href="docs/AGENT_DEPLOY.md">docs/AGENT_DEPLOY.md</a>）</summary>

```markdown
请帮我在当前这台 Windows 11 电脑上部署正式版 Your Desk (YDesk)（https://github.com/jclllycf/YDesk），并全程自动检查系统适配度、既有软件冲突、Windows Defender 拦截风险与安装后健康状态。禁止擅自重启 Explorer、禁止删除桌面文件、禁止未经确认静默修改 Defender：

1. 只读环境审计：
   - 检查 Windows 11 x64 版本、显示器/DPI 缩放与磁盘空间（含 PowerToys 需约 1.5 GB，仅核心美化需约 100 MB）。
   - 检测本机是否已装原版 Microsoft PowerToys（HKCU/HKLM 卸载项与运行进程）以及可能冲突的工具（Windhawk 及其已启用 Mod、ExplorerPatcher、StartAllBack、TranslucentTB、MyDockFinder、Wallpaper Engine）。
   - 汇报审计结果，让我确认三大组件选择（组件 1 核心美化[必选] / 组件 2 精选 PowerToys[若已有原版可跳过] / 组件 3 系统注入增强[推荐]）以及下载目录（例如 D:\YDesk-Downloads）。
2. Windows Defender 双路径排除：
   - 展开并清晰列出 ① 我选定的下载目录 和 ② %LOCALAPPDATA%\Programs\YDesk 的完整路径，帮我打开 windowsdefender://threatsettings 引导我把这两个目录加入排除项，等我确认后再下载。
3. 校验下载与模块化部署：
   - 查询 https://api.github.com/repos/jclllycf/YDesk/releases/latest，下载 YDesk-Setup-v*.exe 和 SHA256SUMS.txt 到下载目录，用 Get-FileHash -Algorithm SHA256 校验通过后执行。
   - 先执行 YDesk-Setup --dry-run "<下载目录>\plan.json" 核对计划，再执行静默部署（--silent --lang zh-CN --download-dir "<下载目录>"，跳过组件时附加 --no-powertoys / --no-inject）。
4. 安装后巡检与自动修复：
   - 检查 %LOCALAPPDATA%\YDesk\install.json、modules-state.json、ydesk.log 及 ydesk.exe --providers 输出，确认无崩溃、无文件被 Defender 隔离、无冲突。
   - 若系统面板无玻璃效果，自动补跑 Grant-ShellPanelsAccess.ps1；若存在热键冲突，列出冲突项并询问是否自动在 settings.ini 关闭重复模块。
   - 输出简洁验收报告及随时退出/卸载回退命令（ydesk.exe --quit 与 ydesk-setup.exe --uninstall --silent）。
```

</details>

---

## 原地更新、随时退出与完整卸载

- **一键原地同步更新：** 打开 **Ydesk Settings → 常规 → 检查更新**（或随时重新运行 `YDesk-Setup`），无需卸载旧版即可原地更新核心与模块文件，**100% 保留**你的 Dock 固定项、Apps 分类收纳布局、状态栏排序与 `settings.ini`。
- **随时安全退出：** 按快捷键 **`Ctrl+Alt+Shift+Q`**、右键 Dock 选择退出，或执行 `"$env:LOCALAPPDATA\Programs\YDesk\ydesk.exe" --quit`，系统原生任务栏与桌面图标将立即恢复。
- **完整卸载恢复：** 在开始菜单打开 **YDesk Setup & Updater** 点击 **「卸载并恢复原生桌面」**（或执行 `ydesk-setup.exe --uninstall --silent`）。个人配置保留在 `%LOCALAPPDATA%\YDesk`，需要时可随时手动清理。

---

## 从源码构建

### 环境准备
- Windows 11 x64
- [llvm-mingw](https://github.com/mstorsjo/llvm-mingw)（Clang 20+ UCRT x86_64），放置在项目内 `.tools/llvm-mingw` 或加入系统 `PATH`
- PowerShell 5.1 / PowerShell 7+

### 构建与打包命令

```powershell
# 构建核心桌面主程序（ydesk.exe 与 ShellPanels 玻璃适配器）
.\scripts\Native\Build-YDesk.ps1

# 构建独立设置应用（ydesk-settings.exe）
.\scripts\Native\Build-Settings.ps1

# 构建模块化双语安装与更新器（ydesk-setup.exe）
.\scripts\Native\Build-Setup.ps1

# 构建可选系统注入控制器与模组（ydesk-inject.exe 与 ydmod-*.dll）
.\scripts\Native\Build-Inject.ps1

# 构建 Win+A / Win+N 控制中心独立玻璃适配器（ydesk-control-center.dll）
.\scripts\ControlCenter\Build-ControlCenterStandalone.ps1

# 打包完整模块化 GitHub Release 产物（Setup、Core、PowerToys、Inject、Update 与 SHA256SUMS.txt）
.\scripts\Native\New-YDeskRelease.ps1 -Version 1.0.2
```

### 仓库结构

```text
.
├── native/
│   ├── ydesk/          # 核心桌面程序（Dock、Apps、状态栏、开始菜单、玻璃引擎、设置、安装器与单元测试）
│   ├── inject/         # 可选系统注入控制器、MinHook 模组与 XAML 面板视觉适配器
│   └── pt-host/        # PowerToys 模块宿主（ydesk-pt-host）与稀疏 MSIX 注册辅助（ydesk-pkg）
├── modules/
│   └── control-center/ # Win+A / Win+N 独立控制中心玻璃适配器源码（GPL-3.0）
├── scripts/
│   ├── Native/         # 原生编译、安装、启动优化与模块化发行打包脚本
│   └── ControlCenter/  # 控制中心独立构建脚本
├── docs/
│   └── AGENT_DEPLOY.md # AI Agent 双语部署指南与安装器 CLI 参数文档
├── SECURITY.md         # Windows Defender 排除指南、代码签名说明与安全策略
├── THIRD_PARTY_NOTICES.md
└── LICENSE             # GNU General Public License v3.0
```

---

## 开源协议与致谢

本项目基于 **GNU General Public License v3.0 (GPL-3.0)** 协议开源，详见 [LICENSE](LICENSE)。

感谢以下优秀开源项目的启发与组件支持：
- [Liquid Glass Studio](https://github.com/iyinchao/liquid-glass-studio)（MIT）— 光学液态玻璃着色器参考与 HLSL 移植
- [Microsoft PowerToys](https://github.com/microsoft/PowerToys)（MIT）— 可选集成的精选效率模块
- [Windows 11 Notification Center Styler](https://github.com/ramensoftware/windhawk-mods) by m417z（GPL-3.0）— 控制中心玻璃适配基础
- [MinHook](https://github.com/TsudaKageyu/minhook)（BSD-2-Clause）— 可选系统增强模块的 API Hook 库

完整第三方声明与协议全文请见 [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md)。
