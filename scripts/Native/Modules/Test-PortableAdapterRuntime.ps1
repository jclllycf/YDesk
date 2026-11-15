# Exercise the original portable controller while preserving the production
# installation. This is not an uninstall and never restarts Explorer.
param([string]$BatchDirectory='.local/unification-r20-2026-11-13',[switch]$SelectedFeatures)
$ErrorActionPreference='Stop'
. (Join-Path $PSScriptRoot 'PeMetadata.ps1')
$batch=Get-WorkspaceModuleOutput $BatchDirectory
$probe=Join-Path $batch 'candidate/runtime-probe.exe'
$own=Join-Path $batch 'candidate/Runtimes/Windhawk'
$original=Join-Path $env:ProgramFiles 'Windhawk/windhawk.exe'
if(-not(Test-Path -LiteralPath $probe)){throw 'Build the native probe first'}
$service=Get-Service -Name Windhawk
if($service.Status -ne 'Running'){throw 'This test expects the existing production service running'}
foreach($ini in Get-ChildItem -LiteralPath (Join-Path $own 'Data/Engine/Mods') -Filter '*.ini'){
    if((Get-Content -LiteralPath $ini.FullName -Raw) -notmatch '(?m)^Disabled=1\s*$'){throw 'All test adapters must start disabled'}
}
$record=[ordered]@{startedUtc=[DateTime]::UtcNow.ToString('o');originalServiceStatus=[string]$service.Status;
    originalServiceStartType=[string]$service.StartType;status='preparing';ownStarted=$false;ownStopped=$false;productionRestored=$false}
$prefix=if($SelectedFeatures){'portable-selected-features'}else{'portable-adapter-runtime'}
$journal=Join-Path $batch ($prefix+'-test.json')
function SaveJournal {$record|ConvertTo-Json -Depth 5|Set-Content -LiteralPath $journal -Encoding utf8}
function OfficialElevated([string[]]$Arguments){
    $process=Start-Process -FilePath $original -ArgumentList $Arguments -Verb RunAs -WindowStyle Hidden -PassThru
    if(-not $process.WaitForExit(45000)){throw 'Official service action did not finish; no process was killed'}
    if($process.ExitCode -ne 0){throw ('Official service action failed: '+$process.ExitCode)}
}
$paused=$false
SaveJournal
try {
    $record.status='awaiting-windows-uac-to-pause';SaveJournal
    OfficialElevated @('-exit','-wait','-timeout','30000')
    $paused=(Get-Service Windhawk).Status -eq 'Stopped'
    if(-not $paused){throw 'Original service did not stop'}
    $record.status='testing-owned-portable-runtime';SaveJournal
    if($SelectedFeatures){
        $record.selectedFeatures=@()
        foreach($ini in Get-ChildItem -LiteralPath (Join-Path $own 'Data/Engine/Mods') -Filter '*.ini'){
            $id=$ini.BaseName
            $saved=Get-ItemProperty -LiteralPath ('Registry::HKEY_LOCAL_MACHINE\Software\Windhawk\Engine\Mods\'+$id)
            if(-not $saved.Disabled){
                & $probe ('enable:'+$id) | Out-Null
                if($LASTEXITCODE -ne 0){throw ('Selected adapter failed: '+$id+' code='+$LASTEXITCODE)}
                $record.selectedFeatures+= $id
            }
        }
    }
    & $probe start-adapters | Set-Content -LiteralPath (Join-Path $batch 'portable-adapter-start.txt')
    if($LASTEXITCODE -ne 0){throw ('Portable runtime failed to start: '+$LASTEXITCODE)}
    $record.ownStarted=$true;SaveJournal
    Start-Sleep -Seconds 3
    if($SelectedFeatures){
        Start-Sleep -Seconds 12
        $record.moduleObservations=@(Get-Process -Name chrome,explorer,ShellHost,ShellExperienceHost,StartMenuExperienceHost -ErrorAction SilentlyContinue | ForEach-Object {
            $p=$_
            try {
                foreach($m in $p.Modules){
                    if($m.FileName.StartsWith($own+'\',[StringComparison]::OrdinalIgnoreCase)){
                        [pscustomobject]@{host=$p.ProcessName;pid=$p.Id;module=[IO.Path]::GetRelativePath($own,$m.FileName)}
                    }
                }
            }catch{[pscustomobject]@{host=$p.ProcessName;pid=$p.Id;inspectionError=$_.Exception.Message}}
        })
    }
    & $probe status | Set-Content -LiteralPath (Join-Path $batch 'portable-adapter-status.txt')
    & $probe stop-adapters | Set-Content -LiteralPath (Join-Path $batch 'portable-adapter-stop.txt')
    if($LASTEXITCODE -ne 0){throw ('Portable runtime failed to stop: '+$LASTEXITCODE)}
    $record.ownStopped=$true;$record.status='portable-lifecycle-passed'
} catch {
    $record.status='test-failed';$record.error=$_.Exception.Message
} finally {
    if($paused){
        if(-not $record.ownStopped){& $probe stop-adapters | Out-Null}
        if($SelectedFeatures){
            foreach($id in $record.selectedFeatures){& $probe ('disable:'+$id) | Out-Null}
        }
        $record.statusBeforeRestore=$record.status;$record.status='awaiting-windows-uac-to-restore';SaveJournal
        try {
            OfficialElevated @('-service-start')
            $service=Get-Service Windhawk
            $service.WaitForStatus('Running',[TimeSpan]::FromSeconds(30))
            $record.productionRestored=$true;$record.status=$record.statusBeforeRestore
        } catch {$record.status='production-restore-required';$record.restoreError=$_.Exception.Message}
    }
    $record.finishedUtc=[DateTime]::UtcNow.ToString('o');SaveJournal
}
$record|ConvertTo-Json -Depth 5
if(-not $record.ownStarted -or -not $record.ownStopped -or -not $record.productionRestored){throw 'Runtime test incomplete; inspect journal'}
