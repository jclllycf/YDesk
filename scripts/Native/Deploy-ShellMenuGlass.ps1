# Incremental local deployment. Default previews; -Apply elevates only the
# Windhawk transaction. -Restore -Apply undoes this batch, preserving older work.
param([switch]$Apply, [switch]$Restore, [switch]$Elevated)
$ErrorActionPreference = 'Stop'
$root = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..\..'))
$batch = '.local\shell-menu-glass-2026-11-03'
$work = Join-Path $root $batch
$status = Join-Path $work $(if ($Restore) {'restore-status.json'} else {'deploy-status.json'})
if (-not $Apply) {
    & (Join-Path $PSScriptRoot 'Install-ContextMenuGlass.ps1') -Restore:$Restore
    & (Join-Path $PSScriptRoot 'Set-InputGlassHost.ps1') -Restore:$Restore
    & (Join-Path $PSScriptRoot 'Repair-ShellSurfaces.ps1') -BatchDirectory $batch -IncludeTaskbar -Restore:$Restore
    return
}
if (-not $Elevated) {
    # Make the whole result reviewable and reject conflicts before requesting UAC.
    & $PSCommandPath -Restore:$Restore
    $args = @('-NoProfile','-ExecutionPolicy','Bypass','-File',('"'+$PSCommandPath+'"'),'-Apply','-Elevated')
    if ($Restore) { $args += '-Restore' }
    $started = [DateTimeOffset]::Now
    $child = Start-Process -FilePath (Get-Process -Id $PID).Path -Verb RunAs -WindowStyle Hidden -ArgumentList $args -PassThru
    $child.WaitForExit()
    if (-not (Test-Path -LiteralPath $status)) { throw 'No deployment result received.' }
    $result = Get-Content -LiteralPath $status -Raw | ConvertFrom-Json
    if ([DateTimeOffset]$result.completed -lt $started -or -not $result.success) { throw "Deployment incomplete: $($result.error)" }
    $result
    return
}
$admin = ([Security.Principal.WindowsPrincipal][Security.Principal.WindowsIdentity]::GetCurrent()).IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)
if (-not $admin) { throw 'Elevation required for this portion.' }
Start-Transcript -LiteralPath (Join-Path $work $(if ($Restore) {'restore.log'} else {'deploy.log'})) -Force | Out-Null
try {
    if ($Restore) {
        & (Join-Path $PSScriptRoot 'Install-ContextMenuGlass.ps1') -Restore
        & (Join-Path $PSScriptRoot 'Repair-ShellSurfaces.ps1') -BatchDirectory $batch -IncludeTaskbar -Restore
        & (Join-Path $PSScriptRoot 'Set-InputGlassHost.ps1') -Restore -Apply
        & (Join-Path $PSScriptRoot 'Install-ContextMenuGlass.ps1') -Restore -Apply
        & (Join-Path $PSScriptRoot 'Repair-ShellSurfaces.ps1') -BatchDirectory $batch -IncludeTaskbar -Restore -Apply
    } else {
        & (Join-Path $PSScriptRoot 'Install-ContextMenuGlass.ps1')
        & (Join-Path $PSScriptRoot 'Repair-ShellSurfaces.ps1') -BatchDirectory $batch -IncludeTaskbar
        & (Join-Path $PSScriptRoot 'Repair-ShellSurfaces.ps1') -BatchDirectory $batch -IncludeTaskbar -Apply
        try {
            & (Join-Path $PSScriptRoot 'Set-InputGlassHost.ps1') -Apply
            & (Join-Path $PSScriptRoot 'Install-ContextMenuGlass.ps1') -Apply
        } catch {
            if (Test-Path (Join-Path $work 'input-host.json')) { & (Join-Path $PSScriptRoot 'Set-InputGlassHost.ps1') -Restore -Apply }
            & (Join-Path $PSScriptRoot 'Repair-ShellSurfaces.ps1') -BatchDirectory $batch -IncludeTaskbar -Restore -Apply
            throw
        }
    }
    @{completed=[DateTimeOffset]::Now.ToString('o'); success=$true; restore=[bool]$Restore} | ConvertTo-Json | Set-Content -LiteralPath $status -Encoding utf8
} catch {
    @{completed=[DateTimeOffset]::Now.ToString('o'); success=$false; error=$_.Exception.Message} | ConvertTo-Json | Set-Content -LiteralPath $status -Encoding utf8
    throw
} finally { Stop-Transcript | Out-Null }
