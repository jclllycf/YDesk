# Transitional blank visual base for the existing YDesk build.
# Keeps desktop files, wallpaper, installed tools and all original backups.
# Uses the already-installed Taskbar Styler ONLY to hide the native taskbar.
param([ValidateSet('Preview','Apply','Restore','ShowTaskbar')][string]$Mode='Preview',[switch]$Elevated)
$ErrorActionPreference='Stop'
$root=[IO.Path]::GetFullPath((Join-Path $PSScriptRoot '../..'))
$work=Join-Path $root '.local/clean-base-2026-11-06'
$journal=Join-Path $work 'transaction.json'
$mods='HKLM:\SOFTWARE\Windhawk\Engine\Mods'
$styler='windows-11-taskbar-styler'
function Read-Values([string]$path) {
    $key=Get-Item -LiteralPath $path
    @(foreach($name in $key.GetValueNames() | Sort-Object){[ordered]@{name=$name;kind=$key.GetValueKind($name).ToString();value=$key.GetValue($name)}})
}
function Canon($values) {
    $normalized=@(foreach($v in $values){[pscustomobject][ordered]@{name=[string]$v.name;kind=[string]$v.kind;value=$v.value}})
    ConvertTo-Json -InputObject @($normalized | Sort-Object name) -Depth 12 -Compress
}
function Write-Values([string]$path,$values) {
    $key=Get-Item -LiteralPath $path
    foreach($name in $key.GetValueNames()){Remove-ItemProperty -LiteralPath $path -Name $name}
    foreach($v in $values){New-ItemProperty -LiteralPath $path -Name $v.name -Value $v.value -PropertyType $v.kind -Force | Out-Null}
}
function Touch([string]$id) { New-ItemProperty -LiteralPath "$mods\$id" -Name SettingsChangeTime -Value ([int][DateTimeOffset]::UtcNow.ToUnixTimeSeconds()) -PropertyType DWord -Force | Out-Null }
$hidden=@(
    @{name='theme';kind='String';value=''},
    @{name='xamlDiagnosticsHandling';kind='String';value='alert'},
    @{name='clickThroughTaskbar';kind='DWord';value=1},
    @{name='controlStyles[0].target';kind='String';value='Taskbar.TaskbarFrame'},
    @{name='controlStyles[0].styles[0]';kind='String';value='Opacity=0'},
    @{name='controlStyles[0].styles[1]';kind='String';value='IsHitTestVisible=False'},
    @{name='controlStyles[1].target';kind='String';value='SystemTray.SystemTrayFrame'},
    @{name='controlStyles[1].styles[0]';kind='String';value='Opacity=0'},
    @{name='controlStyles[1].styles[1]';kind='String';value='IsHitTestVisible=False'},
    @{name='controlStyles[2].target';kind='String';value='Rectangle#BackgroundFill'},
    @{name='controlStyles[2].styles[0]';kind='String';value='Fill=Transparent'},
    @{name='controlStyles[3].target';kind='String';value='Rectangle#BackgroundStroke'},
    @{name='controlStyles[3].styles[0]';kind='String';value='Fill=Transparent'},
    @{name='styleConstants[0]';kind='String';value=''},
    @{name='themeResourceVariables[0]';kind='String';value=''}
)
if(-not(Test-Path -LiteralPath "$work\windhawk-before.reg")){throw 'Missing original registry snapshot.'}
if(-not(Test-Path -LiteralPath "$mods\$styler\Settings")){throw 'Existing Taskbar Styler is required for this transitional profile.'}
if($Mode -eq 'Preview') {
    [ordered]@{mode=$Mode;disable=@(Get-ChildItem $mods | Where-Object PSChildName -ne $styler | Select-Object -ExpandProperty PSChildName);keep=$styler;keepPurpose='Invisible click-through taskbar ONLY';icons='Already hidden; files untouched';wallpaper='Unchanged';ydesk='Existing verified build';recovery='Restore previous configuration or ShowTaskbar';snapshot=$work} | ConvertTo-Json -Depth 6
    return
}
$admin=([Security.Principal.WindowsPrincipal][Security.Principal.WindowsIdentity]::GetCurrent()).IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)
if(-not $admin) {
    if($Elevated){throw 'Elevation was not granted.'}
    $hostExe=(Get-Process -Id $PID).Path
    $child=Start-Process -FilePath $hostExe -Verb RunAs -WindowStyle Hidden -ArgumentList @('-NoProfile','-ExecutionPolicy','Bypass','-File',('"'+$PSCommandPath+'"'),'-Mode',$Mode,'-Elevated') -PassThru
    [ordered]@{elevationRequested=$true;pid=$child.Id;result=(Join-Path $work ($Mode.ToLower()+'-result.json'))} | ConvertTo-Json
    return
}
# Shell configuration API; no input simulation, Explorer restart or window automation.
Add-Type -TypeDefinition @'
using System; using System.Runtime.InteropServices;
public static class YBlankTaskbar {
 [StructLayout(LayoutKind.Sequential)] public struct RECT {public int L,T,R,B;}
 [StructLayout(LayoutKind.Sequential)] public struct ABD {public int size;public IntPtr hwnd;public uint message,edge;public RECT rect;public IntPtr param;}
 [DllImport("shell32.dll")] static extern UIntPtr SHAppBarMessage(uint msg,ref ABD data);
 [DllImport("user32.dll",CharSet=CharSet.Unicode)] static extern IntPtr FindWindow(string cls,string title);
 public static uint State(){var d=new ABD{size=Marshal.SizeOf<ABD>()};return (uint)SHAppBarMessage(4,ref d);}
 public static void SetState(uint state){var d=new ABD{size=Marshal.SizeOf<ABD>(),hwnd=FindWindow("Shell_TrayWnd",null),param=(IntPtr)state};SHAppBarMessage(10,ref d);}
}
'@
$result=[ordered]@{mode=$Mode;started=[DateTimeOffset]::Now.ToString('o');success=$false}
try {
    if($Mode -eq 'Apply') {
        if(Test-Path -LiteralPath $journal){throw 'A transaction exists; do not overwrite its before state.'}
        $before=@(Get-Content -LiteralPath "$work\mods-before.json" -Raw | ConvertFrom-Json)
        if((Get-ItemProperty 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Explorer\Advanced').HideIcons -ne 1){throw 'Desktop icon state changed; re-evaluate before applying.'}
        foreach($mod in $before){if((Get-ItemProperty "$mods\$($mod.id)").Disabled -ne $mod.disabled){throw "Mod changed since snapshot: $($mod.id)"}}
        $oldSettings=Read-Values "$mods\$styler\Settings"
        if((Canon $oldSettings) -ne (Canon ($before | Where-Object id -eq $styler).settings)){throw 'Taskbar style changed since snapshot.'}
        $j=[ordered]@{created=[DateTimeOffset]::Now.ToString('o');beforeDisabled=@($before | Select-Object id,disabled);beforeStyle=$oldSettings;appliedStyle=$hidden;beforeTaskbarState=[YBlankTaskbar]::State();appliedTaskbarState=1;stage='prepared'}
        $j | ConvertTo-Json -Depth 14 | Set-Content -LiteralPath $journal -Encoding utf8
        # Stop all visual/behavioral mods except the already-loaded hide adapter.
        foreach($mod in $before){if($mod.id -eq $styler){continue};New-ItemProperty -LiteralPath "$mods\$($mod.id)" -Name Disabled -Value 1 -PropertyType DWord -Force | Out-Null;Touch $mod.id}
        Write-Values "$mods\$styler\Settings" $hidden
        New-ItemProperty -LiteralPath "$mods\$styler" -Name Disabled -Value 0 -PropertyType DWord -Force | Out-Null
        Touch $styler
        [YBlankTaskbar]::SetState(1)
        if((Canon (Read-Values "$mods\$styler\Settings")) -ne (Canon $hidden)){throw 'Applied style readback mismatch.'}
        $j.stage='applied';$j | ConvertTo-Json -Depth 14 | Set-Content -LiteralPath $journal -Encoding utf8
    } elseif($Mode -eq 'Restore') {
        $j=Get-Content -LiteralPath $journal -Raw | ConvertFrom-Json
        # Check every field before restoring any; do not overwrite newer edits.
        if((Canon (Read-Values "$mods\$styler\Settings")) -ne (Canon $j.appliedStyle)){throw 'Newer taskbar settings exist; restore refused.'}
        foreach($mod in $j.beforeDisabled){$expected=if($mod.id -eq $styler -and $j.stage -ne 'emergency-visible'){0}else{1};if((Get-ItemProperty "$mods\$($mod.id)").Disabled -ne $expected){throw "Newer mod state exists: $($mod.id)"}}
        if([YBlankTaskbar]::State() -ne $j.appliedTaskbarState){throw 'Newer taskbar auto-hide state exists; restore refused.'}
        Write-Values "$mods\$styler\Settings" $j.beforeStyle
        foreach($mod in $j.beforeDisabled){New-ItemProperty -LiteralPath "$mods\$($mod.id)" -Name Disabled -Value ([int]$mod.disabled) -PropertyType DWord -Force | Out-Null;Touch $mod.id}
        [YBlankTaskbar]::SetState([uint32]$j.beforeTaskbarState)
        $j.stage='restored';$j | ConvertTo-Json -Depth 14 | Set-Content -LiteralPath $journal -Encoding utf8
    } else {
        # Emergency visibility only, not a factory reset and not an uninstall.
        New-ItemProperty -LiteralPath "$mods\$styler" -Name Disabled -Value 1 -PropertyType DWord -Force | Out-Null
        Touch $styler
        [YBlankTaskbar]::SetState(2)
        if(Test-Path -LiteralPath $journal){$j=Get-Content -LiteralPath $journal -Raw | ConvertFrom-Json;if($j.stage -in @('applied','emergency-visible')){$j.stage='emergency-visible';$j.appliedTaskbarState=2;$j | ConvertTo-Json -Depth 14 | Set-Content -LiteralPath $journal -Encoding utf8}}
    }
    $result.success=$true
    $result.taskbarState=[YBlankTaskbar]::State()
    $result.enabledMods=@(Get-ChildItem $mods | Where-Object { (Get-ItemProperty $_.PSPath).Disabled -eq 0 } | Select-Object -ExpandProperty PSChildName)
} catch {
    $result.error=$_.Exception.Message
    if($Mode -eq 'Apply' -and $j -and $j.stage -eq 'prepared') {
        try {
            $currentStyle=Canon (Read-Values "$mods\$styler\Settings")
            if($currentStyle -ne (Canon $j.beforeStyle) -and $currentStyle -ne (Canon $j.appliedStyle)){throw 'Partial/newer style needs explicit recovery from the saved snapshot.'}
            foreach($mod in $j.beforeDisabled){$now=(Get-ItemProperty "$mods\$($mod.id)").Disabled;$wanted=if($mod.id -eq $styler){0}else{1};if($now -ne $wanted -and $now -ne $mod.disabled){throw "Conflicting state for $($mod.id)"}}
            Write-Values "$mods\$styler\Settings" $j.beforeStyle
            foreach($mod in $j.beforeDisabled){New-ItemProperty -LiteralPath "$mods\$($mod.id)" -Name Disabled -Value ([int]$mod.disabled) -PropertyType DWord -Force | Out-Null;Touch $mod.id}
            [YBlankTaskbar]::SetState([uint32]$j.beforeTaskbarState)
            $j.stage='compensated';$j | ConvertTo-Json -Depth 14 | Set-Content -LiteralPath $journal -Encoding utf8
            $result.compensation='Previous configuration restored after failure.'
        } catch { $result.compensationError=$_.Exception.Message }
    }
}
$result.completed=[DateTimeOffset]::Now.ToString('o')
$result | ConvertTo-Json -Depth 8 | Set-Content -LiteralPath (Join-Path $work ($Mode.ToLower()+'-result.json')) -Encoding utf8
$result | ConvertTo-Json -Depth 8
if(-not $result.success){exit 1}
