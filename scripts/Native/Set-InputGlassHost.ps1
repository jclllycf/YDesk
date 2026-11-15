# Extend only the already-installed notification styler to the native text
# input host. Keep IME languages, keyboard theme, clipboard data and focus intact.
param([switch]$Apply,[switch]$Restore)
$ErrorActionPreference='Stop'
$root=[IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..\..'))
$journal=Join-Path $root '.local\shell-menu-glass-2026-11-03\input-host.json'
$path='HKLM:\SOFTWARE\Windhawk\Engine\Mods\windows-11-notification-center-styler'
$key=Get-Item -LiteralPath $path
$exists=$key.GetValueNames() -contains 'IncludeCustom'
$current=$key.GetValue('IncludeCustom')
if ($Restore) {
    $j=Get-Content -LiteralPath $journal -Raw | ConvertFrom-Json
    if ($j.restored) { 'Input host inclusion already restored.'; return }
    if ($current -cne $j.after) {throw 'Input host inclusion changed; preserve newer edits.'}
} else {
    if (Test-Path -LiteralPath $journal) {throw 'Input host journal exists.'}
    $parts=@($current -split '\|' | Where-Object {$_})
    if ($parts -contains 'TextInputHost.exe') {throw 'Text input host already included; inspect existing owner.'}
    $j=[pscustomobject]@{before=$current; existed=$exists; after=(($parts+'TextInputHost.exe') -join '|'); restored=$false}
}
"Input host inclusion: $current -> $(if($Restore){$j.before}else{$j.after})"
if (-not $Apply) {'Preview only.';return}
if ($Restore) {
    if ($j.existed) {New-ItemProperty -LiteralPath $path -Name IncludeCustom -PropertyType String -Value $j.before -Force | Out-Null}
    else {Remove-ItemProperty -LiteralPath $path -Name IncludeCustom}
    $j.restored=$true
} else {
    $j | ConvertTo-Json | Set-Content -LiteralPath $journal -Encoding utf8
    New-ItemProperty -LiteralPath $path -Name IncludeCustom -PropertyType String -Value $j.after -Force | Out-Null
    if ((Get-ItemPropertyValue -LiteralPath $path -Name IncludeCustom) -cne $j.after) {throw 'Input inclusion verification failed'}
}
New-ItemProperty -LiteralPath $path -Name SettingsChangeTime -PropertyType DWord -Value ([int][DateTimeOffset]::UtcNow.ToUnixTimeSeconds()) -Force | Out-Null
$j | ConvertTo-Json | Set-Content -LiteralPath $journal -Encoding utf8
'Input host scope updated. No process restart.'
