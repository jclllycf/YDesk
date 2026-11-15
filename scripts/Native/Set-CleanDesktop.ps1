# Clean desktop for YDesk, fully reversible (run elevated: Windhawk keeps its
# settings in HKLM). -Apply journals the current state, then:
#   1. removes the earlier Quiet Glass taskbar mod/profile if present,
#   2. makes the Windows taskbar invisible and click-through (Taskbar Styler),
#   3. pauses Taskbar Background Helper (it would flash a blur strip),
#   4. sets the taskbar to auto-hide (YDesk's dock reserves its own space),
#   5. hides desktop icons (the "Show desktop icons" toggle; no file is moved).
# -Restore puts every one of those back from the journal.
param([switch]$Apply, [switch]$Restore)
$ErrorActionPreference = 'Stop'
$journalPath = Join-Path $env:LOCALAPPDATA 'YDesk\clean-desktop.json'
$mods = 'HKLM:\SOFTWARE\Windhawk\Engine\Mods'
$styler = Join-Path $mods 'windows-11-taskbar-styler'
$helper = Join-Path $mods 'taskbar-background-helper'
$quietDock = Join-Path $mods 'local@y-quiet-dock'

Add-Type -TypeDefinition @'
using System; using System.Text; using System.Runtime.InteropServices;
public static class YDeskShell {
    [StructLayout(LayoutKind.Sequential)] public struct RECT { public int L, T, R, B; }
    [StructLayout(LayoutKind.Sequential)] public struct APPBARDATA { public int cbSize; public IntPtr hWnd; public uint msg; public uint edge; public RECT rc; public IntPtr lParam; }
    [DllImport("shell32.dll")] static extern UIntPtr SHAppBarMessage(uint msg, ref APPBARDATA data);
    [DllImport("user32.dll", CharSet = CharSet.Unicode)] static extern IntPtr FindWindow(string c, string t);
    [DllImport("user32.dll", CharSet = CharSet.Unicode)] static extern IntPtr FindWindowEx(IntPtr p, IntPtr after, string c, string t);
    [DllImport("user32.dll")] static extern bool IsWindowVisible(IntPtr h);
    [DllImport("user32.dll")] static extern IntPtr SendMessage(IntPtr h, uint m, IntPtr w, IntPtr l);
    delegate bool EnumProc(IntPtr h, IntPtr l);
    [DllImport("user32.dll")] static extern bool EnumWindows(EnumProc p, IntPtr l);
    public static bool AutoHide() { var d = new APPBARDATA { cbSize = Marshal.SizeOf(typeof(APPBARDATA)) }; return ((uint)SHAppBarMessage(4, ref d) & 1) != 0; }
    public static void SetAutoHide(bool on) {
        var d = new APPBARDATA { cbSize = Marshal.SizeOf(typeof(APPBARDATA)) };
        d.hWnd = FindWindow("Shell_TrayWnd", null);
        d.lParam = (IntPtr)(on ? 1 : 2);  // ABS_AUTOHIDE or ABS_ALWAYSONTOP
        SHAppBarMessage(10, ref d);       // ABM_SETSTATE
    }
    static IntPtr DefView() {
        IntPtr found = IntPtr.Zero;
        EnumWindows((h, l) => { var v = FindWindowEx(h, IntPtr.Zero, "SHELLDLL_DefView", null); if (v != IntPtr.Zero) { found = v; return false; } return true; }, IntPtr.Zero);
        return found;
    }
    public static bool IconsVisible() { var v = DefView(); var list = FindWindowEx(v, IntPtr.Zero, "SysListView32", null); return list != IntPtr.Zero && IsWindowVisible(list); }
    // The desktop context menu's View > Show desktop icons command.
    public static void ToggleIcons() { SendMessage(DefView(), 0x0111, (IntPtr)0x7402, IntPtr.Zero); }
}
'@

function Clear-HklmValues([string]$KeyPath) {
    $sub = (Get-Item -LiteralPath $KeyPath).Name -replace '^HKEY_LOCAL_MACHINE\\', ''
    $key = [Microsoft.Win32.Registry]::LocalMachine.OpenSubKey($sub, $true)
    try { foreach ($v in $key.GetValueNames()) { $key.DeleteValue($v) } } finally { $key.Close() }
}
function Set-Values([string]$KeyPath, $Values) {
    foreach ($p in $Values) { New-ItemProperty -Path $KeyPath -Name $p.name -Value $p.value -PropertyType $p.kind -Force | Out-Null }
}
function Read-Values([string]$KeyPath) {
    $k = Get-Item -LiteralPath $KeyPath
    @(foreach ($n in $k.GetValueNames()) { [ordered]@{ name = $n; kind = $k.GetValueKind($n).ToString(); value = $k.GetValue($n) } })
}
function Touch([string]$ModKey) {
    New-ItemProperty -Path $ModKey -Name SettingsChangeTime -Value ([int][DateTimeOffset]::UtcNow.ToUnixTimeSeconds()) -PropertyType DWord -Force | Out-Null
}
$admin = ([Security.Principal.WindowsPrincipal][Security.Principal.WindowsIdentity]::GetCurrent()).IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)

