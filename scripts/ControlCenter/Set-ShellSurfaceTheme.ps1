# Scoped YDesk styling for native input switcher/tray overflow and Search.
# Does not alter taskbar layout, native input handling, search providers or JS.
param([ValidateSet('Preview','Apply','Restore','Inspect')][string]$Mode='Preview',[switch]$Elevated)
$ErrorActionPreference='Stop'
$root=[IO.Path]::GetFullPath((Join-Path $PSScriptRoot '../..'))
$profile=Get-Content -LiteralPath (Join-Path $root 'modules/control-center/shell-surfaces.json') -Raw | ConvertFrom-Json
$work=Join-Path $root '.local/panels-2026-11-07'
$journal=Join-Path $work 'surface-theme-journal.json'
function ReadValues($key) { @(foreach($name in $key.GetValueNames()){[ordered]@{name=$name;kind=$key.GetValueKind($name).ToString();value=$key.GetValue($name,$null,[Microsoft.Win32.RegistryValueOptions]::DoNotExpandEnvironmentNames)}}) }
function Canon($values) { ConvertTo-Json -InputObject @($values | ForEach-Object {[pscustomobject]@{name=[string]$_.name;kind=[string]$_.kind;value=$_.value}} | Sort-Object name) -Depth 12 -Compress }
function WriteValues($key,$values) {
    foreach($name in $key.GetValueNames()){$key.DeleteValue($name)}
    foreach($v in $values){
        $kind=[Enum]::Parse([Microsoft.Win32.RegistryValueKind],[string]$v.kind)
        $value=$v.value
        switch($kind.ToString()){'DWord'{$value=[int]$value};'QWord'{$value=[long]$value};'Binary'{$value=[byte[]]$value};'MultiString'{$value=[string[]]$value}}
        $key.SetValue([string]$v.name,$value,$kind)
    }
}
function Expected($module,$before=@()) {
    $values=[Collections.Generic.List[object]]::new()
    foreach($v in $before){if($v.name -notmatch '^(theme$|webContentCustomJs$|controlStyles\[|webContentStyles\[|styleConstants\[|themeResourceVariables\[)'){$values.Add($v)}}
    $values.Add(@{name='theme';kind='String';value=''})
    $values.Add(@{name='webContentCustomJs';kind='String';value=''})
    foreach($group in 'controlStyles','webContentStyles') {
        $i=0;foreach($rule in $module.$group){
            if(-not $rule.target -or -not @($rule.styles).Count){throw 'Empty theme rule.'}
            if($group -eq 'controlStyles'){
                foreach($part in ($rule.target -split ' > ')){if($part -match '\s'){throw "Unsupported selector syntax: $($rule.target)"}}
                foreach($style in $rule.styles){if($style -match ':=(<.*)$'){[xml]$xml=$Matches[1]}}
            }
            $values.Add(@{name="${group}[$i].target";kind='String';value=[string]$rule.target})
            $j=0;foreach($style in $rule.styles){$values.Add(@{name="${group}[$i].styles[$j]";kind='String';value=[string]$style});$j++};$i++
        }
    }
    return $values.ToArray()
}
if($Mode -eq 'Preview') {
    $profile.modules | ForEach-Object {$validated=Expected $_;[pscustomobject]@{id=$_.id;xamlRules=@($_.controlStyles).Count;webRules=@($_.webContentStyles).Count;registryValues=@($validated).Count;validated='Selector syntax and brush XML; runtime appearance pending'}} | ConvertTo-Json
    return
}
New-Item -ItemType Directory -Force -Path $work | Out-Null
if(-not $Elevated){
    $started=[DateTimeOffset]::Now
    $hostExe=(Get-Process -Id $PID).Path
    $child=Start-Process -FilePath $hostExe -Verb RunAs -WindowStyle Hidden -Wait -PassThru -ArgumentList @('-NoProfile','-ExecutionPolicy','Bypass','-File',('"'+$PSCommandPath+'"'),'-Mode',$Mode,'-Elevated')
    $r=Get-Content -LiteralPath (Join-Path $work "surface-$($Mode.ToLower())-result.json") -Raw | ConvertFrom-Json
    if([DateTimeOffset]$r.started -lt $started){throw 'Stale elevated operation result.'}
    $r | ConvertTo-Json -Depth 8
    if($child.ExitCode -ne 0 -or -not $r.success){throw 'Theme operation failed; see journal/result.'}
    return
}
$result=[ordered]@{mode=$Mode;started=[DateTimeOffset]::Now.ToString('o');success=$false}
try {
    if($Mode -eq 'Apply') {
        if(Test-Path -LiteralPath $journal){throw 'Theme transaction already exists; do not overwrite baseline.'}
        $entries=@(foreach($module in $profile.modules){
            $path="SOFTWARE\Windhawk\Engine\Mods\$($module.id)"
            $k=[Microsoft.Win32.Registry]::LocalMachine.OpenSubKey($path,$true)
            if(-not $k){throw "Required existing module absent: $($module.id)"}
            try {
                if([int]$k.GetValue('Disabled',0) -ne 1){throw "Module already active; re-evaluate conflict: $($module.id)"}
                $s=$k.OpenSubKey('Settings',$true)
                try {
                    if(([string]$s.GetValue('webContentCustomJs')).Length){throw 'Existing custom JS requires separate migration; not enabling it.'}
                    $before=ReadValues $s
                    [ordered]@{id=$module.id;path=$path;disabled=[int]$k.GetValue('Disabled',0);before=$before;applied=(Expected $module $before)}
                }finally{$s.Close()}
            }finally{$k.Close()}
        })
        $j=[ordered]@{stage='prepared';entries=$entries;created=[DateTimeOffset]::Now.ToString('o')}
        $j | ConvertTo-Json -Depth 14 | Set-Content -LiteralPath $journal -Encoding utf8
        $touched=[Collections.Generic.List[object]]::new()
        try { foreach($entry in $entries){
            $k=[Microsoft.Win32.Registry]::LocalMachine.OpenSubKey($entry.path,$true)
            try {
                $s=$k.OpenSubKey('Settings',$true)
                try {
                    if((Canon (ReadValues $s)) -ne (Canon $entry.before) -or [int]$k.GetValue('Disabled',0) -ne $entry.disabled){throw "Concurrent edit: $($entry.id)"}
                    $touched.Add($entry)
                    WriteValues $s $entry.applied
                    if((Canon (ReadValues $s)) -ne (Canon $entry.applied)){throw 'Settings readback mismatch.'}
                }finally{$s.Close()}
                $k.SetValue('SettingsChangeTime',[int][DateTimeOffset]::UtcNow.ToUnixTimeSeconds(),'DWord')
                $k.SetValue('Disabled',0,'DWord')
            }finally{$k.Close()}
        }}catch{
            $original=$_.Exception.Message
            $errors=@(foreach($entry in $touched){
                try{$k=[Microsoft.Win32.Registry]::LocalMachine.OpenSubKey($entry.path,$true);try{
                    $k.SetValue('Disabled',[int]$entry.disabled,'DWord');$s=$k.OpenSubKey('Settings',$true)
                    try{WriteValues $s $entry.before}finally{$s.Close()}
                    $k.SetValue('SettingsChangeTime',[int][DateTimeOffset]::UtcNow.ToUnixTimeSeconds(),'DWord')
                }finally{$k.Close()}}catch{$_.Exception.Message}
            })
            $j.stage=if($errors.Count){'rollback-incomplete'}else{'rolled-back'}
            $j['error']=$original;$j['rollbackErrors']=$errors
            $j | ConvertTo-Json -Depth 14 | Set-Content -LiteralPath $journal -Encoding utf8
            throw $original
        }
        $j.stage='applied'
        $j | ConvertTo-Json -Depth 14 | Set-Content -LiteralPath $journal -Encoding utf8
    } elseif($Mode -eq 'Restore') {
        $j=Get-Content -LiteralPath $journal -Raw | ConvertFrom-Json
        if($j.stage -ne 'applied'){throw "Nothing safely restorable: $($j.stage)"}
        foreach($entry in $j.entries){
            $k=[Microsoft.Win32.Registry]::LocalMachine.OpenSubKey($entry.path,$false)
            try {$s=$k.OpenSubKey('Settings');try{if((Canon (ReadValues $s)) -ne (Canon $entry.applied) -or [int]$k.GetValue('Disabled',0) -ne 0){throw "Newer settings exist: $($entry.id)"}}finally{$s.Close()}}finally{$k.Close()}
        }
        foreach($entry in $j.entries){
            $k=[Microsoft.Win32.Registry]::LocalMachine.OpenSubKey($entry.path,$true)
            try{$k.SetValue('Disabled',[int]$entry.disabled,'DWord');$s=$k.OpenSubKey('Settings',$true);try{WriteValues $s $entry.before}finally{$s.Close()};$k.SetValue('SettingsChangeTime',[int][DateTimeOffset]::UtcNow.ToUnixTimeSeconds(),'DWord')}finally{$k.Close()}
        }
        $j.stage='restored';$j | ConvertTo-Json -Depth 14 | Set-Content -LiteralPath $journal -Encoding utf8
    }
    $result.success=$true
    $result.runtime=@(foreach($name in 'ShellHost','ShellExperienceHost','SearchHost','explorer'){
        foreach($p in (Get-Process -Name $name -ErrorAction SilentlyContinue)){
            $loaded=@();$moduleError=$null
            try{$loaded=@($p.Modules | Where-Object {$_.ModuleName -match 'ydesk|styler'} | Select-Object -ExpandProperty FileName)}catch{$moduleError=$_.Exception.Message}
            [ordered]@{name=$name;id=$p.Id;started=$p.StartTime.ToString('o');responding=$p.Responding;modules=$loaded;moduleError=$moduleError}
        }
    })
}catch{$result.error=$_.Exception.Message}
$result.completed=[DateTimeOffset]::Now.ToString('o')
$result | ConvertTo-Json -Depth 8 | Set-Content -LiteralPath (Join-Path $work "surface-$($Mode.ToLower())-result.json") -Encoding utf8
if(-not $result.success){exit 1}
