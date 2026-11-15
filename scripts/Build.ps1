param([switch]$Locked)
. (Join-Path $PSScriptRoot 'ProjectEnvironment.ps1')
Push-Location $script:ProjectRoot
try {
    $taskRestore = @('restore','YDesktop.slnx','--configfile','NuGet.Config','--nologo')
    if ($Locked) { $taskRestore += '--locked-mode' }
    & $script:ProjectDotnet @taskRestore 2>&1 | Tee-Object -FilePath '.artifacts/logs/restore.txt'
    if ($LASTEXITCODE -ne 0) { throw "Restore failed: $LASTEXITCODE" }
    & $script:ProjectDotnet build YDesktop.slnx -c Debug --no-restore --nologo 2>&1 | Tee-Object -FilePath '.artifacts/logs/build.txt'
    if ($LASTEXITCODE -ne 0) { throw "Build failed: $LASTEXITCODE" }
} finally { Pop-Location }
