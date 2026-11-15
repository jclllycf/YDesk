# Installs (or removes) YDesk's Start theme helper: start-theme.ps1 in
# "Program Files\YDesk" (writable by administrators only) and two on-demand
# scheduled tasks, \YDesk\Start Light and \YDesk\Start Dark, that run it
# elevated for the current user, with no window. YDesk runs them (schtasks
# /run) to switch Start between light and dark glass by what is behind it.
# Needs an elevated PowerShell. Preview by default; -Apply to install,
# -Remove to uninstall.
param([switch]$Apply, [switch]$Remove)
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
$source = Join-Path $root 'modules\start-theme\start-theme.ps1'
$folder = Join-Path $env:ProgramFiles 'YDesk'
$target = Join-Path $folder 'start-theme.ps1'
$tasks = @{ 'Start Light' = 'Light'; 'Start Dark' = 'Dark' }
$user = "$env:USERDOMAIN\$env:USERNAME"

if (-not ($Apply -or $Remove)) {
    "Preview (nothing changed):"
    "  copy  $source -> $target"
    foreach ($t in $tasks.Keys) { "  task  \YDesk\$t  (on demand, highest privileges, user $user): powershell -File `"$target`" -Mode $($tasks[$t])" }
    "Run with -Apply (elevated) to install, -Remove to uninstall."
    return
}
$admin = ([Security.Principal.WindowsPrincipal][Security.Principal.WindowsIdentity]::GetCurrent()).IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)
if (-not $admin) { throw 'Run this from an elevated PowerShell.' }

if ($Remove) {
    foreach ($t in $tasks.Keys) { Unregister-ScheduledTask -TaskPath '\YDesk\' -TaskName $t -Confirm:$false -ErrorAction SilentlyContinue }
    Remove-Item -LiteralPath $target -Force -ErrorAction SilentlyContinue
    'Removed the Start theme helper.'
    return
}

New-Item -ItemType Directory -Force -Path $folder | Out-Null
Copy-Item -LiteralPath $source -Destination $target -Force
# Program Files' own permissions: only administrators and SYSTEM may change it.
$acl = Get-Acl -LiteralPath $target
$acl.SetAccessRuleProtection($false, $false)
Set-Acl -LiteralPath $target -AclObject $acl
$writers = (Get-Acl -LiteralPath $target).Access | Where-Object { $_.FileSystemRights -match 'FullControl|Modify|Write' -and $_.AccessControlType -eq 'Allow' } | ForEach-Object { [string]$_.IdentityReference }
$unsafe = $writers | Where-Object { $_ -notmatch 'Administrators|SYSTEM|TrustedInstaller|CREATOR OWNER' }
if ($unsafe) { throw "Helper is writable by $($unsafe -join ', '); not registering tasks." }

$principal = New-ScheduledTaskPrincipal -UserId $user -LogonType Interactive -RunLevel Highest
$settings = New-ScheduledTaskSettingsSet -AllowStartIfOnBatteries -DontStopIfGoingOnBatteries -ExecutionTimeLimit (New-TimeSpan -Seconds 30) -MultipleInstances IgnoreNew
foreach ($t in $tasks.Keys) {
    # conhost --headless: no console window flashes.
    $action = New-ScheduledTaskAction -Execute "$env:SystemRoot\System32\conhost.exe" `
        -Argument "--headless `"$env:SystemRoot\System32\WindowsPowerShell\v1.0\powershell.exe`" -NoProfile -NonInteractive -ExecutionPolicy Bypass -File `"$target`" -Mode $($tasks[$t])"
    Register-ScheduledTask -TaskPath '\YDesk\' -TaskName $t -Action $action -Principal $principal -Settings $settings -Description 'YDesk: switches Windows Start between light and dark glass by what is behind it.' -Force | Out-Null
}
"Installed $target and tasks \YDesk\Start Light, \YDesk\Start Dark."
