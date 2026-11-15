# Shared helpers that turn the Quiet Glass profile into Windhawk mod settings.
# The same flattened key/value list feeds portable INI files (sandbox) and,
# once approved, the production registry writer.
$ErrorActionPreference = 'Stop'

function Get-NativeDockProjectRoot {
    [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..\..'))
}

function Read-QuietGlassProfile {
    param([string]$Path = (Join-Path (Get-NativeDockProjectRoot) 'modules\native-dock\profile\y-quiet-glass.json'))
    Get-Content -LiteralPath $Path -Raw -Encoding utf8 | ConvertFrom-Json
}

# Flattens the profile's styler block into Taskbar Styler setting names.
function Get-StylerSettings {
    param([Parameter(Mandatory)]$DockProfile)
    $s = $DockProfile.styler
    $settings = [ordered]@{
        'theme' = [string]$s.theme
        'xamlDiagnosticsHandling' = [string]$s.xamlDiagnosticsHandling
        'clickThroughTaskbar' = [int]$s.clickThroughTaskbar
    }
    for ($i = 0; $i -lt $s.styleConstants.Count; $i++) { $settings["styleConstants[$i]"] = $s.styleConstants[$i] }
    for ($i = 0; $i -lt $s.controlStyles.Count; $i++) {
        $settings["controlStyles[$i].target"] = $s.controlStyles[$i].target
        $styles = @($s.controlStyles[$i].styles)
        for ($j = 0; $j -lt $styles.Count; $j++) { $settings["controlStyles[$i].styles[$j]"] = $styles[$j] }
    }
    $settings['themeResourceVariables[0]'] = ''
    $settings
}

function Get-MotionSettings {
    param([Parameter(Mandatory)]$DockProfile, [string]$DiagnosticsPath = '')
    $m = $DockProfile.motion
    [ordered]@{
        'magnification' = [int]$m.magnification
        'reach' = [int]$m.reach
        'lift' = [int]$m.lift
        'spread' = [int]$m.spread
        'stiffness' = [int]$m.stiffness
        'respectReducedMotion' = [int]$m.respectReducedMotion
        'diagnosticsPath' = $DiagnosticsPath
    }
}

# Writes a portable-mode Windhawk mod config (UTF-16 LE, like Windhawk).
function Write-WindhawkModIni {
    param(
        [Parameter(Mandatory)][string]$Path,
        [Parameter(Mandatory)][string]$LibraryFileName,
        [Parameter(Mandatory)][string]$Version,
        [string]$Include = 'explorer.exe',
        [string]$ExcludeCustom = '',
        [string]$Architecture = 'x86-64',
        [bool]$Disabled = $false,
        [Parameter(Mandatory)][System.Collections.IDictionary]$Settings
    )
    $lines = [Collections.Generic.List[string]]::new()
    $lines.Add('[Mod]')
    $lines.Add("LibraryFileName=$LibraryFileName")
    $lines.Add("Disabled=$([int]$Disabled)")
    $lines.Add("Include=$Include")
    $lines.Add('Exclude=')
    if ($ExcludeCustom) { $lines.Add("ExcludeCustom=$ExcludeCustom") }
    $lines.Add("Architecture=$Architecture")
    $lines.Add("Version=$Version")
    $lines.Add("SettingsChangeTime=$([DateTimeOffset]::UtcNow.ToUnixTimeSeconds())")
    $lines.Add('[Settings]')
    foreach ($key in $Settings.Keys) {
        $value = [string]$Settings[$key]
        if ($value -match "[`r`n]") { throw "Setting $key contains a line break" }
        $lines.Add("$key=$value")
    }
    [IO.File]::WriteAllLines($Path, $lines, [Text.UnicodeEncoding]::new($false, $true))
}

# Deletes every value of an HKLM key. Uses the .NET API because
# Remove-ItemProperty treats the [n] in Styler setting names as wildcards.
function Clear-HklmKeyValues {
    param([Parameter(Mandatory)][string]$KeyPath)
    $name = (Get-Item -LiteralPath $KeyPath).Name
    if ($name -notmatch '^HKEY_LOCAL_MACHINE\\(.+)$') { throw "Not an HKLM key: $KeyPath" }
    $key = [Microsoft.Win32.Registry]::LocalMachine.OpenSubKey($Matches[1], $true)
    try { foreach ($value in $key.GetValueNames()) { $key.DeleteValue($value) } } finally { $key.Close() }
}

Export-ModuleMember -Function Get-NativeDockProjectRoot, Read-QuietGlassProfile, Get-StylerSettings, Get-MotionSettings, Write-WindhawkModIni, Clear-HklmKeyValues
