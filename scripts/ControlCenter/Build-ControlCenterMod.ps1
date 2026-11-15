# Builds YDesk Control Center, a Windhawk mod for Windows' own Quick Settings (ShellHost.exe):
# YDesk's liquid glass and motion and a macOS-style look, every Windows function kept.
#
# Generates one .wh.cpp (Windhawk compiles single files) from
#   1. modules/control-center/mod/header.wh.cpp      metadata, readme, settings
#   2. native/ydesk/src glass engine                  inlined (#include "..." expanded once each),
#                                                     with YDESK_IN_WINDHAWK (log to Wh_Log)
#   3. upstream includes and theme structs            Windows 11 Notification Center Styler
#                                                     (m417z, GPL-3.0; modules/control-center/upstream)
#   4. modules/control-center/mod/theme.cpp           YDesk's look
#   5. upstream engine (its themes left out)          checked hooks, theme and lifecycle patches
#   6. modules/control-center/mod/glass.cpp           YDesk's glass and motion
# then compiles it with Windhawk's own toolchain and flags (scripts/NativeDock/Build-NativeDockMod.ps1)
# into .local/control-center/build. Nothing is installed.
# -EngineSource <dir>: take the inlined glass-engine headers from this folder instead of native/ydesk/src.
# The exe's headers change often (threads, counters) and a Windhawk mod inside the shell must not pick those up
# unseen: build the mod from a frozen, reviewed copy of the engine headers.
param([switch]$GenerateOnly, [string]$EngineSource, [string]$OutDir)
$ErrorActionPreference = 'Stop'
$root = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '../..'))
$modDir = Join-Path $root 'modules/control-center/mod'
$upstreamFile = Join-Path $root 'modules/control-center/upstream/windows-11-notification-center-styler.wh.cpp'
$ydeskSrc = if ($EngineSource) { [IO.Path]::GetFullPath($EngineSource) } else { Join-Path $root 'native/ydesk/src' }
$out = if ($OutDir) { [IO.Path]::GetFullPath($OutDir) } else { Join-Path $root '.local/control-center' }
$generated = Join-Path $out 'ydesk-control-center.wh.cpp'
New-Item -ItemType Directory -Force -Path $out | Out-Null

# --- 2. YDesk's glass engine, inlined -------------------------------------------------------
$seen = @{}
function Expand([string]$name) {
    if ($seen[$name]) { return @() }
    $seen[$name] = $true
    $path = Join-Path $ydeskSrc $name
    $lines = [IO.File]::ReadAllLines($path)
    $result = [Collections.Generic.List[string]]::new()
    $result.Add("// ---- native/ydesk/src/$name ----")
    foreach ($line in $lines) {
        if ($line -match '^\s*#pragma once') { continue }
        if ($line -match '^\s*#include "([^"]+)"') { foreach ($l in (Expand $Matches[1])) { $result.Add($l) }; continue }
        $result.Add($line)
    }
    return $result
}
$engineHeaders = 'log.h', 'strings.h', 'interop.h', 'gpu.h', 'glass.h', 'glass_field.h', 'behind_windows.h', 'wallpaper_source.h',
                 'liquid_glass.h', 'launchpad_material.h', 'adaptive_material.h', 'elastic_motion.h', 'frame_clock.h', 'glass_opening.h'
$ydesk = [Collections.Generic.List[string]]::new()
$ydesk.Add('#define YDESK_IN_WINDHAWK 1')
$ydesk.Add('#undef GetCurrentTime')
$ydesk.Add('#include <inspectable.h>  // (Windhawk includes windows.h lean; YDesk interop uses the ABI IInspectable)')
foreach ($h in $engineHeaders) { foreach ($l in (Expand $h)) { $ydesk.Add($l) } }

# --- 3/5. upstream, by markers (not line numbers) --------------------------------------------
$up = [IO.File]::ReadAllLines($upstreamFile)
function Index([string]$pattern, [int]$from = 0) {
    for ($i = $from; $i -lt $up.Count; $i++) { if ($up[$i] -match $pattern) { return $i } }
    throw "upstream marker not found: $pattern"
}
$includesStart = Index '^#include <xamlom\.h>'
$themesStart = Index '^const Theme g_theme'
$lastTheme = $themesStart
for ($i = $themesStart; $i -lt $up.Count; $i++) { if ($up[$i] -match '^const Theme g_theme') { $lastTheme = $i } }
$engineStart = (Index '^\}\};\s*$' $lastTheme) + 1
$engine = ($up[$engineStart..($up.Count - 1)] -join "`n")
function Patch([string]$text, [string]$find, [string]$replace, [string]$what) {
    $count = ([regex]::Matches($text, [regex]::Escape($find))).Count
    if ($count -ne 1) { throw "patch '$what': expected the text once upstream, found $count" }
    return $text.Replace($find, $replace)
}
$engine = Patch $engine 'ApplyCustomizations(elementId, frameworkElement, element.Type);' `
    "ApplyCustomizations(elementId, frameworkElement, element.Type);`n                    YDeskOnElementAdded(frameworkElement, element.Type);  // YDesk: glass and motion" 'element added'
