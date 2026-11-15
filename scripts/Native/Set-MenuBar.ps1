# YDesk menu bar, fully reversible (run elevated: Windhawk keeps its settings
# in HKLM). Needs, installed in Windhawk first (Windhawk > Explore > Install,
# so Windhawk itself builds and loads them): "Taskbar on top for Windows 11";
# optionally "Taskbar height and icon size" and "Taskbar Clock Customization".
# -Apply journals the current state of everything it touches (the first time
# it sees it), then, per modules/menu-bar/y-menu-bar.json:
#   1. Taskbar on top: taskbar at the top (enabled), but not in Start and
#      Search, which keep opening from the bottom, above the dock,
#   2. Taskbar height: slim, like the macOS menu bar,
#   3. Taskbar Clock Customization: one compact line, no web content,
#   4. Taskbar Styler: only the system tray, on a clear bar,
#   5. Start Menu Styler and Notification Center Styler: LiquidGlass themes,
#   6. taskbar auto-hide off (the menu bar stays, like macOS).
# Running -Apply again (after a profile change or a newly installed mod)
# keeps the original journal. -Restore puts everything back from it.
param([switch]$Apply, [switch]$Restore)
$ErrorActionPreference = 'Stop'
$journalPath = Join-Path $env:LOCALAPPDATA 'YDesk\menu-bar.json'
$mods = 'HKLM:\SOFTWARE\Windhawk\Engine\Mods'
$ids = [ordered]@{
    onTop = 'taskbar-on-top'
    height = 'taskbar-icon-size'
    clock = 'taskbar-clock-customization'
    styler = 'windows-11-taskbar-styler'
    start = 'windows-11-start-menu-styler'
    notify = 'windows-11-notification-center-styler'
}
$optional = @('height', 'clock')
$profilePath = @((Join-Path $PSScriptRoot 'y-menu-bar.json'), (Join-Path $PSScriptRoot '..\..\modules\menu-bar\y-menu-bar.json')) |
    Where-Object { Test-Path -LiteralPath $_ } | Select-Object -First 1

Add-Type -TypeDefinition @'
using System; using System.Runtime.InteropServices;
public static class YDeskBar {
    [StructLayout(LayoutKind.Sequential)] public struct RECT { public int L, T, R, B; }
    [StructLayout(LayoutKind.Sequential)] public struct APPBARDATA { public int cbSize; public IntPtr hWnd; public uint msg; public uint edge; public RECT rc; public IntPtr lParam; }
    [DllImport("shell32.dll")] static extern UIntPtr SHAppBarMessage(uint msg, ref APPBARDATA data);
    [DllImport("user32.dll", CharSet = CharSet.Unicode)] static extern IntPtr FindWindow(string c, string t);
    public static bool AutoHide() { var d = new APPBARDATA { cbSize = Marshal.SizeOf(typeof(APPBARDATA)) }; return ((uint)SHAppBarMessage(4, ref d) & 1) != 0; }
    public static void SetAutoHide(bool on) {
        var d = new APPBARDATA { cbSize = Marshal.SizeOf(typeof(APPBARDATA)) };
        d.hWnd = FindWindow("Shell_TrayWnd", null);
        d.lParam = (IntPtr)(on ? 1 : 2);  // ABS_AUTOHIDE or ABS_ALWAYSONTOP
        SHAppBarMessage(10, ref d);       // ABM_SETSTATE
    }
}
'@

function Clear-HklmValues([string]$KeyPath) {
    $sub = (Get-Item -LiteralPath $KeyPath).Name -replace '^HKEY_LOCAL_MACHINE\\', ''
    $key = [Microsoft.Win32.Registry]::LocalMachine.OpenSubKey($sub, $true)
    try { foreach ($v in $key.GetValueNames()) { $key.DeleteValue($v) } } finally { $key.Close() }
}
function Read-Values([string]$KeyPath) {
    if (-not (Test-Path -LiteralPath $KeyPath)) { return @() }
    $k = Get-Item -LiteralPath $KeyPath
    @(foreach ($n in $k.GetValueNames()) { [ordered]@{ name = $n; kind = $k.GetValueKind($n).ToString(); value = $k.GetValue($n) } })
}
function Write-Values([string]$KeyPath, $Values) {
    New-Item -Path $KeyPath -Force | Out-Null
    Clear-HklmValues $KeyPath
    foreach ($p in $Values) { New-ItemProperty -Path $KeyPath -Name $p.name -Value $p.value -PropertyType $p.kind -Force | Out-Null }
}
function As-Values($Settings) {
    @(foreach ($p in $Settings.PSObject.Properties) {
        $value = $p.Value
        [ordered]@{ name = $p.Name; kind = $(if ($value -is [int] -or $value -is [long]) { 'DWord' } else { 'String' }); value = $value }
    })
}
function Touch([string]$Id) {
    New-ItemProperty -Path (Join-Path $mods $Id) -Name SettingsChangeTime -Value ([int][DateTimeOffset]::UtcNow.ToUnixTimeSeconds()) -PropertyType DWord -Force | Out-Null
}
function Installed([string]$Key) { Test-Path (Join-Path $mods $ids[$Key]) }
$admin = ([Security.Principal.WindowsPrincipal][Security.Principal.WindowsIdentity]::GetCurrent()).IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)

