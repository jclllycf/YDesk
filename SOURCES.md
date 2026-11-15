# Sources, prior art, and rights notes

本页是研究入口，不代表确认任何项目可以直接复制使用。

## 对照软件和本地材料
- GlassBoard-Source: https://github.com/llm147369/GlassBoard-Source — 界面/行为参考。项目有源码和第三方 notices，但公开 README 未明确给予覆盖全部代码的统一再分发许可；需逐文件核验。
- GlassDesk source snapshot: https://github.com/everlosttime/glassdesk-open-source — 历史 Apache-2.0 与新增 PolyForm Noncommercial 的混合许可，严禁假定全部自由再发布。
- GlassDesk Plus: https://github.com/Li-Jiayang85/GlassDesk-Plus — 参考其历史衍生与交互。
- Mac Island & Dock 2.1: https://windhawk.net/mods/mac-island-dock — GPL-3.0，参考任务栏整合和动画；作者警告不能与多个 Dock/任务栏重排 Mod 并用。
- Windhawk mods repo: https://github.com/ramensoftware/windhawk-mods
- 本地实验历史：D:\Users\JCLXJ\Documents\AI Project\Open Source Contributions\Desktop-Glass-Lab
- 用户在 2026-11-01 对话提供两张真实桌面截图（聊天附件）；它们是视觉需求的证据，没有自动复制到本地项目。

## 官方技术资料
- Windhawk File Explorer Styler: https://windhawk.net/mods/windows-11-file-explorer-styler
- Windows 11 Explorer Style Guide: https://github.com/ramensoftware/windows-11-file-explorer-styling-guide
- Windows 11 Settings Styler: https://windhawksoftware.com/mods/windows-11-settings-styler/
- Microsoft Windows backdrop materials: https://learn.microsoft.com/en-us/windows/apps/develop/ui/materials
- Microsoft Mica: https://learn.microsoft.com/en-us/windows/apps/design/style/mica
- Microsoft Mica/Acrylic system backdrops: https://learn.microsoft.com/en-us/windows/apps/develop/ui/system-backdrops
- PowerToys: https://github.com/microsoft/PowerToys
- PowerToys Command Palette extensions: https://learn.microsoft.com/en-us/windows/powertoys/command-palette/extensibility-overview

## Browser-specific questions to research
- Supported Chrome themes and OS integration for Windows; Chromium itself owns tab bar and website rendering.
- Which DWM backdrop requests can affect just the window frame; which are incompatible with Chromium surfaces and hardware acceleration.
- Prefer native Chrome theme/extension, never require injecting into a browser process to modify security boundaries.
- Do not use browser UI extension to collect browsing history, credentials or user content.

## Licensing and independent implementation
- Research code behavior and document functional requirements, then write fresh implementation.
- Reverse engineering/REA permitted for legitimate learning and interoperability, subject to jurisdiction, EULA and technical protection; no circumventing security or lifting binary assets.
- Upstream acknowledgments and license declarations are mandatory wherever necessary; consult counsel before redistribution if unclear.
