# Deploy the executable and its retained original runtimes as one reversible
# local product update. No Explorer restart, file cleanup or provider uninstall.
param(
 [ValidateSet('Preview','Apply','Rollback')][string]$Mode='Preview',
 [string]$BatchDirectory='.local/unification-r21-2026-11-13',
 [string]$RuntimeSource='.local/unification-r20-2026-11-13/candidate',
 [Parameter(Mandatory)][string]$CandidateSha256
)
$ErrorActionPreference='Stop'
$project=[IO.Path]::GetFullPath((Join-Path $PSScriptRoot '../..'))
$batch=[IO.Path]::GetFullPath((Join-Path $project $BatchDirectory))
$source=[IO.Path]::GetFullPath((Join-Path $project $RuntimeSource))
foreach($p in $batch,$source){if(-not $p.StartsWith((Join-Path $project '.local\'),[StringComparison]::OrdinalIgnoreCase)){throw 'Workspace batch required'}}
$install=Join-Path $env:LOCALAPPDATA 'Programs/YDesk'
$exe=Join-Path $install 'ydesk.exe'
$data=Join-Path $env:LOCALAPPDATA 'YDesk'
$candidate=Join-Path $batch 'candidate/ydesk.exe'
$journal=Join-Path $batch 'integrated-deployment.json'
$backup=Join-Path $batch 'integration-backup'
$powerData=Join-Path $env:LOCALAPPDATA 'Microsoft/PowerToys/settings.json'
$originalPower='D:\AI\Apps\PowerToys'
$originalAdapter=Join-Path $env:ProgramFiles 'Windhawk/windhawk.exe'
$probe=Join-Path $source 'runtime-probe.exe'
function Hash([string]$Path){if(Test-Path -LiteralPath $Path){(Get-FileHash -LiteralPath $Path).Hash}else{$null}}
function Save {$script:record|ConvertTo-Json -Depth 12|Set-Content -LiteralPath $journal -Encoding utf8}
function Owned([string]$Directory){@(Get-CimInstance Win32_Process | Where-Object {$_.ExecutablePath -and $_.ExecutablePath.StartsWith($Directory+'\',[StringComparison]::OrdinalIgnoreCase)})}
function StopYDesk {
 $owned=@(Get-CimInstance Win32_Process -Filter "Name='ydesk.exe'"|Where-Object ExecutablePath -eq $exe)
 & $exe --quit
 foreach($p in $owned){$live=Get-Process -Id $p.ProcessId -ErrorAction SilentlyContinue;if($live -and -not $live.WaitForExit(120000)){throw 'YDesk did not exit normally'}}
}
function OfficialAdapter([string[]]$Arguments){
 $p=Start-Process -FilePath $originalAdapter -ArgumentList $Arguments -Verb RunAs -WindowStyle Hidden -PassThru
 if(-not $p.WaitForExit(45000)){throw 'Official service action timed out'}
 if($p.ExitCode -ne 0){throw ('Official service action failed: '+$p.ExitCode)}
}
function WaitService([string]$Status){(Get-Service Windhawk).WaitForStatus($Status,[TimeSpan]::FromSeconds(30))}
Add-Type -TypeDefinition @'
using System; using System.Runtime.InteropServices;
public static class YDeskDeployIni {
 [DllImport("kernel32",CharSet=CharSet.Unicode,SetLastError=true)]
 public static extern bool WritePrivateProfileString(string section,string key,string value,string path);
}
'@
function PutIni([string]$File,[string]$Section,[string]$Key,[string]$Value){if(-not [YDeskDeployIni]::WritePrivateProfileString($Section,$Key,$Value,$File)){throw ('INI write failed: '+$Key)}}
$packageSpecs=@(
 @{name='Microsoft.PowerToys.SparseApp';relative='PowerToysSparse.msix';directory='WinUI3Apps'},
 @{name='Microsoft.PowerToys.FileLocksmithContextMenu';relative='WinUI3Apps/FileLocksmithContextMenuPackage.msix';directory='WinUI3Apps'},
 @{name='Microsoft.PowerToys.ImageResizerContextMenu';relative='WinUI3Apps/ImageResizerContextMenuPackage.msix';directory='WinUI3Apps'},
 @{name='Microsoft.PowerToys.PowerRenameContextMenu';relative='WinUI3Apps/PowerRenameContextMenuPackage.msix';directory='WinUI3Apps'},
 @{name='Microsoft.PowerToys.NewPlusContextMenu';relative='WinUI3Apps/NewPlusPackage.msix';directory='WinUI3Apps'}
)
function RebindPackage($Spec,[string]$Root){
 $package=Join-Path $Root $Spec.relative
 if(-not(Test-Path -LiteralPath $package)){throw ('Missing original signed package: '+$package)}
 $existing=@(Get-AppxPackage -Name $Spec.name)
 foreach($p in $existing){Remove-AppxPackage -Package $p.PackageFullName -ErrorAction Stop}
 # Original signed sparse package + original external executable layout.
 Add-AppxPackage -Path $package -ExternalLocation (Join-Path $Root $Spec.directory) -ErrorAction Stop
 if(-not(Get-AppxPackage -Name $Spec.name)){throw ('Package not registered: '+$Spec.name)}
}
function Restore {
 StopYDesk
 foreach($spec in $packageSpecs){RebindPackage $spec $originalPower}
 Copy-Item -LiteralPath (Join-Path $backup 'ydesk.exe') -Destination $exe -Force
 foreach($name in 'settings.ini','install.json'){
  $saved=Join-Path $backup $name
  if(Test-Path -LiteralPath $saved){Copy-Item -LiteralPath $saved -Destination (Join-Path $data $name) -Force}
 }
 Copy-Item -LiteralPath (Join-Path $backup 'powertoys-settings.json') -Destination $powerData -Force
 if($script:record.originalServiceStartType -eq 'Automatic'){
  # Start via the original controller; restore its original start type too.
  $restoreScript=Join-Path $batch 'restore-original-service.ps1'
  Set-Content -LiteralPath $restoreScript -Encoding utf8 -Value "Set-Service -Name Windhawk -StartupType Automatic`nStart-Service -Name Windhawk"
  $p=Start-Process -FilePath 'powershell.exe' -ArgumentList @('-NoProfile','-WindowStyle','Hidden','-File',('"'+$restoreScript+'"')) -Verb RunAs -WindowStyle Hidden -PassThru
  if(-not $p.WaitForExit(45000) -or $p.ExitCode -ne 0){throw 'Service restoration failed'}
 }else{OfficialAdapter @('-service-start')}
 if($script:record.originalPowerRunning){Start-Process -FilePath (Join-Path $originalPower 'PowerToys.exe') -WindowStyle Hidden}
 Start-Process -FilePath $exe -WindowStyle Hidden
 $script:record.status='rolled-back';Save
}
if($Mode -eq 'Preview'){
 [ordered]@{candidateHash=(Hash $candidate);expectedHash=$CandidateSha256;runtimeSource=$source;install=$install;
 changes=@('YDesk executable and owned Runtimes','runtime.manage=1','original Windhawk service Manual/Stopped','signed sparse package external locations','original PowerToys automatic updates off');
 preserves=@('desktop files','pins','Apps layout','original provider installations','original module settings');rollback=$journal}|ConvertTo-Json -Depth 5
 return
}
if($Mode -eq 'Rollback'){
 $script:record=Get-Content -LiteralPath $journal -Raw|ConvertFrom-Json -AsHashtable
 if((Hash $exe) -ne $script:record.candidateHash){throw 'Installed application changed; inspect before rollback'}
 Restore;return
}
if(Test-Path -LiteralPath $journal){throw 'Deployment already has a journal'}
if((Hash $candidate) -ne $CandidateSha256){throw 'Candidate hash mismatch'}
if(Test-Path -LiteralPath (Join-Path $install 'Runtimes')){throw 'An existing runtime deployment requires an explicit update migration'}
$settings=Get-Content -LiteralPath $powerData -Raw|ConvertFrom-Json
if($settings.startup){throw 'External PowerToys startup is enabled; resolve ownership before this deployment'}
$script:record=[ordered]@{status='preparing';startedUtc=[DateTime]::UtcNow.ToString('o');candidateHash=$CandidateSha256;
 previousHash=(Hash $exe);originalServiceStartType=[string](Get-Service Windhawk).StartType;
 originalPowerRunning=[bool](Get-CimInstance Win32_Process -Filter "Name='PowerToys.exe'"|Where-Object ExecutablePath -eq (Join-Path $originalPower 'PowerToys.exe'));
 packages=@();protected=@{};adapters=@()}
New-Item -ItemType Directory -Force -Path $backup|Out-Null
Copy-Item -LiteralPath $exe -Destination (Join-Path $backup 'ydesk.exe')
foreach($name in 'settings.ini','dock.tsv','launcher-layout.tsv','install.json'){
 $path=Join-Path $data $name
 if(Test-Path -LiteralPath $path){Copy-Item -LiteralPath $path -Destination (Join-Path $backup $name);$record.protected[$name]=Hash $path}
}
Copy-Item -LiteralPath $powerData -Destination (Join-Path $backup 'powertoys-settings.json')
foreach($spec in $packageSpecs){$record.packages+=@{name=$spec.name;originalPackage=@(Get-AppxPackage -Name $spec.name|Select-Object PackageFullName,InstallLocation)}}
Get-ScheduledTask | Where-Object {$_.TaskName -like 'YDesk-Startup-*'} | ForEach-Object {Export-ScheduledTask -TaskName $_.TaskName -TaskPath $_.TaskPath|Set-Content -LiteralPath (Join-Path $backup ($_.TaskName+'.xml')) -Encoding utf8}
Save
# All changed runtime files are under a new, owned child directory. Never /MIR
# the installation root, which can contain unrelated files.
& robocopy (Join-Path $source 'Runtimes') (Join-Path $install 'Runtimes') /E /COPY:DAT /DCOPY:T /R:1 /W:1 /XJ /MT:8 /NFL /NDL /NJH /NJS /NP|Out-Null
if($LASTEXITCODE -ge 8){throw 'Runtime deployment copy failed'}
Copy-Item -LiteralPath (Join-Path $source 'runtime-layout.json') -Destination (Join-Path $install 'runtime-layout.json')
$files=Get-Content -LiteralPath (Join-Path $source 'runtime-files.json') -Raw|ConvertFrom-Json
foreach($f in $files){
 # Portable INI preferences and engine writable caches legitimately change.
 if($f.path -match '\.ini$'){continue}
 if((Hash (Join-Path $install $f.path)) -ne $f.sha256){throw ('Runtime hash mismatch: '+$f.path)}
}
$record.status='runtime-copied-and-verified';Save
try {
 StopYDesk
 & $probe stop-external-power ($originalPower+'\')|Set-Content -LiteralPath (Join-Path $batch 'external-power-stop.txt')
 if($LASTEXITCODE -ne 0){throw ('Could not stop external PowerToys: '+$LASTEXITCODE)}
 & $probe stop-power|Set-Content -LiteralPath (Join-Path $batch 'last-staged-stop.txt')
 if($LASTEXITCODE -ne 0){throw ('Staged runtime did not stop: '+$LASTEXITCODE)}
 OfficialAdapter @('-service-stop','-also-no-autostart')
 WaitService 'Stopped'
 for($i=0;$i -lt 100 -and (Get-CimInstance Win32_Process -Filter "Name='windhawk.exe'");$i++){Start-Sleep -Milliseconds 100}
 if(Get-CimInstance Win32_Process -Filter "Name='windhawk.exe'"){throw 'External adapter controller still running'}
 $record.status='original-providers-stopped';Save
 foreach($ini in Get-ChildItem -LiteralPath (Join-Path $install 'Runtimes/Windhawk/Data/Engine/Mods') -Filter '*.ini'){
  $id=$ini.BaseName
  $saved=Get-ItemProperty -LiteralPath ('Registry::HKEY_LOCAL_MACHINE\Software\Windhawk\Engine\Mods\'+$id)
  $disabled=if($saved.Disabled){'1'}else{'0'}
  PutIni $ini.FullName 'Mod' 'Disabled' $disabled
  $record.adapters+=@{id=$id;enabled=($disabled -eq '0')}
 }
 foreach($spec in $packageSpecs){RebindPackage $spec (Join-Path $install 'Runtimes/PowerToys')}
 # Keep the original JSON bytes/layout except the explicit update-ownership bit.
 $raw=[IO.File]::ReadAllText($powerData)
 $raw=[regex]::Replace($raw,'("download_updates_automatically"\s*:\s*)true','$1false')
 [IO.File]::WriteAllText($powerData,$raw,[Text.UTF8Encoding]::new($false))
 PutIni (Join-Path $data 'settings.ini') 'runtime' 'manage' '1'
 Copy-Item -LiteralPath $candidate -Destination $exe -Force
 if((Hash $exe) -ne $CandidateSha256){throw 'Installed executable hash mismatch'}
 $installMeta=Join-Path $data 'install.json'
 if(Test-Path -LiteralPath $installMeta){$meta=Get-Content -LiteralPath $installMeta -Raw|ConvertFrom-Json;$meta.sha256=$CandidateSha256;$meta.installedAt=Get-Date -Format o;$meta|ConvertTo-Json -Depth 15|Set-Content -LiteralPath $installMeta -Encoding utf8}
 foreach($name in 'dock.tsv','launcher-layout.tsv'){
  if($record.protected.Contains($name) -and (Hash (Join-Path $data $name)) -ne $record.protected[$name]){throw ('Protected layout changed: '+$name)}
 }
 $process=Start-Process -FilePath $exe -WindowStyle Hidden -PassThru
 Start-Sleep -Seconds 3
 if($process.HasExited){throw ('YDesk startup failed: '+$process.ExitCode)}
 $record.pid=$process.Id;$record.status='deployed-awaiting-live-validation';Save
}catch{
 $record.status='failed';$record.error=$_.Exception.Message;Save
 try{Restore}catch{$record.restoreError=$_.Exception.Message;Save}
 throw
}
$record|ConvertTo-Json -Depth 8
