# Authorized local repair: preserve other provider preferences, no provider restart.
param([ValidateSet('Preview','Apply','Rollback')][string]$Mode='Preview',
      [string]$BatchDirectory='.local/productivity-r7-2026-11-12')
$ErrorActionPreference='Stop'
$root=[IO.Path]::GetFullPath((Join-Path $PSScriptRoot '../..'))
$batch=[IO.Path]::GetFullPath((Join-Path $root $BatchDirectory))
if(-not $batch.StartsWith((Join-Path $root '.local/'),[StringComparison]::OrdinalIgnoreCase)){throw 'Batch must be in project .local.'}
$journal=Join-Path $batch 'provider-repair.json'
$provider=Join-Path $env:LOCALAPPDATA 'Microsoft/PowerToys'
$paths=@{QuickAccent=(Join-Path $provider 'QuickAccent/settings.json');GrabAndMove=(Join-Path $provider 'GrabAndMove/settings.json')}
$game='D:\Program Files (x86)\Steam\steamapps\common\tModLoader\dotnet\dotnet.exe'
$key='HKLM:\SOFTWARE\Windhawk\Engine\Mods\chrome-wheel-scroll-tabs'
function Add-GameExclusions([string]$existing) {
    $entries=[Collections.Generic.List[string]]::new()
    foreach($line in ($existing -split '\r?\n')) {if($line.Trim()){ $entries.Add($line.Trim()) }}
    foreach($entry in @('Terraria.exe',$game)){if($entries -notcontains $entry){$entries.Add($entry)}}
    return $entries -join "`n"
}
function Reload-GrabAndMove {
    try {
        $event=[Threading.EventWaitHandle]::OpenExisting('Local\PowerToysGrabAndMove-RefreshSettingsEvent-a7b3c1d2-4e5f-6a7b-8c9d-0e1f2a3b4c5d')
        try {if(-not $event.Set()){throw 'Refresh event failed'}} finally {$event.Dispose()}
        return 'reload-signalled'
    } catch [Threading.WaitHandleCannotBeOpenedException] {return 'provider-not-running'}
}
if($Mode -eq 'Rollback') {
    $j=Get-Content -LiteralPath $journal -Raw | ConvertFrom-Json
    foreach($file in $j.files){
        if((Get-FileHash -LiteralPath $file.path).Hash -ne $file.after){throw "Settings changed after repair: $($file.path)"}
        if((Get-FileHash -LiteralPath $file.backup).Hash -ne $file.before){throw 'Backup hash mismatch'}
    }
    $wheelNow=Get-ItemPropertyValue -LiteralPath $key -Name Disabled
    if($wheelNow -ne 0 -and $wheelNow -ne $j.wheel.Disabled){throw 'Browser wheel state changed after repair'}
    foreach($file in $j.files){Copy-Item -LiteralPath $file.backup -Destination $file.path}
    if($wheelNow -ne $j.wheel.Disabled){
        Set-ItemProperty -LiteralPath $key -Name Disabled -Value ([int]$j.wheel.Disabled)
        Set-ItemProperty -LiteralPath $key -Name SettingsChangeTime -Value ([int]$j.wheel.SettingsChangeTime)
    }
    $j.status='rolled-back';$j.reload=Reload-GrabAndMove
    $j|ConvertTo-Json -Depth 8|Set-Content -LiteralPath $journal -Encoding utf8
    $j; return
}
$accent=Get-Content -LiteralPath $paths.QuickAccent -Raw|ConvertFrom-Json
$grab=Get-Content -LiteralPath $paths.GrabAndMove -Raw|ConvertFrom-Json
$accent.properties.do_not_activate_on_game_mode=$true
$accent.properties.excluded_apps.value=Add-GameExclusions $accent.properties.excluded_apps.value
$grab.properties.doNotActivateOnGameMode.value=$true
$grab.properties.shouldAbsorbAlt.value=$false
$grab.properties.excluded_apps.value=Add-GameExclusions $grab.properties.excluded_apps.value
$grab.properties.excluded_apps_for_modifier.value=Add-GameExclusions $grab.properties.excluded_apps_for_modifier.value
$wheel=Get-ItemProperty -LiteralPath $key|Select-Object Disabled,SettingsChangeTime
if($Mode -eq 'Preview'){
    [ordered]@{mode=$Mode;QuickAccent=$accent;GrabAndMove=$grab;wheelBefore=$wheel;wheelAfter=0}|ConvertTo-Json -Depth 8
    return
}
if(Test-Path -LiteralPath $journal){throw 'Repair journal exists. Review before reapplying.'}
$backup=Join-Path $batch ('provider-repair-backup-'+(Get-Date -Format 'yyyyMMdd-HHmmss'))
New-Item -ItemType Directory -Force -Path $backup|Out-Null
$files=@()
foreach($name in $paths.Keys){
    $saved=Join-Path $backup ($name+'.json')
    Copy-Item -LiteralPath $paths[$name] -Destination $saved
    $files += [ordered]@{path=$paths[$name];backup=$saved;before=(Get-FileHash -LiteralPath $saved).Hash;after=$null}
}
$j=[ordered]@{status='backed-up';at=(Get-Date -Format o);files=$files;wheel=$wheel;reload=$null}
$j|ConvertTo-Json -Depth 8|Set-Content -LiteralPath $journal -Encoding utf8
foreach($file in $files){if((Get-FileHash -LiteralPath $file.path).Hash -ne $file.before){throw 'Concurrent provider settings change; repair stopped'}}
foreach($entry in @(@{path=$paths.QuickAccent;value=$accent},@{path=$paths.GrabAndMove;value=$grab})){
    [IO.File]::WriteAllText($entry.path,($entry.value|ConvertTo-Json -Depth 32 -Compress),[Text.UTF8Encoding]::new($false))
}
foreach($file in $files){$file.after=(Get-FileHash -LiteralPath $file.path).Hash}
$j.status='provider-settings-applied';$j.reload=Reload-GrabAndMove
$j|ConvertTo-Json -Depth 8|Set-Content -LiteralPath $journal -Encoding utf8
try {
    Set-ItemProperty -LiteralPath $key -Name Disabled -Value 0
    Set-ItemProperty -LiteralPath $key -Name SettingsChangeTime -Value ([int][DateTimeOffset]::UtcNow.ToUnixTimeSeconds())
    $j.status='applied-awaiting-game-review'
} catch {
    $j.status='provider-settings-applied-wheel-needs-admin'
}
$j|ConvertTo-Json -Depth 8|Set-Content -LiteralPath $journal -Encoding utf8
$j|ConvertTo-Json -Depth 8
