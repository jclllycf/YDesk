# Security Policy & Windows Defender Guide / 安全说明与 Windows Defender 排除指南

[English](#english) | [简体中文](#简体中文)

---

<a name="english"></a>

## English

### Why Windows Defender or Antivirus May Flag Your Desk (YDesk)

Your Desk (YDesk) is a **100% open-source, per-user Windows 11 desktop customization suite**. It does **not** require administrator privileges, does **not** replace `explorer.exe` or Winlogon, and does **not** collect telemetry.

However, two legitimate desktop customization mechanisms used by YDesk share API patterns with security heuristics:

1. **Windows Shell Panel Glass Adapters (Component 1 — Core):** Uses Windows' built-in XAML Diagnostics API (`InitializeXamlDiagnosticsEx`) to render real-time optical glass inside native Windows panels (`ShellHost.exe`, `ShellExperienceHost.exe`, `TextInputHost.exe`, and `explorer.exe` volume/brightness OSD).
2. **Optional System Injection & Shell Enhancements (Component 3 — Inject):** `ydesk-inject.exe` loads user-selected, clean-room DLLs (`ydmod-filesizes.dll`, `ydmod-folderpicker.dll`, `ydmod-resredirect.dll`) using MinHook to display folder sizes in File Explorer and modernize legacy folder dialogs.

Because Windows Defender's cloud & behavioral heuristics monitor cross-process DLL loading and API hooking, newly published builds may trigger false positives (such as SmartScreen *"Unknown publisher"* or Defender heuristic alerts).

### Does Code Signing Alone Eliminate Defender Alerts?

**Not completely.** A commercial code-signing certificate (OV/EV or Microsoft Trusted Signing) reduces SmartScreen *"Unknown publisher"* warnings and aids vendor false-positive submissions, **but Microsoft no longer grants instant SmartScreen reputation to EV certificates**, and Windows Defender's **behavioral / process-injection heuristics** still frequently quarantine even signed desktop-hooking tools (e.g., Windhawk, ExplorerPatcher, System Informer) on new releases.

### Recommended Safe Installation Procedure

1. **Verify Checksums:** Every official release includes `SHA256SUMS.txt`. You can verify any downloaded file before running it:
   ```powershell
   Get-FileHash .\YDesk-Setup-v1.0.1.exe -Algorithm SHA256
   ```
   Or build directly from the source code in this repository using `scripts/Native/New-YDeskRelease.ps1`.
2. **Exclude Two Folders in Windows Security Before Downloading Components:**
   In `YDesk-Setup`, pick a dedicated download folder on any drive (for example `D:\YDesk-Downloads`), then click **Open Defender Exclusions** (`windowsdefender://threatsettings`) → **Exclusions** → **Add or remove exclusions** → **Add an exclusion → Folder**, and add **both** paths:
   - **Download / cache folder:** your chosen folder (e.g. `D:\YDesk-Downloads`)
   - **Installation folder:** `C:\Users\<YourUsername>\AppData\Local\Programs\YDesk`
3. **Skip System Injection if Desired:** If you prefer zero DLL injection into Explorer, simply uncheck **Component 3 (System Injection & Shell Enhancements)** in `YDesk-Setup`.

### Safety & Reversibility Guarantees

- **Per-user only:** Everything installs under `%LOCALAPPDATA%\Programs\YDesk`; user settings stay under `%LOCALAPPDATA%\YDesk`.
- **Zero destructive file moves:** Desktop files and shortcuts are never deleted or silently relocated.
- **Instant exit & recovery:** Press `Ctrl+Alt+Shift+Q`, run `ydesk.exe --quit`, or run `ydesk-setup.exe --uninstall` to immediately restore the native Windows taskbar and desktop.

### Reporting a Vulnerability

If you discover a security vulnerability in Your Desk (YDesk), please open a private security advisory on GitHub (`Security` → `Report a vulnerability`) rather than a public issue.

---

<a name="简体中文"></a>

## 简体中文

### 为什么 Windows Defender 或杀毒软件可能误报 Your Desk (YDesk)？

**Your Desk (YDesk)** 是完全开源的当前用户级 Windows 11 桌面美化与效率套件：**无需管理员权限、不替换系统 `explorer.exe` / Winlogon、不上传隐私遥测**。

但它包含两项合法的系统桌面增强机制，在底层 API 行为特征上与安全软件的启发式规则重合：

1. **系统面板玻璃适配器（组件 1 · 核心美化）：** 通过 Windows 原生 XAML Diagnostics 接口（`InitializeXamlDiagnosticsEx`）将光学玻璃材质挂载到原生控制中心（`Win+A`）、通知中心（`Win+N`）、输入法候选栏 / 剪贴板 / 表情面板（`TextInputHost.exe`）与音量/亮度浮层（`explorer.exe`）。
2. **可选系统注入与交互增强（组件 3 · 系统注入）：** 独立的 `ydesk-inject.exe` 使用 MinHook 加载自主实现的模块（`ydmod-filesizes.dll` 资源管理器文件夹大小、`ydmod-folderpicker.dll` 现代文件夹选择框、`ydmod-resredirect.dll` 资源重定向）。

因此，Windows Defender 的实时行为监控或云端启发式规则可能会在新版本发布时产生误报或静默隔离部分 `.dll` 文件。

### 购买代码签名证书能彻底解决报毒吗？

**不能彻底解决。** 商业代码签名证书（OV/EV 或 Microsoft Trusted Signing）可以有效缓解双击时的 SmartScreen「未知发布者」弹窗，并便于向微软提交误报白名单申诉；但微软已取消 EV 证书的即时免信誉特权，且 Defender 的**跨进程注入行为启发式**对大量已签名的桌面增强工具（如 Windhawk、ExplorerPatcher、System Informer 等）依然常在新版本发布时拦截。

### 推荐的安全安装步骤

1. **校验 SHA-256 哈希：** 每个正式 Release 均提供 `SHA256SUMS.txt`，运行前可自行核对，或直接用本仓库源码自行编译：
   ```powershell
   Get-FileHash .\YDesk-Setup-v1.0.1.exe -Algorithm SHA256
   ```
2. **下载组件前先添加双目录排除项：**
   运行 `YDesk-Setup` 后，先在任意盘符选择你的下载目录（如 `D:\YDesk-Downloads`），然后点击界面内的 **「打开安全中心排除项」**（`windowsdefender://threatsettings`）→ 向下滚动至 **排除项 → 添加或删除排除项 → 添加排除项 → 文件夹**，利用 Setup 提供的快捷复制按钮依次添加以下**两个目录**：
   - **① 下载 / 离线包目录：** 你自行选定的目录（例如 `D:\YDesk-Downloads`）
   - **② 默认安装目录：** `C:\Users\<你的用户名>\AppData\Local\Programs\YDesk`
3. **可按需关闭组件 3：** 如果你不想在资源管理器内加载任何注入模块，可在安装器中取消勾选 **「系统注入与交互增强组件」**。

### 安全边界与可逆承诺

- **仅限当前用户空间：** 程序安装在 `%LOCALAPPDATA%\Programs\YDesk`，个人配置与布局保存在 `%LOCALAPPDATA%\YDesk`。
- **不移动/不删除桌面文件：** 所有桌面文件均保留在原路径。
- **随时一键还原：** 任何时候按 `Ctrl+Alt+Shift+Q`、执行 `ydesk.exe --quit`，或运行 `ydesk-setup.exe --uninstall` 即可立即完整恢复 Windows 原生任务栏与桌面。

### 漏洞反馈

如发现安全漏洞，请通过 GitHub 仓库的 **Security → Report a vulnerability** 提交私密报告，避免在公开 Issue 中披露利用细节。
