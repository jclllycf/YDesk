param([string]$StageDirectory='.local/modules-r18-2026-11-13/stage/find-mouse',
      [string]$HostDirectory='.local/modules-r18-2026-11-13/host',
      [string]$TestDirectory=('.local/modules-r18-2026-11-13/tests/'+[Guid]::NewGuid().ToString('N')))
$ErrorActionPreference='Stop'
. (Join-Path $PSScriptRoot 'PeMetadata.ps1')
$stage=Get-WorkspaceModuleOutput $StageDirectory;$hostDir=Get-WorkspaceModuleOutput $HostDirectory;$test=Get-WorkspaceModuleOutput $TestDirectory
if(Test-Path -LiteralPath $test){throw 'Use a new test directory'}
New-Item -ItemType Directory -Path $test|Out-Null
$results=[Collections.Generic.List[object]]::new()
function Check([string]$name,[scriptblock]$action){
    try{& $action|Out-Null;$results.Add([pscustomobject]@{name=$name;passed=$true})}
    catch{$results.Add([pscustomobject]@{name=$name;passed=$false;error=$_.Exception.Message})}
}
function Refuses([scriptblock]$action){$denied=$false;try{& $action|Out-Null}catch{$denied=$true};if(-not $denied){throw 'Unsafe request was not rejected'}}
$validator=Join-Path $PSScriptRoot 'Test-ModuleStage.ps1';$exe=Join-Path $hostDir 'ydesk-module-host.exe'
$manifest=Get-Content -LiteralPath (Join-Path $stage 'module.json') -Raw|ConvertFrom-Json
Check 'staged provider hashes and map-only export inspection' {& $validator -Directory $stage -HostExecutable $exe}
Check 'nonrelease package cannot pass release gate' {Refuses {& $validator -Directory $stage -RequireReleaseReady}}
Check 'stock factory execution is refused' {
    & $exe --fixture (Join-Path $stage $manifest.entry) 2>$null
    if($LASTEXITCODE -ne 4){throw ('Expected refusal code 4, got '+$LASTEXITCODE)}
}
Check 'owned ABI fixture lifecycle' {
    $raw=& $exe --fixture (Join-Path $hostDir 'ydesk-module-fixture.dll')
    if($LASTEXITCODE -ne 0){throw 'Fixture failed'}
    $r=$raw|ConvertFrom-Json
    if(-not $r.passed -or -not $r.unloaded -or $r.enableCalls -ne 0 -or $r.settingsWrites -ne 0){throw 'Lifecycle assertions failed'}
}
Check 'malformed PE is rejected without executing code' {
    $bad=Join-Path $test 'invalid.bin';[IO.File]::WriteAllBytes($bad,[byte[]](1,2,3,4))
    Refuses {Read-PeMetadata $bad}
}
Check 'output outside project local is rejected' {Refuses {Get-WorkspaceModuleOutput '../outside-stage'}}
Check 'existing stage cannot be overwritten' {
    Refuses {& (Join-Path $PSScriptRoot 'New-ModuleStage.ps1') -Inventory '.local/modules-r18-2026-11-13/inventory/runtime-inventory.json' -ModuleId find-mouse -OutputDirectory $stage}
}
# Only this isolated test copy is modified; provider and valid stage stay intact.
$copy=Join-Path $test 'tamper-copy';New-Item -ItemType Directory -Path $copy|Out-Null
foreach($file in @(Get-ChildItem -LiteralPath $stage -File -Recurse)){
    $relative=[IO.Path]::GetRelativePath($stage,$file.FullName);$target=Join-Path $copy $relative
    New-Item -ItemType Directory -Path (Split-Path -Parent $target) -Force|Out-Null
    Copy-Item -LiteralPath $file.FullName -Destination $target
}
Check 'payload tampering fails checksum validation' {
    $path=Join-Path $copy $manifest.entry;$bytes=[IO.File]::ReadAllBytes($path);$bytes[$bytes.Length-1]=$bytes[$bytes.Length-1] -bxor 1;[IO.File]::WriteAllBytes($path,$bytes)
    Refuses {& $validator -Directory $copy}
    Copy-Item -LiteralPath (Join-Path $stage $manifest.entry) -Destination $path
}
Check 'manifest path traversal is rejected' {
    $data=Get-Content -LiteralPath (Join-Path $copy 'module.json') -Raw|ConvertFrom-Json
    $data.files[0].path='../outside.bin';$data|ConvertTo-Json -Depth 12|Set-Content -LiteralPath (Join-Path $copy 'module.json') -Encoding utf8
    Refuses {& $validator -Directory $copy}
}
$results|ConvertTo-Json -Depth 5|Set-Content -LiteralPath (Join-Path $test 'test-results.json') -Encoding utf8
$failed=@($results|Where-Object {-not $_.passed}).Count
[pscustomobject]@{passed=$results.Count-$failed;failed=$failed;evidence=(Join-Path $test 'test-results.json');providerCodeExecuted=$false}
if($failed){$results|Where-Object {-not $_.passed}|Format-List;throw 'Module packaging checks failed'}
