. (Join-Path $PSScriptRoot 'ProjectEnvironment.ps1')
Push-Location $script:ProjectRoot
try {
    & $script:ProjectDotnet run --project tests/YDesktop.Core.Tests --no-restore -- '.artifacts/test-results' 2>&1 | Tee-Object -FilePath '.artifacts/logs/core-tests.txt'
    if ($LASTEXITCODE -ne 0) { throw "Core tests failed: $LASTEXITCODE" }
} finally { Pop-Location }