if ($Restore) {
    if (-not (Test-Path $journalPath)) { throw "No journal at $journalPath; nothing to restore." }
    if (-not $admin) {
        Start-Process -FilePath (Get-Process -Id $PID).Path -Verb RunAs -ArgumentList @('-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', "`"$PSCommandPath`"", '-Restore') -Wait
        return
    }
    # The menu bar sits on top of the clean desktop: undo it first.
    $menuBar = Join-Path $PSScriptRoot 'Set-MenuBar.ps1'
    if ((Test-Path (Join-Path $env:LOCALAPPDATA 'YDesk\menu-bar.json')) -and (Test-Path $menuBar)) { & $menuBar -Restore | Out-Host }
    $menuBarMods = Join-Path $PSScriptRoot 'Install-MenuBarMods.ps1'
    if ((Test-Path (Join-Path $env:LOCALAPPDATA 'YDesk\menu-bar-mods.json')) -and (Test-Path $menuBarMods)) { & $menuBarMods -Restore | Out-Host }
    $j = Get-Content $journalPath -Raw | ConvertFrom-Json
    Clear-HklmValues (Join-Path $styler 'Settings')
    Set-Values (Join-Path $styler 'Settings') $j.stylerSettings
    Touch $styler
    if ($null -ne $j.helperDisabled) { New-ItemProperty -Path $helper -Name Disabled -Value ([int]$j.helperDisabled) -PropertyType DWord -Force | Out-Null; Touch $helper }
    [YDeskShell]::SetAutoHide([bool]$j.autoHide)
    if ([bool]$j.iconsVisible -and -not [YDeskShell]::IconsVisible()) { [YDeskShell]::ToggleIcons() }
    Rename-Item $journalPath ("clean-desktop.restored-{0}.json" -f (Get-Date -Format 'yyyyMMdd-HHmmss'))
    'Restored: Windows taskbar look and auto-hide, Background Helper and desktop icons are as before.'
    return
}

"Clean desktop change set:"
"  Taskbar Styler -> invisible, click-through taskbar (current settings journaled)"
"  Taskbar Background Helper -> paused"
"  Taskbar auto-hide -> on (now: $([YDeskShell]::AutoHide()))"
"  Desktop icons -> hidden (now visible: $([YDeskShell]::IconsVisible()))"
if (Test-Path $quietDock) { "  Earlier Quiet Glass mod (local@y-quiet-dock) -> removed first" }
if (-not $Apply) { 'Dry run only. Re-run elevated with -Apply.'; return }
if (-not $admin) { throw 'Run elevated (Windhawk settings live under HKLM).' }
if (Test-Path $journalPath) { throw "Already applied (journal $journalPath). Restore first." }

# 1. The earlier experiment goes first, through its own journaled restore.
if (Test-Path $quietDock) {
    $restoreDock = Join-Path $PSScriptRoot '..\NativeDock\Restore-NativeDock.ps1'
    if (-not (Test-Path $restoreDock)) { throw 'Restore-NativeDock.ps1 is needed to remove local@y-quiet-dock first.' }
    & $restoreDock -Force | Out-Host
}

$journal = [ordered]@{
    createdAt = (Get-Date).ToString('s')
    stylerSettings = Read-Values (Join-Path $styler 'Settings')
    helperDisabled = if (Test-Path $helper) { [int](Get-ItemProperty $helper).Disabled } else { $null }
    autoHide = [YDeskShell]::AutoHide()
    iconsVisible = [YDeskShell]::IconsVisible()
}
New-Item -ItemType Directory -Force -Path (Split-Path $journalPath) | Out-Null
$journal | ConvertTo-Json -Depth 5 | Out-File -LiteralPath $journalPath -Encoding utf8

# 2. Invisible, click-through taskbar (its buttons stay for UI Automation, which YDesk reads).
$hidden = @(
    @{ name = 'theme'; kind = 'String'; value = '' },
    @{ name = 'xamlDiagnosticsHandling'; kind = 'String'; value = 'alert' },
    @{ name = 'clickThroughTaskbar'; kind = 'DWord'; value = 1 },
    @{ name = 'controlStyles[0].target'; kind = 'String'; value = 'Taskbar.TaskbarFrame' },
    @{ name = 'controlStyles[0].styles[0]'; kind = 'String'; value = 'Opacity=0' },
    @{ name = 'controlStyles[0].styles[1]'; kind = 'String'; value = 'IsHitTestVisible=False' },
    @{ name = 'controlStyles[1].target'; kind = 'String'; value = 'SystemTray.SystemTrayFrame' },
    @{ name = 'controlStyles[1].styles[0]'; kind = 'String'; value = 'Opacity=0' },
    @{ name = 'controlStyles[1].styles[1]'; kind = 'String'; value = 'IsHitTestVisible=False' },
    @{ name = 'controlStyles[2].target'; kind = 'String'; value = 'Rectangle#BackgroundFill' },
    @{ name = 'controlStyles[2].styles[0]'; kind = 'String'; value = 'Fill=Transparent' },
    @{ name = 'controlStyles[3].target'; kind = 'String'; value = 'Rectangle#BackgroundStroke' },
    @{ name = 'controlStyles[3].styles[0]'; kind = 'String'; value = 'Fill=Transparent' },
    @{ name = 'styleConstants[0]'; kind = 'String'; value = '' },
    @{ name = 'themeResourceVariables[0]'; kind = 'String'; value = '' }
)
Clear-HklmValues (Join-Path $styler 'Settings')
Set-Values (Join-Path $styler 'Settings') $hidden
Touch $styler
# 3. Background Helper paused.
if (Test-Path $helper) { New-ItemProperty -Path $helper -Name Disabled -Value 1 -PropertyType DWord -Force | Out-Null; Touch $helper }
# 4 + 5. Auto-hide and desktop icons.
[YDeskShell]::SetAutoHide($true)
if ([YDeskShell]::IconsVisible()) { [YDeskShell]::ToggleIcons() }
"Applied. Journal: $journalPath"
"Undo: Start menu > YDesk > Restore Windows taskbar and desktop (or this script with -Restore)."
