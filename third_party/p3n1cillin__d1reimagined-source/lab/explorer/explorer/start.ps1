# SPDX-License-Identifier: GPL-2.0-or-later
# Finds the installed Project Tiger release and runs the explorer with the release's own Python: nothing else has to be installed.
# Works with the PowerShell every Windows has. EXPLORE.bat starts it; what is written after EXPLORE.bat goes on to explore.py.
$ErrorActionPreference = 'Stop'
$keep = Join-Path $env:LOCALAPPDATA 'd1-explorer\app.txt'

# A release folder: the launcher's session script, the world tables and the bundled Python.
function Test-App([string]$Path) {
    if (-not $Path) { return $false }
    foreach ($p in 'tools\launcher\Start-D1Session.ps1', 'ps4\fixtures\56578\worlds\activities.tsv', 'bin\python\python.exe') {
        if (-not (Test-Path -LiteralPath (Join-Path $Path $p) -PathType Leaf -ErrorAction SilentlyContinue)) { return $false }
    }
    $true
}
# The folder itself, or the app folder in it.
function Get-App([string]$Path) {
    if (-not $Path) { return }
    foreach ($p in $Path, (Join-Path $Path 'app'), (Join-Path $Path 'd1reimagined'), (Join-Path $Path 'd1reimagined\app')) { if (Test-App $p) { return (Resolve-Path -LiteralPath $p).ProviderPath } }
}
function Find-App {
    # 1. the one used last time
    if (Test-Path -LiteralPath $keep) { $a = Get-App ((Get-Content -LiteralPath $keep -TotalCount 1) + '').Trim(); if ($a) { return $a } }
    # 2. the launcher, when it is open
    foreach ($p in @(Get-Process Destiny -ErrorAction SilentlyContinue)) { try { $a = Get-App (Split-Path $p.Path); if ($a) { return $a } } catch { } }
    # 3. beside this folder, or above it
    $d = $PSScriptRoot
    while ($d) { $a = Get-App $d; if ($a) { return $a }; $d = Split-Path $d }
    # 4. what the launcher noted about its folders
    foreach ($cfg in 'ProjectTiger', 'd1reimagined' | ForEach-Object { Join-Path $env:APPDATA "$_\paths.json" }) {
        if (-not (Test-Path -LiteralPath $cfg)) { continue }
        try {
            $j = Get-Content -LiteralPath $cfg -Raw | ConvertFrom-Json
            foreach ($v in @($j.PSObject.Properties | ForEach-Object { [string]$_.Value })) {
                $d = $v
                while ($d) { $a = Get-App $d; if ($a) { return $a }; $d = Split-Path $d }
            }
        } catch { }
    }
    # 5. the usual places: the newest release wins
    $roots = @([Environment]::GetFolderPath('Desktop'), [Environment]::GetFolderPath('MyDocuments'), (Join-Path $env:USERPROFILE 'Downloads'), $env:USERPROFILE)
    $roots += @(Get-PSDrive -PSProvider FileSystem -ErrorAction SilentlyContinue | ForEach-Object { $_.Root })
    $found = foreach ($r in ($roots | Where-Object { $_ } | Select-Object -Unique)) {
        Get-ChildItem -LiteralPath $r -Directory -ErrorAction SilentlyContinue | Where-Object { $_.Name -match 'destiny|d1|tiger|reimagined|game' } |
            ForEach-Object { $_.FullName; Get-ChildItem -LiteralPath $_.FullName -Directory -ErrorAction SilentlyContinue | ForEach-Object { $_.FullName } }
    }
    $apps = @($found | ForEach-Object { Get-App $_ } | Where-Object { $_ } | Select-Object -Unique)
    if ($apps.Count) { return ($apps | Sort-Object { (Get-Item -LiteralPath (Join-Path $_ 'tools\launcher\Start-D1Session.ps1')).LastWriteTime } | Select-Object -Last 1) }
}

$app = Find-App
while (-not $app) {
    Write-Host 'Where is Project Tiger? Drag its folder (the one with Destiny.exe) into this window and press Enter.'
    $typed = Read-Host 'Folder'
    if (-not $typed) { exit 1 }
    $app = Get-App $typed.Trim().Trim('"')
    if (-not $app) { Write-Host 'That folder is not a Project Tiger release with its own Python (Destiny.exe, tools, ps4 and bin belong in it).'; Write-Host '' }
}
New-Item -ItemType Directory -Force (Split-Path $keep) | Out-Null
[IO.File]::WriteAllText($keep, $app)
& (Join-Path $app 'bin\python\python.exe') (Join-Path $PSScriptRoot 'explore.py') --app $app @args
exit $LASTEXITCODE
