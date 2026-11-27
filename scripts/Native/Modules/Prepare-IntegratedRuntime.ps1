# Stage an existing PowerToys runtime into a workspace candidate.
param(
    [string]$ReferenceBundle='.local/modules-bulk-r19-2026-11-13',
    [string]$OutputDirectory='.local/ydesk-integrated/candidate',
    [string]$PowerToysDirectory
)
$ErrorActionPreference='Stop'
. (Join-Path $PSScriptRoot 'PeMetadata.ps1')
$out=Get-WorkspaceModuleOutput $OutputDirectory
$runtimes=Join-Path $out 'Runtimes'
if(Test-Path -LiteralPath $runtimes){throw 'Runtime stage must be new'}
$source=if($PowerToysDirectory){(Resolve-Path -LiteralPath $PowerToysDirectory).Path}else{
    Join-Path (Get-WorkspaceModuleOutput $ReferenceBundle) 'payload/PowerToys'
}
if(!(Test-Path -LiteralPath (Join-Path $source 'PowerToys.exe') -PathType Leaf)){throw 'A PowerToys runtime directory is required'}
$pt=Join-Path $runtimes 'PowerToys'
& robocopy $source $pt /E /COPY:DAT /DCOPY:T /R:1 /W:1 /XJ /MT:8 /NFL /NDL /NJH /NJS /NP | Out-Null
if($LASTEXITCODE -ge 8){throw 'PowerToys runtime copy failed'}
$stage=[ordered]@{schema=1;product='YDesk';upstreamImplementationsUnchanged=$true;configurationMode='PowerToys-original-store';
    powerToys='Runtimes/PowerToys/PowerToys.exe';externalInstallationRequired=$null;uninstallReady=$false;
    externalSoftwareUninstalled=$false;runtimeValidated=$false;generatedUtc=[DateTime]::UtcNow.ToString('o')}
$stage|ConvertTo-Json -Depth 6|Set-Content -LiteralPath (Join-Path $out 'runtime-layout.json') -Encoding utf8
$lock=@(Get-ChildItem -LiteralPath $runtimes -Recurse -File|ForEach-Object {[pscustomobject]@{path=[IO.Path]::GetRelativePath($out,$_.FullName).Replace('\','/');bytes=$_.Length;sha256=(Get-FileHash -LiteralPath $_.FullName).Hash}})
ConvertTo-Json -InputObject $lock -Depth 4 | Set-Content -LiteralPath (Join-Path $out 'runtime-files.json') -Encoding utf8
[pscustomobject]@{candidate=$out;files=$lock.Count;bytes=($lock|Measure-Object bytes -Sum).Sum;upstreamImplementationsUnchanged=$true;uninstallReady=$false}