$engine = Patch $engine "void UninitializeForCurrentThread() {" `
    "void UninitializeForCurrentThread() {`n    YDeskUninitializeForCurrentThread();  // YDesk: glass and motion first" 'uninitialize'
# YDesk's own init once the target process is known (Win+N placed at the top in ShellExperienceHost).
$engine = Patch $engine '    HMODULE user32Module =' "    YDeskModInit();  // YDesk: Win+N at the top`n    HMODULE user32Module =" 'mod init'
# Sync SendMessage teardown can destroy a retained Windows page inside an
# input-sync COM call. Both recorded crashes end at Host::~Host -> DeviceFlows.
# Keep upstream evidence intact; replace this one generated lifecycle helper.
$runStart = $engine.IndexOf('bool RunFromWindowThread(HWND hWnd,')
$runEnd = $engine.IndexOf('bool RunFromWindowThreadViaPostMessage(', $runStart)
if ($runStart -lt 0 -or $runEnd -lt 0) { throw 'Lifecycle helper markers missing.' }
$engine = $engine.Substring(0,$runStart) + @'
bool RunFromWindowThread(HWND hWnd, RunFromWindowThreadProc_t proc, PVOID parameter) {
    return ydeskcc::RunUiTask(hWnd, proc, parameter);
}

'@ + $engine.Substring($runEnd)
$themeChain = [regex]::Match($engine, '(?s)    const Theme\* theme = nullptr;\n.*?    Wh_FreeStringSetting\(themeName\);')
if (-not $themeChain.Success) { throw 'patch theme: upstream theme selection not found' }
$engine = $engine.Replace($themeChain.Value, "    const Theme* theme = wcscmp(themeName, L`"YDesk`") == 0 ? &g_themeYDesk : nullptr;  // YDesk's look`n    Wh_FreeStringSetting(themeName);")

# --- assemble ---------------------------------------------------------------------------------
$themeText = [IO.File]::ReadAllText((Join-Path $modDir 'theme.cpp'))
foreach ($target in [regex]::Matches($themeText, '(?:ThemeTargetStyles\{|YD_TILE_STATES\()L"([^"]+)"')) {
    foreach ($part in ($target.Groups[1].Value -split ' > ')) {
        $structuralPart = [regex]::Replace($part, '\[[^\]]*\]', '') # property comparisons may contain spaces
        if ($structuralPart -match '\s') { throw "Unsupported YDesk target syntax: $($target.Groups[1].Value). Use > * > for descendants." }
    }
}
$parts = @(
    [IO.File]::ReadAllText((Join-Path $modDir 'header.wh.cpp')),
    '// ===== YDesk glass engine (native/ydesk/src) =====',
    ($ydesk -join "`n"),
    '// ===== upstream: includes and theme structs (Windows 11 Notification Center Styler, m417z, GPL-3.0) =====',
    ($up[$includesStart..($themesStart - 1)] -join "`n"),
    $themeText,
    ([IO.File]::ReadAllText((Join-Path $modDir 'ui_dispatch.h')).Replace('#pragma once','')),
    "// ===== upstream engine (lines $($engineStart + 1)-$($up.Count) of v1.8), patched for YDesk hooks, theme and lifecycle =====",
    $engine,
    [IO.File]::ReadAllText((Join-Path $modDir 'glass.cpp'))
)
$text = ($parts -join "`n`n").Replace("`r`n", "`n")
[IO.File]::WriteAllText($generated, $text)
$lineCount = ([IO.File]::ReadAllLines($generated)).Count
"Generated $generated ($lineCount lines; upstream engine from line $($engineStart + 1), YDesk headers: $($seen.Keys.Count))"
if ($GenerateOnly) { return }

& (Join-Path $root 'scripts/NativeDock/Build-NativeDockMod.ps1') -Source $generated -LocalMod -OutDir (Join-Path $out 'build/64')
