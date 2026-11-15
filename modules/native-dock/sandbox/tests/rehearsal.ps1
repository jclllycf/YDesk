# Dress rehearsal of the production change inside the sandbox: rebuild the
# user's real Windhawk install (service + registry + all 11 mods) from the
# read-only baseline, then run the real Install / Restore scripts against it.
param([ValidateSet('replica', 'apply', 'restore')][string]$Phase)
$ErrorActionPreference = 'Continue'
$pw = 'C:\YStage\prodwh'
$journalDir = 'C:\YIO\out\journal'
$proj = 'C:\YProj'
$whExe = 'C:\Program Files\Windhawk\windhawk.exe'

function Shot($name) {
    Move-Pointer 1000 400; Start-Sleep -Milliseconds 700
    Save-Screen -Name $name -Region taskbar | Out-Null
}

switch ($Phase) {
    'replica' {
        # Stop the portable test Windhawk so only the replica owns the taskbar.
        Start-Process 'C:\Windhawk\windhawk.exe' -ArgumentList '-exit', '-wait' -Wait
        Start-Sleep -Seconds 3
        New-Item -ItemType Directory -Force 'C:\Program Files\Windhawk', 'C:\ProgramData\Windhawk' | Out-Null
        Copy-Item "$pw\ProgramFiles\*" 'C:\Program Files\Windhawk\' -Recurse -Force
        Copy-Item "$pw\ProgramData\*" 'C:\ProgramData\Windhawk\' -Recurse -Force
        reg.exe import "$pw\baseline.reg" 2>&1 | Out-String
        # The service must exist before the tray process starts, as in production.
        New-Service -Name Windhawk -BinaryPathName "`"$whExe`" -service" -StartupType Automatic -DisplayName 'Windhawk' | Out-Null
        Start-Service Windhawk
        Start-Sleep -Seconds 3
        Start-Process $whExe -ArgumentList '-tray-only'
        Start-Sleep -Seconds 40
        Get-ChildItem 'HKLM:\SOFTWARE\Windhawk\Engine\Mods' | ForEach-Object { '{0} disabled={1}' -f $_.PSChildName, (Get-ItemProperty $_.PSPath).Disabled }
        Shot 'R0-production-replica'
    }
    'apply' {
        if (Test-Path $proj) { Remove-Item $proj -Recurse -Force }
        Copy-Item "$pw\proj" $proj -Recurse
        & "$proj\scripts\NativeDock\Install-NativeDock.ps1" -Apply -JournalDir $journalDir
        Start-Sleep -Seconds 15
        Shot 'R1-applied'
        $b = @(Get-TaskbarButtons | Where-Object { $_.CY -gt 1100 -and $_.W -lt 100 -and $_.X -lt 1500 } | Sort-Object X)
        if ($b.Count -ge 3) { Move-Pointer $b[2].CX ($b[2].CY + 8); Start-Sleep -Milliseconds 700; Save-Screen -Name 'R1-applied-hover' -Region dock | Out-Null }
        $shell = Get-Process explorer | Sort-Object StartTime | Select-Object -First 1
        'explorer modules: ' + ((Get-Process explorer).Modules | Where-Object { $_.ModuleName -like 'local@y-quiet*' -or $_.ModuleName -like 'windows-11-taskbar-styler*' } | ForEach-Object ModuleName | Sort-Object -Unique) -join ', '
    }
    'restore' {
        & "$proj\scripts\NativeDock\Restore-NativeDock.ps1" -JournalDir $journalDir
        Start-Sleep -Seconds 8
        Shot 'R2-restored'
        'explorer modules: ' + ((Get-Process explorer).Modules | Where-Object { $_.ModuleName -like 'local@y-quiet*' -or $_.ModuleName -like 'windows-11-taskbar-styler*' } | ForEach-Object ModuleName | Sort-Object -Unique) -join ', '
    }
}
