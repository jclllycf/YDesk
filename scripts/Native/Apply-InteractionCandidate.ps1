# Narrow application-only update. No HKLM, Windhawk, Explorer restart, or settings migration.
param([ValidateSet('Preview','Apply','Rollback')][string]$Mode='Preview',
      [string]$BatchDirectory='.local/interaction-2026-11-09',
      [string]$CandidateSha256='240B6EB454DED48CF2ED64117C86B65E36CC19964F946BFE78E771128D338EC2')
$ErrorActionPreference='Stop'
$root=[IO.Path]::GetFullPath((Join-Path $PSScriptRoot '../..'))
$work=[IO.Path]::GetFullPath((Join-Path $root $BatchDirectory))
if(-not $work.StartsWith((Join-Path $root '.local\'),[StringComparison]::OrdinalIgnoreCase)){throw 'Batch must be within project .local.'}
if($CandidateSha256 -notmatch '^[0-9A-Fa-f]{64}$'){throw 'A reviewed SHA256 is required.'}
$candidate=Join-Path $work 'candidate/ydesk.exe'
$expected=$CandidateSha256.ToUpperInvariant()
$dest=Join-Path $env:LOCALAPPDATA 'Programs/YDesk/ydesk.exe'
$data=Join-Path $env:LOCALAPPDATA 'YDesk'
$journal=Join-Path $work 'application-deployment.json'
function Hash($path) { if(Test-Path -LiteralPath $path){(Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash}else{$null} }
function Stop-InstalledYDesk {
    $owned=@(Get-CimInstance Win32_Process -Filter "Name='ydesk.exe'" | Where-Object {$_.ExecutablePath -eq $dest})
    & $dest --quit
    foreach($p in $owned){
        $live=Get-Process -Id $p.ProcessId -ErrorAction SilentlyContinue
        if($live -and -not $live.WaitForExit(12000)){throw "YDesk process $($p.ProcessId) did not stop normally; no force kill performed."}
    }
}
function Start-InstalledYDesk {
    $process=Start-Process -FilePath $dest -WindowStyle Hidden -PassThru
    Start-Sleep -Milliseconds 1200
    if($process.HasExited){throw "YDesk startup failed: $($process.ExitCode)"}
    return $process.Id
}
if($Mode -eq 'Preview'){
    [ordered]@{mode=$Mode;candidate=$candidate;candidateHash=(Hash $candidate);expectedHash=$expected;
      installed=$dest;installedHash=(Hash $dest);backupRoot=$work;
      writes=@('installed ydesk.exe','YDesk/install.json');preserves=@('settings.ini','dock.tsv','Pins','desktop files','Windhawk','Explorer');
      runtimeValidation='Process startup is technical verification only; actual screen review remains required.'}|ConvertTo-Json -Depth 4
    return
}
if($Mode -eq 'Rollback'){
    $j=Get-Content -LiteralPath $journal -Raw | ConvertFrom-Json
    if((Hash $dest) -ne $j.candidateHash){throw 'Installed version changed since this deployment; refusing to overwrite it.'}
    if((Hash (Join-Path $j.backup 'ydesk.exe')) -ne $j.previousHash){throw 'Rollback binary checksum mismatch.'}
    Stop-InstalledYDesk
    Copy-Item -LiteralPath (Join-Path $j.backup 'ydesk.exe') -Destination $dest
    if(Test-Path -LiteralPath (Join-Path $j.backup 'install.json')){
        Copy-Item -LiteralPath (Join-Path $j.backup 'install.json') -Destination (Join-Path $data 'install.json')
    }
    $j.status='rolled-back'; $j.pid=Start-InstalledYDesk
    $j | ConvertTo-Json -Depth 6 | Set-Content -LiteralPath $journal -Encoding utf8
    $j | ConvertTo-Json -Depth 6
    return
}
if((Hash $candidate) -ne $expected){throw 'Candidate checksum mismatch. Rebuild/review before applying.'}
if(Test-Path -LiteralPath $journal){throw 'A deployment journal already exists; review its state before another update.'}
if(-not (Test-Path -LiteralPath $dest)){throw 'Existing YDesk installation not found.'}
$backup=Join-Path $work ('application-backup-'+(Get-Date -Format 'yyyyMMdd-HHmmss'))
New-Item -ItemType Directory -Path $backup | Out-Null
Copy-Item -LiteralPath $dest -Destination (Join-Path $backup 'ydesk.exe')
foreach($name in @('install.json','settings.ini','dock.tsv','launcher-layout.tsv')){
    $path=Join-Path $data $name
    if(Test-Path -LiteralPath $path){Copy-Item -LiteralPath $path -Destination (Join-Path $backup $name)}
}
$protected=@{}; foreach($name in @('settings.ini','dock.tsv')){$protected[$name]=Hash (Join-Path $data $name)}
$record=[ordered]@{status='backed-up';at=(Get-Date -Format o);backup=$backup;previousHash=(Hash $dest);candidateHash=$expected;pid=0}
Get-ChildItem -LiteralPath $backup -File | Get-FileHash | ConvertTo-Json | Set-Content -LiteralPath (Join-Path $backup 'sha256.json') -Encoding utf8
$record|ConvertTo-Json|Set-Content -LiteralPath $journal -Encoding utf8
Stop-InstalledYDesk
try {
    Copy-Item -LiteralPath $candidate -Destination $dest
    if((Hash $dest) -ne $expected){throw 'Installed binary checksum mismatch.'}
    $installPath=Join-Path $data 'install.json'
    if(Test-Path -LiteralPath $installPath){
        $install=Get-Content -LiteralPath $installPath -Raw | ConvertFrom-Json
        $install.sha256=$expected; $install.installedAt=Get-Date -Format o
        $install|ConvertTo-Json -Depth 12|Set-Content -LiteralPath $installPath -Encoding utf8
    }
    $record.pid=Start-InstalledYDesk
    foreach($name in $protected.Keys){if((Hash (Join-Path $data $name)) -ne $protected[$name]){throw "Protected $name changed; inspect before continuing."}}
    $record.status='installed-awaiting-screen-review'
} catch {
    $record.status='failed'; $record.error=$_.Exception.Message
    $record|ConvertTo-Json -Depth 6|Set-Content -LiteralPath $journal -Encoding utf8
    throw
}
$record|ConvertTo-Json -Depth 6|Set-Content -LiteralPath $journal -Encoding utf8
$record|ConvertTo-Json -Depth 6
