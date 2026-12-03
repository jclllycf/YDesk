# AI Agent One-Click Deployment & Compatibility Guide / AI Agent 一键部署与环境适配指南

[简体中文提示词（直接复制给你的 Agent）](#简体中文直接复制给你的-ai-agent) | [English Prompt (Copy Directly to Your Agent)](#english-copy-directly-to-your-ai-agent) | [CLI Reference](#setup-cli-reference-for-agents)

This document provides a ready-to-copy instruction block for AI coding/desktop agents (such as **Claude Code**, **Codex**, **Antigravity**, **Cursor**, **Windsurf**, etc.) to safely audit a Windows 11 PC, resolve conflicts (such as existing PowerToys or Windhawk), handle Windows Defender exclusions transparently, deploy **Your Desk (YDesk)** with verified checksums, and automatically diagnose & repair post-install issues.

本文档提供可直接复制给 **Claude Code、Codex、Antigravity、Cursor、Windsurf** 等本地 AI Agent 的完整部署提示词。Agent 将在严格安全边界内自动检查本机 Windows 11 适配度与软件冲突（如已装 PowerToys / Windhawk）、引导设置 Defender 排除项、校验哈希完成模块化部署，并在安装后自动排查与修复本机问题。

---

<a name="简体中文直接复制给你的-ai-agent"></a>

## 简体中文（直接复制以下内容发送给你的 AI Agent）

```markdown
请帮我在当前这台 Windows 11 电脑上部署正式版 **Your Desk (YDesk)**（仓库：`https://github.com/jclllycf/YDesk`），并全程自动检查系统适配度、既有软件冲突、Windows Defender 拦截风险与安装后健康状态。请严格按以下 4 个阶段执行，禁止擅自重启 Explorer、禁止删除桌面文件、禁止静默修改 Windows Defender 策略：

### 阶段 1：只读环境审计与冲突检测（不改系统）
1. 检查操作系统版本与架构（确认 Windows 11 x64 及 Build 号）、显示器数量与 DPI 缩放、可用磁盘空间（全量含 PowerToys 需约 1.5 GB，仅核心美化需约 100 MB）。
2. 检查本机是否已安装独立版 **Microsoft PowerToys**（查询 HKCU/HKLM Uninstall 注册表及运行中进程 `PowerToys*`）。
3. 检查本机是否运行可能冲突的桌面美化/注入工具：**Windhawk**（服务与已启用 Mod，尤其是 `chrome-wheel-scroll-tabs`、`explorer-details-better-file-sizes`、任务栏/通知中心样式 Mod）、**ExplorerPatcher**、**StartAllBack**、**TranslucentTB**、**MyDockFinder**、**Wallpaper Engine**。
4. 向我汇报审计结果，并确认以下 3 项选择（默认建议全选，但若已装原版 PowerToys 建议跳过组件 2）：
   - **组件 1（必选）：核心美化与桌面接管**（约 10 MB）
   - **组件 2（可选，默认推荐；若已有 PowerToys 可跳过）：精选 PowerToys 效率工具集**（约 486 MB）
   - **组件 3（可选，默认推荐）：系统注入与交互增强**（约 7 MB，含资源管理器文件夹大小、现代文件夹选择器、资源重定向、浏览器滚轮切标签、经典右键菜单）
   - **下载目录**：询问我希望放在哪个盘符的哪个文件夹（例如 `D:\YDesk-Downloads`）。

### 阶段 2：Windows Defender 双路径排除项准备
1. 由于 YDesk 涉及原生面板玻璃挂载与可选资源管理器注入，可能触发 Windows Defender 误报隔离。
2. 在下载任何文件前，请明确列出以下两条完整路径并引导我加入 Windows 安全中心排除项（你可帮我打开 `windowsdefender://threatsettings`，但不要在未经我明确要求的情况下静默执行 `Add-MpPreference`）：
   - ① 下载目录：`<我选定的盘符目录>`
   - ② 安装目录：`%LOCALAPPDATA%\Programs\YDesk`（展开为完整路径 `C:\Users\<用户名>\AppData\Local\Programs\YDesk`）
3. 等我确认排除项已添加后，再进入下载与安装。

### 阶段 3：SHA-256 校验下载与模块化部署
1. 通过 GitHub Releases API（`https://api.github.com/repos/jclllycf/YDesk/releases/latest`）获取最新正式版，下载 `YDesk-Setup-v*.exe` 与 `SHA256SUMS.txt` 到我选定的下载目录。
2. 用 `Get-FileHash -Algorithm SHA256` 核对 `YDesk-Setup-v*.exe` 与 `SHA256SUMS.txt` 完全一致；不一致必须立即中止。
3. 先运行 `YDesk-Setup-v*.exe --dry-run "<下载目录>\plan.json" --lang zh-CN --download-dir "<下载目录>" [如跳过组件加 --no-powertoys / --no-inject]` 检查部署计划。
4. 执行静默部署（由 Setup 自动按所选组件下载对应模块包、校验 SHA-256、原地部署并保留既有个人配置）：
   `Start-Process -Wait -FilePath "<下载目录>\YDesk-Setup-v*.exe" -ArgumentList '--silent --lang zh-CN --download-dir "<下载目录>" ...'`

### 阶段 4：安装后健康检查与自动修复
1. 检查 `%LOCALAPPDATA%\YDesk\install.json`、`%LOCALAPPDATA%\YDesk\modules-state.json` 和 `%LOCALAPPDATA%\YDesk\ydesk.log` 最近日志，确认 `ydesk.exe` 正在运行、无致命异常。
2. 运行 `"$env:LOCALAPPDATA\Programs\YDesk\ydesk.exe" --providers "<下载目录>\providers.json"` 检查外部 PowerToys / Windhawk 冲突状态。
3. 核对关键文件是否完整未被 Defender 误删：
   - 核心：`ydesk.exe`、`ydesk-settings.exe`、`ShellPanels\ydesk-control-center.dll`、`ShellPanels\InputGlass\pinyin-glass-tap.dll`、`ShellPanels\HardwareOsd\ydesk-hardware-osd-glass.dll`
   - 若选了组件 2：`Modules\PowerToys\ydesk-pt-host.exe`、`Modules\ydesk-pkg.exe`
   - 若选了组件 3：`Modules\Inject\ydesk-inject.exe`、`Modules\Inject\Mods\ydmod-filesizes.dll`、`Modules\Inject\Mods\ydesk-filesizes-worker.exe`
4. 发现问题时自动修复并向我说明：
   - 若系统面板（Win+A / Win+N / 输入法）无玻璃效果 → 重新执行 `"$env:LOCALAPPDATA\Programs\YDesk\Grant-ShellPanelsAccess.ps1" -InstallDirectory "$env:LOCALAPPDATA\Programs\YDesk"`。
   - 若发现文件被 Defender 隔离缺失 → 提示具体缺失路径，确认排除项后从已校验的本地压缩包重新恢复。
   - 若 `modules-state.json` 报告热键冲突（`chordStatus != 1`）或与本机既有 PowerToys/Windhawk 冲突 → 列出冲突项并询问我是否自动关闭 YDesk 内重复模块开关（写入 `%LOCALAPPDATA%\YDesk\settings.ini`）。
5. 最终给我一份简洁的验收报告（已装组件、内存与进程状态、是否发现冲突、以及一键退出/卸载回退命令：`ydesk.exe --quit` 与 `ydesk-setup.exe --uninstall --silent`）。
```

---

<a name="english-copy-directly-to-your-ai-agent"></a>

## English (Copy Directly to Your AI Agent)

```markdown
Please deploy the official release of **Your Desk (YDesk)** (`https://github.com/jclllycf/YDesk`) on this Windows 11 PC, and automatically audit compatibility, existing tool conflicts, Windows Defender exclusion readiness, and post-install health. Follow these 4 phases strictly—do NOT silently restart Explorer, move/delete desktop files, or silently modify Windows Defender settings without my consent:

### Phase 1: Read-Only Compatibility & Conflict Audit
1. Check OS version/build (confirm Windows 11 x64), monitor count & DPI scaling, and free disk space (~1.5 GB needed if installing the optional PowerToys component; ~100 MB for Core-only).
2. Detect whether standalone **Microsoft PowerToys** is already installed (HKCU/HKLM Uninstall keys and running `PowerToys*` processes).
3. Detect overlapping shell/desktop tools: **Windhawk** (service & enabled mods, especially `chrome-wheel-scroll-tabs`, `explorer-details-better-file-sizes`, taskbar/notification-center stylers), **ExplorerPatcher**, **StartAllBack**, **TranslucentTB**, **MyDockFinder**, and **Wallpaper Engine**.
4. Report findings to me and confirm my choices (all 3 components are recommended by default; if standalone PowerToys is present, suggest skipping Component 2):
   - **Component 1 (Required): Core & Glass Beautification** (~10 MB)
   - **Component 2 (Optional, recommended; skip if PowerToys is already installed): Curated PowerToys Suite** (~486 MB)
   - **Component 3 (Optional, recommended): System Injection & Shell Enhancements** (~7 MB — Explorer folder sizes, modern folder picker, resource redirect, browser tab wheel switching & classic context menu)
   - **Download folder**: ask which drive/folder I want to use (e.g., `D:\YDesk-Downloads`).

### Phase 2: Windows Defender Dual-Path Exclusions
1. Because YDesk uses native shell glass adapters and optional Explorer injection, Windows Defender heuristics may quarantine binaries if excluded paths are not added first.
2. Before downloading anything, display the exact expanded paths below and guide me to add BOTH folders in Windows Security (you may open `windowsdefender://threatsettings` for me, but do not run `Add-MpPreference` silently unless I explicitly ask):
   - 1. Download folder: `<my chosen folder>`
   - 2. Install folder: `%LOCALAPPDATA%\Programs\YDesk` (expand to full `C:\Users\<User>\AppData\Local\Programs\YDesk`)
3. Wait for my confirmation before downloading.

### Phase 3: Verified Modular Download & Deployment
1. Query `https://api.github.com/repos/jclllycf/YDesk/releases/latest`, download `YDesk-Setup-v*.exe` and `SHA256SUMS.txt` into my chosen download folder.
2. Verify `YDesk-Setup-v*.exe` against `SHA256SUMS.txt` via `Get-FileHash -Algorithm SHA256`. Abort immediately on mismatch.
3. Run a dry-run first:
   `YDesk-Setup-v*.exe --dry-run "<DownloadDir>\plan.json" --lang en-US --download-dir "<DownloadDir>" [--no-powertoys] [--no-inject]`
4. Run silent deployment (Setup downloads only the selected modular archives, verifies SHA-256, installs in place, and preserves existing preferences):
   `Start-Process -Wait -FilePath "<DownloadDir>\YDesk-Setup-v*.exe" -ArgumentList '--silent --lang en-US --download-dir "<DownloadDir>" ...'`

### Phase 4: Post-Install Verification & Auto-Repair
1. Inspect `%LOCALAPPDATA%\YDesk\install.json`, `%LOCALAPPDATA%\YDesk\modules-state.json`, and `%LOCALAPPDATA%\YDesk\ydesk.log`; verify `ydesk.exe` is running with no fatal errors.
2. Run `"$env:LOCALAPPDATA\Programs\YDesk\ydesk.exe" --providers "<DownloadDir>\providers.json"` to check PowerToys/Windhawk coexistence.
3. Verify all expected files exist (none quarantined by Defender):
   - Core: `ydesk.exe`, `ydesk-settings.exe`, `ShellPanels\ydesk-control-center.dll`, `ShellPanels\InputGlass\pinyin-glass-tap.dll`, `ShellPanels\HardwareOsd\ydesk-hardware-osd-glass.dll`
   - If Component 2 selected: `Modules\PowerToys\ydesk-pt-host.exe`, `Modules\ydesk-pkg.exe`
   - If Component 3 selected: `Modules\Inject\ydesk-inject.exe`, `Modules\Inject\Mods\ydmod-filesizes.dll`, `Modules\Inject\Mods\ydesk-filesizes-worker.exe`
4. Auto-repair & report any issues:
   - Missing shell glass on Win+A / Win+N / IME → re-run `"$env:LOCALAPPDATA\Programs\YDesk\Grant-ShellPanelsAccess.ps1" -InstallDirectory "$env:LOCALAPPDATA\Programs\YDesk"`.
   - Quarantined files → report exact missing files, reconfirm Defender exclusions, and restore from verified archives in `<DownloadDir>`.
   - Hotkey or module conflicts in `modules-state.json` → list conflicts and offer to disable overlapping module keys in `%LOCALAPPDATA%\YDesk\settings.ini`.
5. Deliver a concise summary report (installed components, process status, any conflicts resolved, and instant rollback commands: `ydesk.exe --quit` and `ydesk-setup.exe --uninstall --silent`).
```

---

<a name="setup-cli-reference-for-agents"></a>

## Setup CLI Reference for Agents & Automation

`YDesk-Setup-v1.0.2.exe` supports unattended execution and dry-run inspection:

| Flag | Description |
| :--- | :--- |
| `--silent` | Run install / update / uninstall without GUI prompts |
| `--dry-run [output.json]` | Inspect detected environment, PowerToys status, paths, and selected component plan as JSON without making changes |
| `--lang zh-CN` / `--lang en-US` | Set interface & persisted YDesk language |
| `--download-dir "<path>"` | Specify custom download & offline archive cache directory (e.g. `D:\YDesk-Downloads`) |
| `--no-powertoys` | Skip Component 2 (Curated PowerToys Suite) and leave PowerToys module defaults disabled |
| `--no-inject` | Skip Component 3 (System Injection & Shell Enhancements) and leave injection module defaults disabled |
| `--no-curated` | Skip seeding curated default settings on fresh install |
| `--no-autostart` | Do not register `HKCU\...\Run\YDesk` |
| `--no-shortcuts` | Do not create Desktop / Start Menu shortcuts |
| `--update` | Run in-place sync update mode (preserves all user layouts & preferences) |
| `--package "<path.zip>"` | Deploy a specific local `.zip` archive directly (offline mode) |
| `--uninstall` | Stop YDesk, restore native Windows taskbar & desktop, remove autostart and shortcuts (keeps user data in `%LOCALAPPDATA%\YDesk`) |
| `--repo owner/repo` | Override GitHub Releases repository (default: `jclllycf/YDesk`) |
