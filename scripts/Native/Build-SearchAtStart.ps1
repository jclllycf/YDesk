$ErrorActionPreference='Stop'
$root=[IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..\..'))
$work=Join-Path $root '.local\search-glass-2026-11-03\search'
& (Join-Path $PSScriptRoot '..\NativeDock\Build-NativeDockMod.ps1') -LocalMod -Source (Join-Path $root 'modules\menu-bar\mods\y-search-at-start.wh.cpp') -OutDir (Join-Path $work '64')
$path=Join-Path $work 'latest-local@y-search-at-start.json'
$manifest=Get-Content -LiteralPath $path -Raw | ConvertFrom-Json
$manifest | Add-Member -NotePropertyName headerSha256 -NotePropertyValue (Get-FileHash -LiteralPath (Join-Path $root 'modules\menu-bar\mods\y-search-placement.h')).Hash
$manifest | ConvertTo-Json | Set-Content -LiteralPath $path -Encoding utf8
