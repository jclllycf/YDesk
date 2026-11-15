# Upstream: Windows 11 Notification Center Styler

- File: `windows-11-notification-center-styler.wh.cpp`, version 1.8, by m417z (Michael Maltsev).
- Source: https://github.com/ramensoftware/windhawk-mods (mods/windows-11-notification-center-styler.wh.cpp); development at https://github.com/m417z/my-windhawk-mods.
- License: GNU General Public License v3.0 (stated in the file's header). YDesk's mod built from it (`../mod`, `scripts/ControlCenter/Build-ControlCenterMod.ps1`) is therefore GPL-3.0 as well.
- Copied unchanged on 2026-11-06 from the user's installed Windhawk (`C:\ProgramData\Windhawk\ModsSource`), sha256 `16E43B8891C2680854476485300807E66BCEBAEFD20494E62E146E476D0628D6`.
- YDesk uses its engine (XAML tree watching, rule matching and applying, visual states, resource variables); its built-in themes are left out. The build script records the element-added, cleanup, theme-selection and lifecycle-dispatch patches. On 2026-11-07 the generated lifecycle helper was changed to posted owner-thread work; this original upstream file remains unchanged. See `docs/PANEL_LIFECYCLE_AND_STYLE_2026-11-07.md`.
