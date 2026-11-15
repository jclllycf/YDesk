# Command agent inside the disposable sandbox. The host drops numbered .ps1
# files into C:\YIO\cmd; each runs in its own process with helpers loaded and
# leaves <name>.log and <name>.done in C:\YIO\out.
$ErrorActionPreference = 'Continue'
$cmdDir = 'C:\YIO\cmd'; $outDir = 'C:\YIO\out'; $runDir = 'C:\YIO\running'
New-Item -ItemType Directory -Force -Path $cmdDir, $outDir, $runDir | Out-Null
"agent started $(Get-Date -Format s)" | Out-File (Join-Path $outDir 'agent.log') -Append
while ($true) {
    foreach ($file in Get-ChildItem -LiteralPath $cmdDir -Filter '*.ps1' -ErrorAction SilentlyContinue | Sort-Object Name) {
        $name = $file.BaseName
        $running = Join-Path $runDir $file.Name
        try { Move-Item -LiteralPath $file.FullName -Destination $running -Force } catch { continue }
        $log = Join-Path $outDir "$name.log"
        $wrapper = ". 'C:\YStage\helpers.ps1'; . '$running'"
        $p = Start-Process -FilePath powershell.exe -ArgumentList @('-NoProfile', '-ExecutionPolicy', 'Bypass', '-Command', $wrapper) `
            -RedirectStandardOutput $log -RedirectStandardError "$log.err" -WindowStyle Hidden -PassThru
        if (-not $p.WaitForExit(180000)) { $p.Kill(); $code = 'timeout' } else { $code = $p.ExitCode }
        "$code" | Out-File (Join-Path $outDir "$name.done") -Encoding ascii
        "$(Get-Date -Format s) $name -> $code" | Out-File (Join-Path $outDir 'agent.log') -Append
    }
    Start-Sleep -Milliseconds 300
}