if ($Restore) {
    if (-not (Test-Path $journalPath)) { 'No menu-bar journal; nothing to restore.'; return }
    if (-not $admin) {
        Start-Process -FilePath (Get-Process -Id $PID).Path -Verb RunAs -ArgumentList @('-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', "`"$PSCommandPath`"", '-Restore') -Wait
        return
    }
    $j = Get-Content $journalPath -Raw | ConvertFrom-Json
    foreach ($p in $j.settings.PSObject.Properties) {
        if (-not (Installed $p.Name)) { continue }
        Write-Values (Join-Path $mods "$($ids[$p.Name])\Settings") @($p.Value)
        Touch $ids[$p.Name]
    }
    $onTopKey = Join-Path $mods $ids.onTop
    if (Test-Path $onTopKey) {
        New-ItemProperty -Path $onTopKey -Name Disabled -Value ([int]$j.onTopDisabled) -PropertyType DWord -Force | Out-Null
        if ($null -eq $j.onTopExcludeCustom) { Remove-ItemProperty -Path $onTopKey -Name ExcludeCustom -ErrorAction SilentlyContinue }
        else { New-ItemProperty -Path $onTopKey -Name ExcludeCustom -Value ([string]$j.onTopExcludeCustom) -PropertyType String -Force | Out-Null }
    }
    [YDeskBar]::SetAutoHide([bool]$j.autoHide)
    Rename-Item $journalPath ("menu-bar.restored-{0}.json" -f (Get-Date -Format 'yyyyMMdd-HHmmss'))
    'Restored: taskbar position and size, clock, Taskbar/Start/Notification Center Styler settings and auto-hide are as before.'
    return
}

$problems = @()
foreach ($key in $ids.Keys) { if ($optional -notcontains $key -and -not (Installed $key)) { $problems += "$($ids[$key]) is not installed in Windhawk." } }
if (-not $profilePath) { $problems += 'y-menu-bar.json not found.' }
"Menu bar change set:"
"  Taskbar on top -> enabled, taskbar at the top; Start and Search left out (they open from the bottom)"
"  Taskbar height -> slim menu bar" + $(if (Installed 'height') { '' } else { ' (skipped: Taskbar height and icon size is not installed)' })
"  Clock -> one compact line, no web content" + $(if (Installed 'clock') { '' } else { ' (skipped: Taskbar Clock Customization is not installed)' })
"  Taskbar Styler -> only the system tray, on a clear bar"
"  Start Menu Styler / Notification Center Styler -> LiquidGlass themes"
"  Taskbar auto-hide -> off (now: $([YDeskBar]::AutoHide()))"
"  (every value touched is journaled first: $journalPath)"
if ($problems) { 'BLOCKED:'; $problems | ForEach-Object { "  - $_" }; if ($Apply) { throw 'Preconditions failed; nothing was changed.' }; return }
if (-not $Apply) { 'Dry run only. Re-run elevated with -Apply.'; return }
if (-not $admin) { throw 'Run elevated (Windhawk settings live under HKLM).' }

# Journal: what each item was before YDesk first touched it.
$onTopKey = Join-Path $mods $ids.onTop
if (Test-Path $journalPath) {
    $journal = Get-Content $journalPath -Raw | ConvertFrom-Json
} else {
    $journal = [pscustomobject]@{
        createdAt = (Get-Date).ToString('s')
        autoHide = [YDeskBar]::AutoHide()
        onTopDisabled = [int](Get-ItemProperty $onTopKey).Disabled
        settings = [pscustomobject]@{}
    }
}
if (-not ($journal.PSObject.Properties.Name -contains 'onTopExcludeCustom')) {
    $journal | Add-Member -NotePropertyName onTopExcludeCustom -NotePropertyValue (Get-ItemProperty $onTopKey -Name ExcludeCustom -ErrorAction SilentlyContinue).ExcludeCustom
}
foreach ($key in $ids.Keys) {
    if ((Installed $key) -and -not ($journal.settings.PSObject.Properties.Name -contains $key)) {
        $journal.settings | Add-Member -NotePropertyName $key -NotePropertyValue (Read-Values (Join-Path $mods "$($ids[$key])\Settings"))
    }
}
New-Item -ItemType Directory -Force -Path (Split-Path $journalPath) | Out-Null
$journal | ConvertTo-Json -Depth 6 | Out-File -LiteralPath $journalPath -Encoding utf8

$menu = Get-Content -LiteralPath $profilePath -Raw -Encoding utf8 | ConvertFrom-Json
# Styler settings (theme, style constants, control styles), flattened like
# Windhawk stores them. A style marked "needs" only makes sense with that mod
# (the one-line clock styles would otherwise hide the native clock's date).
function Flatten-Styler([string]$Theme, $Rules, [Collections.IDictionary]$Extra) {
    $out = [ordered]@{ theme = $Theme }
    if ($Extra) { foreach ($k in $Extra.Keys) { $out[$k] = $Extra[$k] } }
    $constants = @($Rules.styleConstants | Where-Object { $_ })
    if (-not $constants) { $constants = @('') }
    for ($i = 0; $i -lt $constants.Count; $i++) { $out["styleConstants[$i]"] = [string]$constants[$i] }
    $controls = @($Rules.controlStyles | Where-Object { $_ -and (-not $_.needs -or (Installed $_.needs)) })
    for ($i = 0; $i -lt $controls.Count; $i++) {
        $out["controlStyles[$i].target"] = $controls[$i].target
        $styles = @($controls[$i].styles)
        for ($k = 0; $k -lt $styles.Count; $k++) { $out["controlStyles[$i].styles[$k]"] = $styles[$k] }
    }
    $variables = @($Rules.themeResourceVariables | Where-Object { $_ })
    for ($i = 0; $i -lt $variables.Count; $i++) { $out["themeResourceVariables[$i]"] = [string]$variables[$i] }
    for ($i = 0; $i -lt $Rules.webContentStyles.Count; $i++) {
        $out["webContentStyles[$i].target"] = [string]$Rules.webContentStyles[$i].target
        for ($k = 0; $k -lt $Rules.webContentStyles[$i].styles.Count; $k++) {
            $out["webContentStyles[$i].styles[$k]"] = [string]$Rules.webContentStyles[$i].styles[$k]
        }
    }
    $out
}
$s = $menu.styler
$styler = Flatten-Styler ([string]$s.theme) $s ([ordered]@{ xamlDiagnosticsHandling = [string]$s.xamlDiagnosticsHandling; clickThroughTaskbar = [int]$s.clickThroughTaskbar })
if (-not $styler.Contains('themeResourceVariables[0]')) { $styler['themeResourceVariables[0]'] = '' }
$startStyler = Flatten-Styler ([string]$menu.startMenuTheme) $menu.startMenuStyles $null
$notifyStyler = Flatten-Styler ([string]$menu.notificationCenterTheme) $menu.notificationCenterStyles $null

Write-Values (Join-Path $onTopKey 'Settings') (As-Values $menu.taskbarOnTop)
New-ItemProperty -Path $onTopKey -Name ExcludeCustom -Value ([string]$menu.taskbarOnTopExcludeCustom) -PropertyType String -Force | Out-Null
New-ItemProperty -Path $onTopKey -Name Disabled -Value 0 -PropertyType DWord -Force | Out-Null
if (Installed 'height') { Write-Values (Join-Path $mods "$($ids.height)\Settings") (As-Values $menu.taskbarHeight) }
if (Installed 'clock') { Write-Values (Join-Path $mods "$($ids.clock)\Settings") (As-Values $menu.clock) }
Write-Values (Join-Path $mods "$($ids.styler)\Settings") (As-Values ([pscustomobject]$styler))
Write-Values (Join-Path $mods "$($ids.start)\Settings") (As-Values ([pscustomobject]$startStyler))
Write-Values (Join-Path $mods "$($ids.notify)\Settings") (As-Values ([pscustomobject]$notifyStyler))
foreach ($key in $ids.Keys) { if (Installed $key) { Touch $ids[$key] } }
[YDeskBar]::SetAutoHide($false)
"Applied. Journal: $journalPath"
"Undo: Start menu > YDesk > Restore Windows taskbar and desktop (or this script with -Restore)."
