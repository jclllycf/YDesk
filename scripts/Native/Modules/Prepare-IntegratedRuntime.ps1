# Builds a runnable, workspace-only integration layout. Uses original signed
# upstream implementations, original runner, and Windhawk's portable storage.
param(
    [string]$ReferenceBundle='.local/modules-bulk-r19-2026-11-13',
    [string]$OutputDirectory='.local/unification-r20-2026-11-13/candidate'
)
$ErrorActionPreference='Stop'
. (Join-Path $PSScriptRoot 'PeMetadata.ps1')
$reference=Get-WorkspaceModuleOutput $ReferenceBundle
$out=Get-WorkspaceModuleOutput $OutputDirectory
$runtimes=Join-Path $out 'Runtimes'
if(Test-Path -LiteralPath $runtimes){throw 'Runtime stage must be new'}
$manifest=Get-Content -LiteralPath (Join-Path $reference 'bundle.json') -Raw|ConvertFrom-Json
$known=@{};foreach($item in $manifest.files){$known[$item.path]=$item}
New-Item -ItemType Directory -Path $runtimes -Force|Out-Null
$pt=Join-Path $runtimes 'PowerToys'
$adapter=Join-Path $runtimes 'Windhawk'
$source=Join-Path $reference 'payload/PowerToys'
& robocopy $source $pt /E /COPY:DAT /DCOPY:T /R:1 /W:1 /XJ /MT:8 /NFL /NDL /NJH /NJS /NP | Out-Null
if($LASTEXITCODE -ge 8){throw 'PowerToys runtime copy failed'}
function CopyReference([string]$Relative,[string]$Destination) {
    $entry=$known[$Relative]
    if(-not $entry){throw ('Unlisted reference: '+$Relative)}
    $src=Join-Path $reference $Relative
    if((Get-FileHash -LiteralPath $src).Hash -ne $entry.sha256){throw ('Reference changed: '+$Relative)}
    New-Item -ItemType Directory -Path (Split-Path -Parent $Destination) -Force|Out-Null
    Copy-Item -LiteralPath $src -Destination $Destination
    if((Get-FileHash -LiteralPath $Destination).Hash -ne $entry.sha256){throw 'Runtime copy hash mismatch'}
}
foreach($name in 'windhawk.exe','windhawk-x64-helper.exe'){
    CopyReference ('payload/Windhawk/'+$name) (Join-Path $adapter $name)
}
foreach($arch in '32','64'){
    foreach($name in 'windhawk.dll','msdia140_windhawk.dll','symsrv_windhawk.dll','symsrv.yes'){
        CopyReference ('payload/Windhawk/Engine/1.7.3/'+$arch+'/'+$name) (Join-Path $adapter ('Engine/1.7.3/'+$arch+'/'+$name))
    }
    foreach($name in 'libc++.whl','libunwind.whl'){
        CopyReference ('payload/Windhawk/Mods/'+$arch+'/'+$name) (Join-Path $adapter ('Data/Engine/Mods/'+$arch+'/'+$name))
    }
    $compilerArch=if($arch -eq '64'){'x86_64'}else{'i686'}
    CopyReference ('payload/Windhawk/CompilerRuntime/'+$compilerArch+'/windhawk-mod-shim.dll') (Join-Path $adapter ('Data/Engine/Mods/'+$arch+'/windhawk-mod-shim.dll'))
}
Add-Type -TypeDefinition @'
using System;
using System.Runtime.InteropServices;
public static class YDeskStageIni {
 [DllImport("kernel32",CharSet=CharSet.Unicode,SetLastError=true)]
 public static extern bool WritePrivateProfileString(string section,string key,string value,string file);
}
'@
function PutIni([string]$File,[string]$Section,[string]$Key,[string]$Value){
    New-Item -ItemType Directory -Path (Split-Path -Parent $File) -Force|Out-Null
    if(-not(Test-Path -LiteralPath $File)){[IO.File]::WriteAllText($File,'',[Text.UnicodeEncoding]::new($false,$true))}
    if(-not [YDeskStageIni]::WritePrivateProfileString($Section,$Key,$Value,$File)){throw ('INI write failed: '+$Key)}
}
$appIni=Join-Path $adapter 'windhawk.ini'
foreach($pair in @{Portable='1';EnginePath='Engine\1.7.3';UIPath='UnavailableUI';CompilerPath='UnavailableCompiler';AppDataPath='Data'}.GetEnumerator()){
    PutIni $appIni 'Storage' $pair.Key $pair.Value
}
$engineIni=Join-Path $adapter 'Engine/1.7.3/engine.ini'
PutIni $engineIni 'Storage' 'Portable' '1'
PutIni $engineIni 'Storage' 'AppDataPath' '..\..\Data\Engine'
PutIni (Join-Path $adapter 'Data/settings.ini') 'Settings' 'CheckForUpdates' '0'
$features=@($manifest.modules|Where-Object provider -eq 'Windhawk')
foreach($feature in $features){
    foreach($arch in '64','32'){
        $relative='payload/Windhawk/Mods/'+$arch+'/'+[IO.Path]::GetFileName($feature.entry)
        if($known.ContainsKey($relative)){CopyReference $relative (Join-Path $adapter ('Data/Engine/Mods/'+$arch+'/'+[IO.Path]::GetFileName($feature.entry)))}
    }
    $ini=Join-Path $adapter ('Data/Engine/Mods/'+$feature.id+'.ini')
    $key=Get-Item -LiteralPath ('Registry::HKEY_LOCAL_MACHINE\SOFTWARE\Windhawk\Engine\Mods\'+$feature.id)
    foreach($name in $key.GetValueNames()){
        if($key.GetValueKind($name) -notin 'String','DWord'){throw ('Unsupported mod metadata type: '+$name)}
        PutIni $ini 'Mod' $name ([string]$key.GetValue($name))
    }
    # Initial isolated runtime never duplicates the production injected modules.
    PutIni $ini 'Mod' 'Disabled' '1'
    if($feature.id -eq 'explorer-details-better-file-sizes'){PutIni $ini 'Mod' 'Include' 'explorer.exe';PutIni $ini 'Mod' 'IncludeCustom' '';PutIni $ini 'Mod' 'IncludeExcludeCustomOnly' '0'}
    $settingsKey=Join-Path $key.PSPath 'Settings'
    if(Test-Path -LiteralPath $settingsKey){
        $settings=Get-Item -LiteralPath $settingsKey
        foreach($name in $settings.GetValueNames()){
            if($settings.GetValueKind($name) -notin 'String','DWord'){throw ('Unsupported mod preference type: '+$name)}
            PutIni $ini 'Settings' $name ([string]$settings.GetValue($name))
        }
    }
}
CopyReference 'source/Windhawk.LICENSE' (Join-Path $adapter 'LICENSE.GPL-3.0.txt')
Copy-Item -LiteralPath (Join-Path $env:ProgramFiles 'Windhawk/Compiler/LICENSE.TXT') -Destination (Join-Path $adapter 'LICENSE.Runtime.txt')
$stage=[ordered]@{schema=1;product='YDesk';upstreamImplementationsUnchanged=$true;configurationMode='PowerToys-original-store-and-Windhawk-portable-owned-store';
    powerToys='Runtimes/PowerToys/PowerToys.exe';windhawk='Runtimes/Windhawk/windhawk.exe';
    windhawkFeatures=@($features|ForEach-Object {[pscustomobject]@{id=$_.id;initialEnabled=$false}});
    externalInstallationRequired=$null;uninstallReady=$false;externalSoftwareUninstalled=$false;runtimeValidated=$false;generatedUtc=[DateTime]::UtcNow.ToString('o')}
$stage|ConvertTo-Json -Depth 6|Set-Content -LiteralPath (Join-Path $out 'runtime-layout.json') -Encoding utf8
$lock=@(Get-ChildItem -LiteralPath $runtimes -Recurse -File|ForEach-Object {[pscustomobject]@{path=[IO.Path]::GetRelativePath($out,$_.FullName).Replace('\','/');bytes=$_.Length;sha256=(Get-FileHash -LiteralPath $_.FullName).Hash}})
$lock|ConvertTo-Json -Depth 4|Set-Content -LiteralPath (Join-Path $out 'runtime-files.json') -Encoding utf8
[pscustomobject]@{candidate=$out;files=$lock.Count;bytes=($lock|Measure-Object bytes -Sum).Sum;upstreamImplementationsUnchanged=$true;windhawkInitiallyEnabled=0;uninstallReady=$false}
