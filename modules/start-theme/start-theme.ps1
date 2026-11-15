# YDesk Start theme helper. Runs elevated from one of two fixed scheduled
# tasks (\YDesk\Start Light, \YDesk\Start Dark); takes no input from YDesk
# beyond which task was run. Switches only the Start Menu Styler's first
# rule (Grid RequestedTheme) between light and dark, then tells Windhawk.
# Installed to an admin-only folder by Install-StartThemeHelper.ps1.
param([Parameter(Mandatory)][ValidateSet('Light', 'Dark')][string]$Mode)
$ErrorActionPreference = 'Stop'
$key = 'HKLM:\SOFTWARE\Windhawk\Engine\Mods\windows-11-start-menu-styler'
$settings = "$key\Settings"
$current = Get-ItemProperty -LiteralPath $settings
if ($current.'controlStyles[0].target' -ne 'Grid') { exit 2 }  # not YDesk's layout: leave it alone
$value = if ($Mode -eq 'Light') { 'RequestedTheme=1' } else { 'RequestedTheme=2' }
if ($current.'controlStyles[0].styles[0]' -eq $value) { exit 0 }
Set-ItemProperty -LiteralPath $settings -Name 'controlStyles[0].styles[0]' -Value $value
Set-ItemProperty -LiteralPath $key -Name SettingsChangeTime -Value ([int][DateTimeOffset]::UtcNow.ToUnixTimeSeconds()) -Type DWord
exit 0
