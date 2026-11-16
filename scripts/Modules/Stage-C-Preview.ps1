# Stage C: File Explorer add-ons (preview + thumbnail handlers) via the ORIGINAL powerpreview module DLL.
# Snapshot -> apply a given set of toggles -> verify -> disable (module unApply) -> diff -> restore settings.
# usage: Stage-C-Preview.ps1 -Toggles svg-previewer-toggle-setting[,...] -Tag svg
param([Parameter(Mandatory)][string[]]$Toggles, [Parameter(Mandatory)][string]$Tag,
      [string]$PtDir = "$env:LOCALAPPDATA\Programs\YDesk\Modules\PowerToys", [string]$HostExe = (Join-Path $PSScriptRoot '..\..\.local\pt-host\ydesk-pt-host.exe'))
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
$snap = Join-Path $root ".local\explorer-snapshot-stageC-$Tag"; New-Item -ItemType Directory -Force $snap | Out-Null
$settings = "$env:LOCALAPPDATA\Microsoft\PowerToys\File Explorer\settings.json"
function Export-Keys($suffix) {
    reg export 'HKCU\Software\Classes' "$snap\classes-$suffix.reg" /y | Out-Null
    reg export 'HKCU\Software\Microsoft\Windows\CurrentVersion\PreviewHandlers' "$snap\previewhandlers-$suffix.reg" /y 2>$null | Out-Null
}
Export-Keys 'before'
Copy-Item $settings "$snap\settings.user-original.json" -Force
(Get-Process explorer | ForEach-Object { "$($_.Id) $($_.StartTime)" }) | Set-Content "$snap\explorer.txt"
# Only the requested toggles are on; everything else off, so the module applies exactly this set.
$all = 'svg-previewer-toggle-setting','svg-thumbnail-toggle-setting','md-previewer-toggle-setting','monaco-previewer-toggle-setting','pdf-previewer-toggle-setting','pdf-thumbnail-toggle-setting','gcode-previewer-toggle-setting','gcode-thumbnail-toggle-setting','bgcode-previewer-toggle-setting','bgcode-thumbnail-toggle-setting','stl-thumbnail-toggle-setting','qoi-previewer-toggle-setting','qoi-thumbnail-toggle-setting'
$props = ($all | ForEach-Object { '"' + $_ + '":{"value":' + $(if ($Toggles -contains $_) { 'true' } else { 'false' }) + '}' }) -join ','
Set-Content $settings ('{"properties":{' + $props + '},"name":"File Explorer","version":"1.0"}') -NoNewline
$psi = New-Object System.Diagnostics.ProcessStartInfo (Resolve-Path $HostExe).Path
$psi.Arguments = "`"$PtDir`" `"PowerToys.powerpreview.dll`""; $psi.UseShellExecute = $false; $psi.RedirectStandardInput = $true; $psi.RedirectStandardOutput = $true; $psi.CreateNoWindow = $true
$p = [System.Diagnostics.Process]::Start($psi)
$lines = New-Object System.Collections.Generic.List[string]; $script:rt = $null
function Drain([int]$ms) { $end = (Get-Date).AddMilliseconds($ms); while ((Get-Date) -lt $end) { if ($null -eq $script:rt) { $script:rt = $p.StandardOutput.ReadLineAsync() }; if ($script:rt.Wait(100)) { $l = $script:rt.Result; $script:rt = $null; if ($null -eq $l) { return }; $lines.Add($l) } } }
try {
    Drain 4000
    $p.StandardInput.WriteLine('enable'); Drain 4000
    $p.StandardInput.WriteLine('config {"name":"File Explorer","version":"1.0","properties":{' + $props + '}}'); Drain 5000
    Export-Keys 'applied'
    $diff = Compare-Object (Get-Content "$snap\classes-before.reg") (Get-Content "$snap\classes-applied.reg") | Where-Object { $_.SideIndicator -eq '=>' -and $_.InputObject -notmatch 'ShellRefresh|PCT|^\s*$' }
    "registry lines added while applied: $(@($diff).Count)"
    $diff | Where-Object { $_.InputObject -match '^\[' } | Select-Object -First 14 | ForEach-Object { '  ' + $_.InputObject }
    "explorer same process: " + (((Get-Process explorer | ForEach-Object { "$($_.Id) $($_.StartTime)" }) -join '|') -eq ((Get-Content "$snap\explorer.txt") -join '|'))
} finally {
    $p.StandardInput.WriteLine('disable'); Drain 6000
    $p.StandardInput.WriteLine('quit'); [void]$p.WaitForExit(8000); if (-not $p.HasExited) { $p.Kill() }
    Copy-Item "$snap\settings.user-original.json" $settings -Force   # the user's own PowerToys settings are restored
    Export-Keys 'after'
}
# The original unApply leaves the (empty) parent keys it created; remove exactly those, only when empty.
Export-Keys 'mid'
foreach ($h in (Compare-Object (Get-Content "$snap\classes-before.reg") (Get-Content "$snap\classes-mid.reg") | Where-Object { $_.SideIndicator -eq '=>' -and $_.InputObject -match '^\[HKEY_CURRENT_USER\\\\' } | ForEach-Object { $_.InputObject.Trim('[',']') -replace '^HKEY_CURRENT_USER','HKCU:' } | Sort-Object Length -Descending)) { if (Test-Path -LiteralPath $h) { $it = Get-Item -LiteralPath $h; if ($it.SubKeyCount -eq 0 -and $it.ValueCount -eq 0) { Remove-Item -LiteralPath $h; "removed empty leftover $h" } } }
Export-Keys 'after'
$d2 = Compare-Object (Get-Content "$snap\classes-before.reg") (Get-Content "$snap\classes-after.reg") | Where-Object { $_.InputObject -notmatch 'ShellRefresh|PCT|^\s*$|@=dword' }
"registry diff vs snapshot after disable (excluding Windows' ShellRefresh bookkeeping): $(@($d2).Count)"; $d2 | Select-Object -First 6 | ForEach-Object { "  $($_.SideIndicator) $($_.InputObject)" }
if ((Test-Path "$snap\previewhandlers-before.reg") -and (Test-Path "$snap\previewhandlers-after.reg")) { "PreviewHandlers key diff vs snapshot: $(@(Compare-Object (Get-Content "$snap\previewhandlers-before.reg") (Get-Content "$snap\previewhandlers-after.reg")).Count)" } else { "PreviewHandlers key: absent before and after" }
"user settings file restored: " + ((Get-FileHash $settings).Hash -eq (Get-FileHash "$snap\settings.user-original.json").Hash)
"explorer unchanged: " + (((Get-Process explorer | ForEach-Object { "$($_.Id) $($_.StartTime)" }) -join '|') -eq ((Get-Content "$snap\explorer.txt") -join '|'))
