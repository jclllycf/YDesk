# Applies only dependency restoration support to the pinned workspace source.
param([string]$SourceDirectory='.local/modules-r18-2026-11-13/source/PowerToys')
$ErrorActionPreference='Stop'
. (Join-Path $PSScriptRoot 'PeMetadata.ps1')
$source=Get-WorkspaceModuleOutput $SourceDirectory
$expected='e84973c4f3724eeedd34d836559dac32734c3e22'
$head=& git -C $source rev-parse HEAD
if($LASTEXITCODE -ne 0 -or $head -ne $expected){throw 'PowerToys source commit does not match the R18 lock'}
$path=Join-Path $source 'src/common/SettingsAPI/packages.config'
[xml]$config=Get-Content -LiteralPath $path -Raw
$existing=@($config.packages.package|Where-Object id -eq 'Microsoft.Windows.ImplementationLibrary')
if($existing.Count){
    if($existing.Count -ne 1 -or $existing[0].version -ne '1.0.260126.7'){throw 'Unexpected WIL package dependency; refusing to overwrite'}
} else {
    $package=$config.CreateElement('package')
    $package.SetAttribute('id','Microsoft.Windows.ImplementationLibrary')
    $package.SetAttribute('version','1.0.260126.7')
    $package.SetAttribute('targetFramework','native')
    $null=$config.packages.AppendChild($package)
    $config.Save($path)
}
[pscustomobject]@{source=$source;commit=$head;wil='1.0.260126.7';providerRuntimeChanged=$false}
