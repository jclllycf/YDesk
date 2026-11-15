# R2: update the existing Control Center module and existing InputSwitcher rules only.
# No new modules, Explorer restart, settings reset, or unrelated styler edits.
param([ValidateSet('Preview','Apply','Rollback')][string]$Mode='Preview',[switch]$Elevated,
      [string]$BatchDirectory='.local/interaction-r2-2026-11-10',[switch]$SkipInputStyle)
$ErrorActionPreference='Stop'
$root=[IO.Path]::GetFullPath((Join-Path $PSScriptRoot '../..'))
$work=[IO.Path]::GetFullPath((Join-Path $root $BatchDirectory))
if(-not $work.StartsWith((Join-Path $root '.local\'),[StringComparison]::OrdinalIgnoreCase)){throw 'Batch must be inside project .local.'}
$journalPath=Join-Path $work 'surfaces-deployment.json'
$resultPath=Join-Path $work ('surfaces-'+$Mode.ToLower()+'-result.json')
$ccJournal=Join-Path $root '.local/control-center/install-journal.json'
$ccKey='SOFTWARE\Windhawk\Engine\Mods\local@ydesk-control-center'
$stylerKey='SOFTWARE\Windhawk\Engine\Mods\windows-11-taskbar-styler'
function Read-Value($path,$name) {
    $k=[Microsoft.Win32.Registry]::LocalMachine.OpenSubKey($path)
    if(-not $k){throw "Missing existing module key: $path"}
    try {
        if($k.GetValueNames() -notcontains $name){throw "Missing existing value: $name"}
        [pscustomobject]@{value=$k.GetValue($name);kind=$k.GetValueKind($name).ToString()}
    } finally {$k.Close()}
}
function Same($a,$b){$a.kind -eq $b.kind -and $a.value -ceq $b.value}
function Hash($path){(Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash}
function Plan {
    if((Read-Value $ccKey 'Disabled').value -ne 0 -or (Read-Value $stylerKey 'Disabled').value -ne 0){throw 'Existing modules must already be enabled.'}
    $latest=Get-Content -LiteralPath (Join-Path $root '.local/control-center/build/latest-local@ydesk-control-center.json') -Raw|ConvertFrom-Json
    $old=Get-Content -LiteralPath $ccJournal -Raw|ConvertFrom-Json
    if($old.stage -ne 'installed' -or (Read-Value $ccKey 'LibraryFileName').value -ne $old.library){throw 'Control Center journal does not match the installed module.'}
    if($old.library -notmatch '^local@ydesk-control-center_0\.3\.0_\d+\.dll$'){throw 'Unreviewed old lifecycle version; no hot update.'}
    $built=Join-Path $root ('.local/control-center/build/64/'+$latest.library)
    $source=Join-Path $root '.local/control-center/ydesk-control-center.wh.cpp'
    if((Hash $built) -ne $latest.sha256 -or (Hash $source) -ne $latest.sourceSha256){throw 'Build checksums do not match.'}
    $targets=((Get-Content -LiteralPath $source -TotalCount 20|Where-Object {$_ -match '^// @include\s+'}) -replace '^// @include\s+','') -join '|'
    if($targets -ne 'ShellHost.exe|ShellExperienceHost.exe'){throw 'Unexpected target scope.'}
    $changes=@()
    foreach($pair in @(@('LibraryFileName',$latest.library),@('Version',$latest.version),@('Include',$targets))){
        $before=Read-Value $ccKey $pair[0]; $after=[pscustomobject]@{value=$pair[1];kind='String'}
        if(-not (Same $before $after)){$changes += [pscustomobject]@{key=$ccKey;name=$pair[0];before=$before;after=$after}}
    }
    $profile=Get-Content -LiteralPath (Join-Path $root 'modules/control-center/shell-surfaces.json') -Raw|ConvertFrom-Json
    $rules=if($SkipInputStyle){@()}else{@(($profile.modules|Where-Object id -eq 'windows-11-taskbar-styler').controlStyles|Where-Object {$_.target -like '*InputSwitcher*'})}
    if(-not $SkipInputStyle -and $rules.Count -ne 4){throw 'Expected exactly four input-switcher rules.'}
    $settings=$stylerKey+'\Settings'
    $key=[Microsoft.Win32.Registry]::LocalMachine.OpenSubKey($settings)
    try {
        foreach($rule in $rules){
            $names=@($key.GetValueNames()|Where-Object {$_ -match '^controlStyles\[\d+\]\.target$' -and $key.GetValue($_) -ceq $rule.target})
            if($names.Count -ne 1){throw "Input selector missing or duplicated: $($rule.target)"}
            $prefix=$names[0] -replace '\.target$',''
            for($i=0;$i -lt $rule.styles.Count;$i++){
                $name="$prefix.styles[$i]"; $before=Read-Value $settings $name
                $after=[pscustomobject]@{value=[string]$rule.styles[$i];kind='String'}
                if(-not (Same $before $after)){$changes += [pscustomobject]@{key=$settings;name=$name;before=$before;after=$after}}
            }
        }
    } finally {$key.Close()}
    [pscustomobject]@{status='prepared';created=(Get-Date -Format o);changes=$changes;built=$built;builtHash=$latest.sha256;
      source=$source;sourceHash=$latest.sourceSha256;installedSource=$old.source;installedSourceHash=(Hash $old.source);
      destination=(Join-Path 'C:\ProgramData\Windhawk\Engine\Mods\64' $latest.library);library=$latest.library;
      previousLibrary=$old.library;ccJournalHash=(Hash $ccJournal);backup=(Join-Path $work ('surfaces-backup-'+(Get-Date -Format 'yyyyMMdd-HHmmss')))}
}
if($Mode -eq 'Preview'){Plan|ConvertTo-Json -Depth 8;return}
if(-not $Elevated){
    if($Mode -eq 'Apply'){
        if(Test-Path -LiteralPath $journalPath){throw 'A surfaces deployment journal already exists; inspect or roll it back first.'}
        $plan=Plan
        New-Item -ItemType Directory -Path $plan.backup -Force|Out-Null
        Copy-Item -LiteralPath $ccJournal -Destination (Join-Path $plan.backup 'install-journal.json')
        Copy-Item -LiteralPath $plan.installedSource -Destination (Join-Path $plan.backup 'control-center.wh.cpp')
        $plan|ConvertTo-Json -Depth 8|Set-Content -LiteralPath $journalPath -Encoding utf8
    }
    $hostExe=(Get-Process -Id $PID).Path
    $child=Start-Process -FilePath $hostExe -Verb RunAs -WindowStyle Hidden -PassThru -ArgumentList @('-NoProfile','-File',('"'+$PSCommandPath+'"'),'-Mode',$Mode,'-Elevated','-BatchDirectory',('"'+$BatchDirectory+'"'))
    $child.WaitForExit()
    if(-not (Test-Path -LiteralPath $resultPath)){throw 'No elevated result; UAC may have been declined.'}
    $result=Get-Content -LiteralPath $resultPath -Raw|ConvertFrom-Json
    $result|ConvertTo-Json -Depth 6
    if(-not $result.success){throw $result.error}
    return
}
$result=[ordered]@{mode=$Mode;success=$false;at=(Get-Date -Format o)}
try {
    $j=Get-Content -LiteralPath $journalPath -Raw|ConvertFrom-Json
    if($Mode -eq 'Apply'){
        if($j.status -ne 'prepared'){throw 'Deployment is not prepared.'}
        if((Hash $j.built) -ne $j.builtHash -or (Hash $j.source) -ne $j.sourceHash -or
           (Hash $j.installedSource) -ne $j.installedSourceHash -or (Hash $ccJournal) -ne $j.ccJournalHash){throw 'Build or installed source changed after preparation.'}
    } else {
        if($j.status -notin @('applied','applying')){throw 'Nothing applied to roll back.'}
        if((Hash (Join-Path $j.backup 'control-center.wh.cpp')) -ne $j.installedSourceHash){throw 'Backup source checksum mismatch.'}
        if((Hash $j.installedSource) -notin @($j.sourceHash,$j.installedSourceHash)){throw 'Installed module source changed; refusing rollback.'}
    }
    foreach($c in $j.changes){
        $actual=Read-Value $c.key $c.name
        if(-not (Same $actual $c.before) -and ($Mode -eq 'Apply' -or -not (Same $actual $c.after))){throw "Configuration conflict: $($c.name)"}
    }
    if($Mode -eq 'Apply'){
        $j.status='applying';$j|ConvertTo-Json -Depth 8|Set-Content -LiteralPath $journalPath -Encoding utf8
        Copy-Item -LiteralPath $j.built -Destination $j.destination
        Copy-Item -LiteralPath $j.source -Destination $j.installedSource -Force
    } else {Copy-Item -LiteralPath (Join-Path $j.backup 'control-center.wh.cpp') -Destination $j.installedSource -Force}
    foreach($c in $j.changes){
        $v=if($Mode -eq 'Apply'){$c.after}else{$c.before}
        $k=[Microsoft.Win32.Registry]::LocalMachine.OpenSubKey($c.key,$true)
        try {$k.SetValue($c.name,$v.value,[Microsoft.Win32.RegistryValueKind]$v.kind)}finally{$k.Close()}
    }
    foreach($path in @($j.changes | ForEach-Object {$_.key -replace '\\Settings$',''} | Select-Object -Unique)){
        $k=[Microsoft.Win32.Registry]::LocalMachine.OpenSubKey($path,$true)
        try{$k.SetValue('SettingsChangeTime',[int][DateTimeOffset]::UtcNow.ToUnixTimeSeconds(),'DWord')}finally{$k.Close()}
    }
    if($Mode -eq 'Apply'){
        $old=Get-Content -LiteralPath $ccJournal -Raw|ConvertFrom-Json
        $old.library=$j.library;$old.dll=$j.destination;$old.updated=Get-Date -Format o
        $old|ConvertTo-Json -Depth 8|Set-Content -LiteralPath $ccJournal -Encoding utf8
        $j.status='applied'
    } else {
        Copy-Item -LiteralPath (Join-Path $j.backup 'install-journal.json') -Destination $ccJournal -Force
        $j.status='rolled-back'
    }
    foreach($c in $j.changes){$want=if($Mode -eq 'Apply'){$c.after}else{$c.before};if(-not (Same (Read-Value $c.key $c.name) $want)){throw "Readback failed: $($c.name)"}}
    $j|ConvertTo-Json -Depth 8|Set-Content -LiteralPath $journalPath -Encoding utf8
    $result.success=$true;$result.library=$j.library;$result.changedFields=$j.changes.Count;$result.backup=$j.backup
} catch {$result.error=$_.Exception.Message}
$result|ConvertTo-Json -Depth 6|Set-Content -LiteralPath $resultPath -Encoding utf8
