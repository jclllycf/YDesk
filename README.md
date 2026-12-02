<div align="center">

# Your Desk (`YDesk`)

**An all-in-one optical liquid-glass desktop experience, launcher, status bar, and modular productivity suite for Windows 11.**

[English](README.md) · [简体中文](README_zh-CN.md) · [AI Agent Deploy](docs/AGENT_DEPLOY.md) · [Security & Defender Guide](SECURITY.md)

[![Release](https://img.shields.io/github/v/release/jclllycf/YDesk?style=flat-square&color=0A84FF)](https://github.com/jclllycf/YDesk/releases/latest)
[![Platform](https://img.shields.io/badge/platform-Windows%2011%20x64-0078D4?style=flat-square)](https://github.com/jclllycf/YDesk/releases/latest)
[![Language](https://img.shields.io/badge/built%20with-C%2B%2B20%20%7C%20DirectComposition-5C2D91?style=flat-square)](#building-from-source)
[![License](https://img.shields.io/badge/license-GPL--3.0-2EA043?style=flat-square)](LICENSE)

</div>

---

## Overview

**Your Desk (YDesk)** transforms Windows 11 into a cohesive, quiet, optical-glass desktop without replacing the Windows shell (`explorer.exe`) or requiring administrator privileges. Every surface—from the floating Dock and fullscreen Apps launcher to Windows' own Quick Settings, Notification Center, input panels, and volume flyout—shares one real-time refracting glass engine and one unified Settings app.

Everything YDesk touches is **per-user, modular, and 100% reversible**.

### Key Highlights

- **Real-Time Optical Liquid Glass Engine** — 6 selectable materials (**Optical Liquid / Bright / Soft** and **Jelly Clear / Volumetric / Frosted**), live behind-window backdrop sampling, automatic contrast adaptation for white/black text, and full Wallpaper Engine compatibility.
- **Floating Dock** — Smooth hover magnification, running indicators, window cycling, middle-click close / `Ctrl`+middle-click terminate, scroll-wheel volume control, jump lists, smart auto-shrink for maximized/fullscreen windows, and per-app icon plate styling.
- **Fullscreen Apps Launcher** — Instant ranked search (including Pinyin initials), drag-and-drop folders & collections, Steam library auto-discovery, desktop-file shelf integration, and background icon caching.
- **Top Status Bar & Clean Desktop** — Active app menu, system tray bridge with pinned icons, CPU/memory/network telemetry, Wi-Fi/volume/battery/clock, and a glass Desktop Files shelf that keeps your desktop tidy **without moving or deleting your original desktop files**.
- **Unified Windows Shell Glass** — Applies matching glass to Windows Quick Settings (`Win+A`), Notification Center (`Win+N`), IME candidate bar, Clipboard & Emoji panels (`Win+V`, `Win+.`), Voice Typing (`Win+H`), Tray Overflow, and Volume/Brightness OSD.
- **Ydesk Settings** — A dedicated native glass control center with sidebar navigation, instant search, live material switching, per-process memory overview, and one-click in-place GitHub Releases auto-updates.

---

## Modular Components (Choose What You Need)

Your Desk is split into **3 independent downloadable components**. All three are **checked by default (recommended)** in `YDesk-Setup`, and you can freely uncheck any optional component based on your setup—for example, skipping PowerToys if you already use standalone Microsoft PowerToys.

| # | Component | Default | Download Size | What's Included | When to Keep / Skip |
| :-: | :--- | :-: | :-: | :--- | :--- |
| **1** | **Core & Glass Beautification** (`YDesk-Core`) | **Required** | ~10 MB | Floating Dock, Fullscreen Apps, Status Bar, Custom Start Menu, Desktop Files Shelf, 6-material Optical Glass Engine, Windows Shell Panel Glass (`Win+A` / `Win+N` / IME / OSD / Tray), **Ydesk Settings**, native **Awake**, and **Window Arrangement** (snap & glide). | Always included — provides the complete YDesk visual & desktop shell experience. |
| **2** | **Curated PowerToys Suite** (`YDesk-PowerToys`) | **Checked** *(Optional)* | ~486 MB | Hand-picked Microsoft PowerToys tools integrated into Ydesk Settings with on-demand startup: **FancyZones**, **Peek**, **Color Picker**, **Command Palette**, **Text Extractor**, **Advanced Paste**, **Always On Top**, **Crop And Lock**, **Grab And Move**, **Find My Mouse**, **Mouse Highlighter**, **Quick Accent**, **Shortcut Guide**, **Screen Ruler**, **File Explorer Add-ons**, **PowerRename**, **Image Resizer**, **File Locksmith**, **New+**, **Environment Variables**, and **Registry Preview**. | **Uncheck if you already have Microsoft PowerToys installed** (Setup also auto-detects existing PowerToys and warns you) to save ~486 MB download / ~1.1 GB disk space and avoid duplicate hotkeys. |
| **3** | **System Injection & Shell Enhancements** (`YDesk-Inject`) | **Checked** *(Optional)* | ~7 MB | Lightweight, clean-room enhancements inspired by Windhawk mods: **Explorer Folder Sizes** (`filesizes`), **Modern Folder Picker** (`folderpicker`), **Resource Redirect** (`resredirect`), **Browser Tab Wheel Switching & Middle-Click Close**, and **Windows 11 Classic Context Menu**. | Keep checked for the full power-user workflow; **uncheck** if you prefer zero DLL injection into File Explorer or already manage these via Windhawk. |

---

## Quick Start & Installation

> **System Requirements:** Windows 11 (x64, Build 22621 / 23H2 / 24H2 / 25H2+), Direct3D 11 GPU. No administrator rights required.

### Option A: Modular GUI Installer (Recommended)

1. Download **`YDesk-Setup-v1.0.1.exe`** (~1.6 MB) from [**GitHub Releases**](https://github.com/jclllycf/YDesk/releases/latest).
2. Run `YDesk-Setup-v1.0.1.exe` and choose your interface language (**English** / **简体中文**).
3. **Select Components:** Review the 3 components (all 3 checked by default; uncheck **Curated PowerToys Suite** if you already have Microsoft PowerToys).
4. **Pick Download Folder & Add Windows Defender Exclusions (Important):**
   - Click **Browse…** to select any folder on any drive (for example `D:\YDesk-Downloads`) where Setup will download and verify the component archives.
   - Because YDesk attaches visual glass adapters to Windows panels and optionally injects Explorer enhancements, Windows Defender may false-positive quarantine files during download/extraction.
   - Click **Open Defender Exclusions** inside Setup (`windowsdefender://threatsettings` → **Exclusions → Add or remove exclusions → Folder**), then use Setup's one-click copy buttons to add **both** paths:
     1. Your chosen **Download Folder** (e.g., `D:\YDesk-Downloads`)
     2. The default **Install Folder**: `C:\Users\<YourUsername>\AppData\Local\Programs\YDesk`
5. Click **Download & Install Selected**. Setup downloads only your selected archives from GitHub Releases, verifies every **SHA-256** hash against `SHA256SUMS.txt`, installs per-user, configures AppContainer read permissions, and launches Your Desk automatically.

> **Offline Install:** You can also download `YDesk-Core-v1.0.1.zip` (and optionally `YDesk-PowerToys-v1.0.1.zip` / `YDesk-Inject-v1.0.1.zip`) manually into your chosen folder alongside `YDesk-Setup-v1.0.1.exe`; Setup automatically detects and deploys local archives offline.

> **FAQ — Why can't code signing alone stop Defender alerts?** Even commercially signed software (including EV certificates and Microsoft Trusted Signing) still triggers Windows Defender's **process-injection / behavioral heuristics** on new builds. See [SECURITY.md](SECURITY.md) for the full technical explanation and SHA-256 verification steps.

---

## Deploy with an AI Agent

Using **Claude Code**, **Codex**, **Antigravity**, **Cursor**, or another local AI agent? Copy the prompt below directly to your agent—it will audit your Windows 11 PC, detect existing PowerToys/Windhawk conflicts, guide your Defender exclusions safely, verify SHA-256 checksums, deploy YDesk, and auto-check/fix post-install health.

<details>
<summary><b>Click to expand copyable English AI Agent Deployment Prompt</b> (Full bilingual playbook & CLI reference in <a href="docs/AGENT_DEPLOY.md">docs/AGENT_DEPLOY.md</a>)</summary>

```markdown
Please deploy the official release of Your Desk (YDesk) from https://github.com/jclllycf/YDesk on this Windows 11 PC, and automatically audit compatibility, software conflicts, Windows Defender readiness, and post-install health. Do NOT silently restart Explorer, move/delete desktop files, or silently change Defender settings without my consent:

1. Read-Only Compatibility Audit:
   - Check Windows 11 x64 build, displays/DPI, and free disk space (~1.5 GB with PowerToys, ~100 MB Core-only).
   - Detect existing Microsoft PowerToys (HKCU/HKLM Uninstall + PowerToys processes) and overlapping tools (Windhawk, ExplorerPatcher, StartAllBack, TranslucentTB, MyDockFinder, Wallpaper Engine).
   - Report findings and confirm my component choices (Core [required], PowerToys [recommended unless standalone PowerToys exists], Inject [recommended]) and my preferred download folder on any drive (e.g. D:\YDesk-Downloads).
2. Windows Defender Exclusions:
   - Show the exact expanded paths for BOTH (1) my chosen download folder and (2) %LOCALAPPDATA%\Programs\YDesk, and help me open windowsdefender://threatsettings to add both before downloading. Wait for my confirmation.
3. Verified Modular Install:
   - Fetch https://api.github.com/repos/jclllycf/YDesk/releases/latest, download YDesk-Setup-v*.exe and SHA256SUMS.txt into my download folder, and verify SHA-256 via Get-FileHash (abort on mismatch).
   - Run YDesk-Setup --dry-run "<DownloadDir>\plan.json" first, then run silent install with my chosen flags (--silent --lang en-US --download-dir "<DownloadDir>" [--no-powertoys] [--no-inject]).
4. Post-Install Verification & Auto-Repair:
   - Check %LOCALAPPDATA%\YDesk\install.json, modules-state.json, ydesk.log, and run ydesk.exe --providers to verify zero crashes/conflicts and confirm no DLLs were quarantined.
   - If shell glass is missing, re-run Grant-ShellPanelsAccess.ps1; if hotkeys conflict with standalone PowerToys/Windhawk, report them and offer to disable duplicates in settings.ini.
   - Summarize installed components, health status, and rollback commands (ydesk.exe --quit / ydesk-setup.exe --uninstall --silent).
```

</details>

---

## In-Place Updates, Safe Exit & Uninstall

- **In-Place Sync Updates:** Open **Ydesk Settings → General → Check for updates** (or run `YDesk-Setup` anytime). Updates replace binaries cleanly in place and preserve **100%** of your Dock pins, Apps collections, Start pins, status bar order, and `settings.ini`.
- **Instant Safe Exit:** Press **`Ctrl+Alt+Shift+Q`**, right-click the Dock → **Quit**, or run `"$env:LOCALAPPDATA\Programs\YDesk\ydesk.exe" --quit`. The native Windows taskbar and desktop return immediately.
- **Full Uninstall:** Launch **YDesk Setup & Updater** from the Start Menu and click **Uninstall & Restore Windows** (or run `ydesk-setup.exe --uninstall --silent`). User preferences in `%LOCALAPPDATA%\YDesk` are preserved safely unless you choose to remove them.

---

## Building from Source

### Prerequisites
- Windows 11 x64
- [llvm-mingw](https://github.com/mstorsjo/llvm-mingw) (Clang 20+ UCRT x86_64) placed in `.tools/llvm-mingw` (or on `PATH`)
- PowerShell 5.1 / PowerShell 7+

### Build Commands

```powershell
# Build core desktop shell (ydesk.exe + ShellPanels adapters)
.\scripts\Native\Build-YDesk.ps1

# Build standalone Ydesk Settings app (ydesk-settings.exe)
.\scripts\Native\Build-Settings.ps1

# Build modular bilingual Setup & Updater (ydesk-setup.exe)
.\scripts\Native\Build-Setup.ps1

# Build optional System Injection controller & mods (ydesk-inject.exe + ydmod-*.dll)
.\scripts\Native\Build-Inject.ps1

# Build Win+A / Win+N Control Center glass adapter (ydesk-control-center.dll)
.\scripts\ControlCenter\Build-ControlCenterStandalone.ps1

# Package modular GitHub Release artifacts (Setup, Core, PowerToys, Inject, Update + SHA256SUMS.txt)
.\scripts\Native\New-YDeskRelease.ps1 -Version 1.0.1
```

### Repository Structure

```text
.
├── native/
│   ├── ydesk/          # Core shell (Dock, Apps, Status Bar, Start, Glass Engine, Settings, Setup, Tests)
│   ├── inject/         # Optional shell adapter controller, MinHook mods & XAML visual taps
│   └── pt-host/        # PowerToys module host (ydesk-pt-host) & sparse MSIX package helper (ydesk-pkg)
├── modules/
│   └── control-center/ # Standalone Win+A / Win+N glass adapter (GPL-3.0)
├── scripts/
│   ├── Native/         # Build, install, startup optimization & modular release packaging scripts
│   └── ControlCenter/  # Control Center standalone build script
├── docs/
│   └── AGENT_DEPLOY.md # Bilingual AI Agent deployment playbook & Setup CLI reference
├── SECURITY.md         # Windows Defender exclusion guide, code signing FAQ & security policy
├── THIRD_PARTY_NOTICES.md
└── LICENSE             # GNU General Public License v3.0
```

---

## License & Acknowledgements

Your Desk (YDesk) is licensed under the **GNU General Public License v3.0** — see [LICENSE](LICENSE).

Special thanks to the open-source projects that inspired or contributed components to Your Desk:
- [Liquid Glass Studio](https://github.com/iyinchao/liquid-glass-studio) (MIT) — optical glass shader inspiration & HLSL port
- [Microsoft PowerToys](https://github.com/microsoft/PowerToys) (MIT) — optional curated productivity suite
- [Windows 11 Notification Center Styler](https://github.com/ramensoftware/windhawk-mods) by m417z (GPL-3.0) — Control Center adapter basis
- [MinHook](https://github.com/TsudaKageyu/minhook) (BSD-2-Clause) — API hooking library for optional shell enhancements

See [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md) for full license texts and attributions.
