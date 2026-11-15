# Update only the existing per-user YDesk files after explicit deployment
# approval. No installer, Run entry, shortcuts or system configuration changes.
param([switch]$Apply,[switch]$Restore)
$ErrorActionPreference = 'Stop'
$root = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..\..'))
$work = Join-Path $root '.local\codex-repair-2026-11-03'
$dest = Join-Path $env:LOCALAPPDATA 'Programs\YDesk'
$exe = Join-Path $dest 'ydesk.exe'
$journalPath = Join-Path $work 'ydesk-update.json'
if (-not (Test-Path -LiteralPath $exe)) { throw 'Existing YDesk installation not found; this is not an installer.' }
function Hash([string]$path) { (Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash }
if ($Restore) {
    $journal = Get-Content -LiteralPath $journalPath -Raw | ConvertFrom-Json
    if ($journal.restored) { 'Already restored.'; return }
    $files = @($journal.files)
    foreach ($f in $files) {
        if ([IO.Path]::GetFullPath($f.target) -ne (Join-Path $dest ([IO.Path]::GetFileName($f.target)))) { throw 'Unexpected restore destination.' }
        if ((Hash $f.target) -ne $f.after -and (Hash $f.target) -ne $f.before) { throw "Newer file preserved: $($f.target)" }
        if ((Hash $f.backup) -ne $f.before) { throw 'Backup hash mismatch.' }
    }
} else {
    if (Test-Path -LiteralPath $journalPath) { throw 'An update journal already exists. Review or restore it before another update.' }
    $sources = @((Join-Path $root '.local\ydesk\ydesk.exe'),(Join-Path $root '.local\ydesk\ydesk.exe.manifest'),(Join-Path $root 'modules\menu-bar\y-menu-bar.json'))
    $files = @(foreach ($source in $sources) {
        $name = [IO.Path]::GetFileName($source)
        $target = Join-Path $dest $name
        if (-not (Test-Path -LiteralPath $target)) { throw "Expected existing file missing: $target" }
        [pscustomobject]@{source=$source; target=$target; before=(Hash $target); after=(Hash $source); backup=(Join-Path $work "installed-before\$name")}
    })
}
$files | Select-Object target,before,after | Format-List
'Runtime effect: quit and restart ONLY YDesk. Top left launchers disappear; existing Dock appearance is retained. Launcher gets the candidate lens material.'
if (-not $Apply) { 'Preview only. No installed files or running processes changed.'; return }
$running = @(Get-Process ydesk -ErrorAction SilentlyContinue)
if (@($running | Where-Object { $_.Path -ne $exe }).Count) { throw 'Another YDesk path is running; refusing to stop it.' }
if (-not $Restore) {
    New-Item -ItemType Directory -Force -Path (Join-Path $work 'installed-before') | Out-Null
    foreach ($f in $files) { Copy-Item -LiteralPath $f.target -Destination $f.backup; if ((Hash $f.backup) -ne $f.before) { throw 'Backup verification failed.' } }
    $journal = [pscustomobject]@{created=[DateTimeOffset]::Now.ToString('o'); restored=$false; files=$files}
    $journal | ConvertTo-Json -Depth 7 | Set-Content -LiteralPath $journalPath -Encoding utf8
}
if ($running.Count) {
    & $exe --quit
    foreach ($p in $running) { if (-not $p.WaitForExit(8000)) { throw 'YDesk did not quit normally. It was not killed; files remain untouched.' } }
}
try {
    foreach ($f in $files) {
        $current = Hash $f.target
        if ($current -ne $f.before -and -not ($Restore -and $current -eq $f.after)) { throw "Concurrent edit: $($f.target)" }
        $source = if ($Restore) {$f.backup} else {$f.source}
        $expected = if ($Restore) {$f.before} else {$f.after}
        if ((Hash $source) -ne $expected) { throw 'Candidate or backup changed after preview.' }
        Copy-Item -LiteralPath $source -Destination $f.target -Force
        if ((Hash $f.target) -ne $expected) { throw 'Copy verification failed.' }
    }
} catch {
    if (-not $Restore) {
        foreach ($f in $files) { if ((Hash $f.target) -eq $f.after) { Copy-Item -LiteralPath $f.backup -Destination $f.target -Force } }
    }
    if ($running.Count) { Start-Process -FilePath $exe -WindowStyle Hidden }
    throw
}
if ($running.Count) { Start-Process -FilePath $exe -WindowStyle Hidden }
if ($Restore) { $journal.restored=$true; $journal | ConvertTo-Json -Depth 7 | Set-Content -LiteralPath $journalPath -Encoding utf8 }
"Files verified. Journal: $journalPath"
