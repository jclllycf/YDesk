# Elevated portion of the 2026-11-03 deployment. YDesk itself is restarted
# separately without elevation. All diagnostic output stays in this project.
param([switch]$Restore)
$ErrorActionPreference = 'Stop'
$root = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..\..'))
$work = Join-Path $root '.local\codex-repair-2026-11-03'
$status = Join-Path $work $(if ($Restore) {'elevated-restore-status.json'} else {'elevated-deploy-status.json'})
$log = Join-Path $work $(if ($Restore) {'elevated-restore.log'} else {'elevated-deploy.log'})
Start-Transcript -LiteralPath $log -Force | Out-Null
try {
    if ($Restore) {
        if (Test-Path -LiteralPath (Join-Path $work 'winx-install.json')) {
            & (Join-Path $PSScriptRoot 'Install-WinXAtDock.ps1') -Restore -Apply
        }
        if (Test-Path -LiteralPath (Join-Path $work 'shell-repair.json')) {
            & (Join-Path $PSScriptRoot 'Repair-ShellSurfaces.ps1') -Restore -Apply
        }
    } else {
        # Run both preflights before the first write.
        & (Join-Path $PSScriptRoot 'Install-WinXAtDock.ps1')
        & (Join-Path $PSScriptRoot 'Repair-ShellSurfaces.ps1')
        & (Join-Path $PSScriptRoot 'Repair-ShellSurfaces.ps1') -Apply
        try {
            & (Join-Path $PSScriptRoot 'Install-WinXAtDock.ps1') -Apply
        } catch {
            & (Join-Path $PSScriptRoot 'Repair-ShellSurfaces.ps1') -Restore -Apply
            throw
        }
    }
    @{completed=[DateTimeOffset]::Now.ToString('o'); success=$true; restore=[bool]$Restore} | ConvertTo-Json | Set-Content -LiteralPath $status -Encoding utf8
} catch {
    @{completed=[DateTimeOffset]::Now.ToString('o'); success=$false; restore=[bool]$Restore; error=$_.Exception.Message} | ConvertTo-Json | Set-Content -LiteralPath $status -Encoding utf8
    throw
} finally {
    Stop-Transcript | Out-Null
}
