# SPDX-License-Identifier: GPL-2.0-or-later
#requires -Version 7.3
<#
.SYNOPSIS
  Assembles a tester release zip from a clean committed tree and already-built binaries.
.DESCRIPTION
  Layout of ProjectTiger-tester-<Version>.zip (the zip root is the repository snapshot):
    <repo files from `git archive <Commit>`>
    Destiny.exe
    bin/shadPS4/shadPS4.exe (+ the fork build's runtime files, never user/ or config.json)
    bin/servers/{d1-responder,d1-activity-host,shadnet-server,d1-oracle,d1-pkg,d1-relay}.exe
    bin/pwsh/ (the official portable PowerShell 7 zip, pinned below; its LICENSE.txt and ThirdPartyNotices.txt stay)
    bin/python/ (the official python.org Windows embeddable zip, pinned below; its LICENSE.txt stays): runs the item
      manager (tools/item_manager) for the launcher's "Items (This PC)" button, so a tester installs no Python
    tools/item_manager/tim/ (TIM, the built page of tools/tim/build.py; with -TimPage)
    RELEASE.txt, SHA256SUMS.txt (hashes of the bundled files)
  Publish the ZIP and the separate SHA256SUMS.txt beside it: both assets, every release. This second file contains the ZIP's hash for the
  launcher's updater. Use a separate -Out directory for each release. A test pin uses SHA256SUMS-TESTPIN.txt.
  -PwshZip must be the official PowerShell-<version>-win-x64.zip: its SHA-256 is pinned in this script and any other
  file is refused. The pinned zip is exempt from the name, folder and size rules; everything else is not.
  -PythonZip must be the official python-<version>-embed-amd64.zip from https://www.python.org/ftp/python/<version>/ ,
  pinned the same way (required: the launcher's Items button runs the item manager with it).
  It builds nothing, never touches the network and never uploads. It refuses a dirty tracked tree, a missing
  binary, and anything game-shaped (packages, eboot, captures, config.json, keys, files over -MaxFileMB).
  -LauncherExe must carry the release version: the exe holds the text "D1L-VERSION=<version>" (stamped by
  tools/launcher/build.ps1 -Version <version>); an exe built without it or with another version is refused.
  -DryRun lists what would go in and writes nothing.
.EXAMPLE
  pwsh tools/release/New-TesterRelease.ps1 -Version 0.1.0 -LauncherExe <Destiny.exe> -EmulatorDir <fork build folder> `
    -ServerDir <folder with the six server exes> -PwshZip <PowerShell-7.x.y-win-x64.zip> -PythonZip <python-3.x.y-embed-amd64.zip> -ForkCommit <fork sha> -Out <folder>
#>
[CmdletBinding()]
param(
    [Parameter(Mandatory)][ValidatePattern('^\d+\.\d+\.\d+([-+.][0-9A-Za-z.-]+)?$')][string]$Version,
    [string]$Commit = 'HEAD',
    [Parameter(Mandatory)][string]$LauncherExe,
    [Parameter(Mandatory)][string]$EmulatorDir,
    [Parameter(Mandatory)][string]$ServerDir,
    [Parameter(Mandatory)][string]$PwshZip,
    # The pinned python.org embeddable zip (see $Python below): the launcher's Items button runs the item manager with it.
    [Parameter(Mandatory)][string]$PythonZip,
    # Tests only (needs the test pin above): the SHA-256 of a synthetic Python zip.
    [string]$TestPythonSha256,
    # Tests only (needs the test pin above): the SHA-256 of a synthetic SDL3 zip.
    [string]$TestSdlSha256,
    # Optional native bundle (the launcher's "Run without the emulator" option): d1native.exe (native/build-win.ps1) and the official
    # SDL3 Windows zip (pinned below). It goes in bin/native/ under the emulator's file name, which is how the contained boot finds it;
    # OpenSSL comes from the pinned Python zip above (python.org's libssl-3.dll and libcrypto-3.dll). Both parameters, or neither.
    [string]$NativeExe,
    [string]$SdlZip,
    # Optional mission sandbox (the launcher's "Mission sandbox" button) and This PC's mission scripts, which are off without it: the official Node win-x64 zip and a built Blam-Network
    # tiger checkout; tools/release/pack_sandbox.py pins and checks both. -ServerDir then also holds d1-world-geometry.exe.
    # Needs python on PATH. Both parameters, or neither.
    [string]$NodeZip,
    [string]$TigerDir,
    # Optional: TIM, the page tools/tim/build.py writes; it goes in tools/item_manager/tim/, where the item manager looks for it.
    [string]$TimPage,
    # The commit of this repository that the emulator build in -EmulatorDir was made from (emulator/, docs/RELEASING.md).
    [Parameter(Mandatory)][ValidatePattern('^[0-9a-f]{7,40}$')][string]$ForkCommit,
    [string]$Out = (Join-Path (Get-Location) 'dist'),
    [string]$Repo = (Split-Path -Parent (Split-Path -Parent $PSScriptRoot)),
    [int]$MaxFileMB = 50,
    # Tests only: swap the pin so a small synthetic zip can stand in. Both together, or neither, and only with
    # D1_RELEASE_TESTPIN=1 in the environment; the result is marked as not a release (zip name, RELEASE.txt, warning).
    [string]$TestPinVersion,
    [string]$TestPinSha256,
    [switch]$DryRun
)
$ErrorActionPreference = 'Stop'

# The working copy of the PowerShell zip (made below) is removed on every way out.
$pwshWork = $null
$pythonWork = $null
function Remove-PwshWork {
    foreach ($w in @($script:pwshWork, $script:pythonWork)) { if ($w -and (Test-Path -LiteralPath $w)) { Remove-Item -LiteralPath $w -Force -ErrorAction SilentlyContinue } }
}
trap { Remove-PwshWork; break }

# The one pinned PowerShell: the official portable zip from https://github.com/PowerShell/PowerShell/releases
# (the hash is from that release's hashes.sha256). Bumping it means changing these two values together.
$Pwsh = @{ Version = '7.7.0'; Sha256 = '7c74e03b20a75b59715847439d046a6214b1863ee79b187872980f139bb4a05f' }
if ($TestPinVersion -or $TestPinSha256) {
    if (-not ($TestPinVersion -and $TestPinSha256)) { throw 'New-TesterRelease: -TestPinVersion and -TestPinSha256 go together' }
    if ($env:D1_RELEASE_TESTPIN -ne '1') { throw 'New-TesterRelease: -TestPinVersion/-TestPinSha256 are for the tests only (they need D1_RELEASE_TESTPIN=1); a release uses the pinned PowerShell' }
    $Pwsh = @{ Version = $TestPinVersion; Sha256 = $TestPinSha256.ToLowerInvariant() }
    $IsTestPin = $true
    Write-Host 'WARNING: TEST PIN, NOT A RELEASE: the bundled PowerShell is not checked against the official hash.'
}
# The one pinned Python: the official Windows embeddable package from https://www.python.org/downloads/ (PSF licence;
# the standard library is all the item manager needs). python.org publishes sigstore files for it, not a SHA-256, so
# this hash is of the file downloaded from https://www.python.org/ftp/python/<Version>/ and python.exe in it carries
# a valid Python Software Foundation Authenticode signature. Bumping it means changing these two values together.
# The native bundle's SDL3: the official libsdl-org release zip (https://github.com/libsdl-org/SDL/releases), SHA-256 of SDL3-<version>-win32-x64.zip.
$Sdl = @{ Version = '3.4.22'; Sha256 = '274a51d063f1e66dc4a529af80e52e5f9de382be3f045b84f0560d76b277f417' }
$Python = @{ Version = '3.14.11'; Sha256 = '52b9775fe08eb7344068fb2ea161482cd78fdccbbe921603271cd60aaaec5964' }
if ($TestSdlSha256) {
    if (-not $IsTestPin) { throw 'New-TesterRelease: -TestSdlSha256 is for the tests only (it needs -TestPinVersion, -TestPinSha256 and D1_RELEASE_TESTPIN=1)' }
    $Sdl.Sha256 = $TestSdlSha256.ToLowerInvariant()
}
if ($TestPythonSha256) {
    if (-not $IsTestPin) { throw 'New-TesterRelease: -TestPythonSha256 is for the tests only (it needs -TestPinVersion, -TestPinSha256 and D1_RELEASE_TESTPIN=1)' }
    $Python.Sha256 = $TestPythonSha256.ToLowerInvariant()
}
$PythonRequired ='python.exe', 'pythonw.exe', 'LICENSE.txt'
$PwshRequired = 'pwsh.exe', 'LICENSE.txt', 'ThirdPartyNotices.txt'
$ServerExes = 'd1-responder.exe', 'd1-activity-host.exe', 'shadnet-server.exe', 'd1-oracle.exe', 'd1-pkg.exe', 'd1-relay.exe'
$Licence = "Licence: GPL-2.0-or-later. The source for everything in this zip is in this zip (the repository snapshot) and at https://github.com/p3n1cillin/project-tiger-source ; the emulator's source is https://github.com/p3n1cillin/project-tiger-source/tree/$ForkCommit/emulator (the emulator/ folder at that commit); the history of the earlier fork is in that repository under refs/archive/emulator/."
# Names that must never ship, matched on the file name or a folder name of the relative path.
$ForbiddenName = '(?i)\.(pkg|pcap|pcapng|rif|pfs|key|pem|pfx|p12)$|^eboot(\.[^/]*)?$|^config\.json$|^param\.sfo$|\.(elf|self|sprx|sdat|edat|rap|dmp|cap|har)$'
$ForbiddenDir = '(?i)^(sce_sys|\.git)$'

function Fail([string]$m) { throw "New-TesterRelease: $m" }
function Invoke-Git { $o = & git -C $Repo @args 2>&1; if ($LASTEXITCODE -ne 0) { Fail "git $($args -join ' ') failed: $o" }; $o }

# Returns the offending entries of (relative path, size) pairs.
function Get-Forbidden($entries) {
    $limit = [int64]$MaxFileMB * 1MB
    foreach ($e in $entries) {
        $parts = $e.Path -split '/'
        $why = $null
        if ($parts[-1] -match $ForbiddenName) { $why = 'game-shaped or private file name' }
        elseif ($parts.Count -gt 1 -and ($parts[0..($parts.Count - 2)] | Where-Object { $_ -match $ForbiddenDir })) { $why = 'game-shaped or private folder' }
        elseif ($e.Size -gt $limit) { $why = "larger than $MaxFileMB MB" }
        if ($why) { "$($e.Path) ($why)" }
    }
}

# Checks first, so nothing is written for a refused run.
$Repo = (Resolve-Path -LiteralPath $Repo).Path
$sha = (Invoke-Git rev-parse "$Commit^{commit}" | Select-Object -First 1).Trim()
$dirty = Invoke-Git status --porcelain --untracked-files=no
if ($dirty) { Fail "the tracked tree has uncommitted changes; commit or stash them first:`n$($dirty -join "`n")" }

$binaries = [ordered]@{ 'Destiny.exe' = $LauncherExe; 'bin/shadPS4/shadPS4.exe' = (Join-Path $EmulatorDir 'shadPS4.exe') }
foreach ($n in $ServerExes) { $binaries["bin/servers/$n"] = Join-Path $ServerDir $n }
if ([bool]$NodeZip -ne [bool]$TigerDir) { Fail 'the mission sandbox needs both -NodeZip and -TigerDir, or neither' }
if ($NodeZip) {
    $binaries['bin/servers/d1-world-geometry.exe'] = Join-Path $ServerDir 'd1-world-geometry.exe'
    if (-not (Test-Path -LiteralPath $NodeZip -PathType Leaf)) { Fail "missing Node zip: $NodeZip" }
    if (-not (Test-Path -LiteralPath $TigerDir -PathType Container)) { Fail "missing tiger checkout: $TigerDir" }
}
foreach ($k in $binaries.Keys) { if (-not (Test-Path -LiteralPath $binaries[$k] -PathType Leaf)) { Fail "missing binary for ${k}: $($binaries[$k])" } }

# The launcher must report this release's version (build.ps1 -Version): its exe holds "D1L-VERSION=<version>" as a plain string.
$launcherText = [Text.Encoding]::Latin1.GetString([IO.File]::ReadAllBytes($LauncherExe))
$stamped = @([regex]::Matches($launcherText, 'D1L-VERSION=([!-~]*)') | ForEach-Object { $_.Groups[1].Value } | Select-Object -Unique)
if ($stamped -notcontains $Version) {
    Fail "refusing -LauncherExe: it reports version $(if ($stamped) { $stamped -join ', ' } else { '(none)' }), not $Version. Build it with: pwsh tools/launcher/build.ps1 -Version $Version"
}

# The bundled PowerShell: only the pinned zip is accepted, and it must carry the binary and the licence files.
if (-not (Test-Path -LiteralPath $PwshZip -PathType Leaf)) { Fail "missing PowerShell zip: $PwshZip" }
# The zip is copied once; that copy is hashed, listed and extracted, so what is checked is what ships.
$pwshWork = Join-Path ([IO.Path]::GetTempPath()) "d1-pwsh-$([guid]::NewGuid().ToString('N')).zip"
Copy-Item -LiteralPath $PwshZip -Destination $pwshWork
$pwshHash = (Get-FileHash -LiteralPath $pwshWork -Algorithm SHA256).Hash.ToLowerInvariant()
if ($pwshHash -ne $Pwsh.Sha256) { Fail "refusing -PwshZip: its SHA-256 $pwshHash is not the pinned PowerShell $($Pwsh.Version) ($($Pwsh.Sha256))" }
Add-Type -AssemblyName System.IO.Compression.FileSystem
$pz = [IO.Compression.ZipFile]::OpenRead($pwshWork)
try { $pwshEntries = @($pz.Entries | ForEach-Object { $_.FullName }) } finally { $pz.Dispose() }
foreach ($need in $PwshRequired) { if ($pwshEntries -notcontains $need) { Fail "the PowerShell zip has no $need at its top level" } }

# The bundled Python: only the pinned zip, copied once like the PowerShell one.
$pythonEntries = @()
if ($PythonZip) {
    if (-not (Test-Path -LiteralPath $PythonZip -PathType Leaf)) { Fail "missing Python zip: $PythonZip" }
    $pythonWork = Join-Path ([IO.Path]::GetTempPath()) "d1-python-$([guid]::NewGuid().ToString('N')).zip"
    Copy-Item -LiteralPath $PythonZip -Destination $pythonWork
    $pythonHash = (Get-FileHash -LiteralPath $pythonWork -Algorithm SHA256).Hash.ToLowerInvariant()
    if ($pythonHash -ne $Python.Sha256) { Fail "refusing -PythonZip: its SHA-256 $pythonHash is not the pinned Python $($Python.Version) ($($Python.Sha256)). Use python-$($Python.Version)-embed-amd64.zip from https://www.python.org/ftp/python/$($Python.Version)/" }
    $yz = [IO.Compression.ZipFile]::OpenRead($pythonWork)
    try { $pythonEntries = @($yz.Entries | ForEach-Object { $_.FullName }) } finally { $yz.Dispose() }
    foreach ($need in $PythonRequired) { if ($pythonEntries -notcontains $need) { Fail "the Python zip has no $need at its top level" } }
}

# The native bundle (optional): d1native.exe plus the pinned SDL3 zip; OpenSSL is taken from the pinned Python zip checked above.
if ([bool]$NativeExe -ne [bool]$SdlZip) { Fail '-NativeExe and -SdlZip go together' }
if ($NativeExe) {
    if (-not $PythonZip) { Fail 'the native bundle takes its OpenSSL from the pinned Python zip: pass -PythonZip' }
    foreach ($f in $NativeExe, $SdlZip) { if (-not (Test-Path -LiteralPath $f -PathType Leaf)) { Fail "missing native bundle file: $f" } }
    $sdlHash = (Get-FileHash -LiteralPath $SdlZip -Algorithm SHA256).Hash.ToLowerInvariant()
    if ($sdlHash -ne $Sdl.Sha256) { Fail "refusing -SdlZip: its SHA-256 $sdlHash is not the pinned SDL3 $($Sdl.Version) ($($Sdl.Sha256)). Use SDL3-$($Sdl.Version)-win32-x64.zip from https://github.com/libsdl-org/SDL/releases/tag/release-$($Sdl.Version)" }
    $sz = [IO.Compression.ZipFile]::OpenRead((Resolve-Path -LiteralPath $SdlZip).Path)
    try { if (-not ($sz.Entries | Where-Object FullName -eq 'SDL3.dll')) { Fail 'the SDL3 zip has no SDL3.dll at its top level' } } finally { $sz.Dispose() }
    foreach ($need in 'libssl-3.dll', 'libcrypto-3.dll') { if ($pythonEntries -notcontains $need) { Fail "the Python zip has no $need at its top level" } }
}

# Emulator runtime files: an allow list. shadPS4.exe and top-level *.dll files go in; anything else beside it
# (backups, notes, user data, config, build leftovers, folders) is refused, never swept in.
$emuRoot = (Resolve-Path -LiteralPath $EmulatorDir).Path
$emuAll = @(Get-ChildItem -LiteralPath $emuRoot -Force)
$emuUnexpected = @($emuAll | Where-Object { $_.PSIsContainer -or ($_.Name -ne 'shadPS4.exe' -and $_.Extension -ne '.dll') } | ForEach-Object { $_.Name })
if ($emuUnexpected) { Fail "unexpected file in the emulator folder: $($emuUnexpected -join ', '); add it to the allow list or remove it" }
$emuExtra = @($emuAll | Where-Object { $_.Name -ne 'shadPS4.exe' } | ForEach-Object {
    [pscustomobject]@{ Path = "bin/shadPS4/$($_.Name)"; Size = $_.Length; Source = $_.FullName } })

# TIM's files go the same way as the emulator's: under the same name and size rules, and listed in SHA256SUMS.txt.
if ($TimPage) {
    foreach ($need in 'index.html', 'LICENSE.txt', 'THIRD-PARTY-LICENSES.txt') { if (-not (Test-Path -LiteralPath (Join-Path $TimPage $need) -PathType Leaf)) { Fail "the TIM page has no ${need}: $TimPage" } }
    $timRoot = (Resolve-Path -LiteralPath $TimPage).Path
    $emuExtra += @(Get-ChildItem -LiteralPath $timRoot -Recurse -File -Name | ForEach-Object {
        [pscustomobject]@{ Path = 'tools/item_manager/tim/' + ($_ -replace '\\', '/'); Size = (Get-Item -LiteralPath (Join-Path $timRoot $_)).Length; Source = (Join-Path $timRoot $_) } })
}

# The repository snapshot, listed from the commit itself.
$tree = (Invoke-Git ls-tree -r -l -z $Commit) -join ''
$repoEntries = foreach ($rec in ($tree -split "`0" | Where-Object { $_ })) {
    if ($rec -match '^\d+ (blob|commit) \S+\s+(\S+)\t(.+)$') { [pscustomobject]@{ Path = $Matches[3]; Size = $(if ($Matches[2] -eq '-') { 0 } else { [int64]$Matches[2] }) } }
}
$bad = @(Get-Forbidden (@($repoEntries) + @($emuExtra)))
if ($bad) { Fail "refusing: forbidden content would be published:`n  $($bad -join "`n  ")" }

$zipName = "ProjectTiger-tester-$Version$(if ($IsTestPin) { '-TESTPIN' }).zip"
$zipSumsName = if ($IsTestPin) { 'SHA256SUMS-TESTPIN.txt' } else { 'SHA256SUMS.txt' }
if ($DryRun) {
    Remove-PwshWork
    Write-Host "Dry run: $zipName from $($sha.Substring(0, 12)) (nothing written)"
    Write-Host "  repository snapshot: $(@($repoEntries).Count) files"
    foreach ($k in $binaries.Keys) { Write-Host "  $k  <-  $(Split-Path -Leaf $binaries[$k])" }
    foreach ($x in $emuExtra) { Write-Host "  $($x.Path)" }
    Write-Host "  bin/pwsh/  <-  PowerShell $($Pwsh.Version) ($($pwshEntries.Count) entries, hash verified)"
    if ($PythonZip) { Write-Host "  bin/python/  <-  Python $($Python.Version) embeddable ($($pythonEntries.Count) entries, hash verified)" }
    if ($NativeExe) { Write-Host "  bin/native/  <-  $(Split-Path -Leaf $NativeExe) as shadPS4.exe, SDL3 $($Sdl.Version) (hash verified), OpenSSL from the Python zip, mods/ (the commit's mods)" }
    if ($NodeZip) { Write-Host '  bin/node/ and third-party/Blam-Network_tiger/  <-  the mission sandbox (tools/release/pack_sandbox.py)' }
    Write-Host '  RELEASE.txt'; Write-Host '  SHA256SUMS.txt'
    Write-Host "  beside the ZIP: $zipSumsName"
    return
}

New-Item -ItemType Directory -Force -Path $Out | Out-Null
$Out = (Resolve-Path -LiteralPath $Out).Path
$stage = Join-Path $Out ".stage-$([guid]::NewGuid().ToString('N'))"
$tmpZip = Join-Path $Out ".snapshot-$([guid]::NewGuid().ToString('N')).zip"
$archiveTemp = "$stage.zip"
$zipSumsTemp = "$stage.sha256"
try {
    Invoke-Git archive --format=zip -o $tmpZip $Commit | Out-Null
    Expand-Archive -LiteralPath $tmpZip -DestinationPath $stage
    Remove-Item -LiteralPath $tmpZip -Force

    foreach ($x in $emuExtra) {
        $dest = Join-Path $stage $x.Path
        New-Item -ItemType Directory -Force -Path (Split-Path -Parent $dest) | Out-Null
        Copy-Item -LiteralPath $x.Source -Destination $dest
    }
    # Last look at the staged tree before the executables go in.
    # -Name gives paths relative to the folder. Cutting them from FullName goes wrong when the folder is given by its short
    # Windows name (RUNNER~1): FullName is the long one.
    $staged = Get-ChildItem -LiteralPath $stage -Recurse -File -Name | ForEach-Object {
        [pscustomobject]@{ Path = ($_ -replace '\\', '/'); Size = (Get-Item -LiteralPath (Join-Path $stage $_) -Force).Length } }
    $bad = @(Get-Forbidden $staged)
    if ($bad) { Fail "refusing: forbidden content in the staging tree:`n  $($bad -join "`n  ")" }

    foreach ($k in $binaries.Keys) {
        $dest = Join-Path $stage $k
        New-Item -ItemType Directory -Force -Path (Split-Path -Parent $dest) | Out-Null
        Copy-Item -LiteralPath $binaries[$k] -Destination $dest
    }

    # PowerShell goes in last and unchecked by the name rules above: it is exempt only because it is the pinned zip.
    $pwshDir = Join-Path $stage 'bin/pwsh'
    [IO.Compression.ZipFile]::ExtractToDirectory($pwshWork, $pwshDir)
    foreach ($need in $PwshRequired) { if (-not (Test-Path -LiteralPath (Join-Path $pwshDir $need) -PathType Leaf)) { Fail "bin/pwsh/$need is missing after extraction" } }
    $pwshFiles = @(Get-ChildItem -LiteralPath $pwshDir -Recurse -File -Name | ForEach-Object { 'bin/pwsh/' + ($_ -replace '\\', '/') })

    $pythonFiles = @()
    if ($PythonZip) {
        $pythonDir = Join-Path $stage 'bin/python'
        [IO.Compression.ZipFile]::ExtractToDirectory($pythonWork, $pythonDir)
        foreach ($need in $PythonRequired) { if (-not (Test-Path -LiteralPath (Join-Path $pythonDir $need) -PathType Leaf)) { Fail "bin/python/$need is missing after extraction" } }
        $pythonFiles = @(Get-ChildItem -LiteralPath $pythonDir -Recurse -File -Name | ForEach-Object { 'bin/python/' + ($_ -replace '\\', '/') })
    }

    $nativeFiles = @()
    if ($NativeExe) {
        $nativeDir = Join-Path $stage 'bin/native'
        New-Item -ItemType Directory -Force -Path $nativeDir | Out-Null
        Copy-Item -LiteralPath $NativeExe -Destination (Join-Path $nativeDir 'shadPS4.exe')
        $sz = [IO.Compression.ZipFile]::OpenRead((Resolve-Path -LiteralPath $SdlZip).Path)
        try { foreach ($n in 'SDL3.dll', 'LICENSE.txt') { [IO.Compression.ZipFileExtensions]::ExtractToFile($sz.GetEntry($n), (Join-Path $nativeDir $n), $true) } } finally { $sz.Dispose() }
        foreach ($n in 'libssl-3.dll', 'libcrypto-3.dll') { Copy-Item -LiteralPath (Join-Path $pythonDir $n) -Destination $nativeDir }
        $nativeFiles = @('shadPS4.exe', 'SDL3.dll', 'LICENSE.txt', 'libssl-3.dll', 'libcrypto-3.dll') | ForEach-Object { "bin/native/$_" }
        # The game takes the mods beside it: every mod of the released commit (a folder of mods/ with a mod.json).
        $mods = @(Get-ChildItem -LiteralPath (Join-Path $stage 'mods') -Directory -ErrorAction SilentlyContinue | Where-Object { Test-Path -LiteralPath (Join-Path $_.FullName 'mod.json') })
        if (-not $mods) { Fail 'the commit has no mods (mods/<name>/mod.json) for the native bundle' }
        foreach ($m in $mods) {
            foreach ($f in Get-ChildItem -LiteralPath $m.FullName -Recurse -File -Name) {
                $rel = "bin/native/mods/$($m.Name)/$($f -replace '\\', '/')"
                New-Item -ItemType Directory -Force -Path (Split-Path -Parent (Join-Path $stage $rel)) | Out-Null
                Copy-Item -LiteralPath (Join-Path $m.FullName $f) -Destination (Join-Path $stage $rel)
                $nativeFiles += $rel
            }
        }
    }

    # The mission sandbox goes in like PowerShell: after the name and size rules, from pinned inputs only.
    $sandboxFiles = @()
    if ($NodeZip) {
        $sandboxFiles = @(& python -I (Join-Path $PSScriptRoot 'pack_sandbox.py') $stage --tiger $TigerDir --node "win-x64=$NodeZip")
        if ($LASTEXITCODE -ne 0) { Fail 'pack_sandbox.py failed (see above)' }
    }

    $exeLines = foreach ($k in $binaries.Keys) { '{0}  {1}' -f (Get-FileHash -LiteralPath (Join-Path $stage $k) -Algorithm SHA256).Hash.ToLowerInvariant(), $k }
    $release = @(
        "Project Tiger tester release $Version"
        if ($IsTestPin) { 'TEST PIN, NOT A RELEASE: the bundled PowerShell was not checked against the official hash.' }
        ''
        "Source commit (project-tiger-source): $sha"
        "Emulator commit (project-tiger-source, emulator/): $ForkCommit"
        "Build date (UTC): $([DateTime]::UtcNow.ToString('yyyy-MM-ddTHH:mm:ssZ'))"
        ''
        'SHA-256 of every executable:'
        $exeLines
        ''
        "Bundled PowerShell $($Pwsh.Version) in bin/pwsh/ (the official portable zip, SHA-256 $($Pwsh.Sha256)). Licence: MIT; bin/pwsh/LICENSE.txt and bin/pwsh/ThirdPartyNotices.txt are its own. Source: https://github.com/PowerShell/PowerShell/releases/tag/v$($Pwsh.Version)"
        if ($PythonZip) { "Bundled Python $($Python.Version) in bin/python/ (the official python.org embeddable zip, SHA-256 $($Python.Sha256)). Licence: Python Software Foundation License; bin/python/LICENSE.txt is its own. Source: https://www.python.org/downloads/release/python-$($Python.Version -replace '\.', '')/. It runs only tools/item_manager." }
        if ($NativeExe) { "Native bundle (optional) in bin/native/: d1native (native/, GPL-2.0-or-later) as shadPS4.exe, SDL3 $($Sdl.Version) (the official libsdl-org zip, SHA-256 $($Sdl.Sha256); zlib licence, bin/native/LICENSE.txt), and OpenSSL's libssl-3.dll and libcrypto-3.dll from the bundled Python (Apache-2.0). Its mods (all off until switched on) are in bin/native/mods/." }
        if ($NodeZip) { 'Mission sandbox: the official Node program in bin/node/ (its LICENSE beside it) and Blam Network''s poodle, gibbon and BullShcript (MIT) with @craftycodie/cstruct (MIT) in third-party/; versions and hashes are in tools/release/pack_sandbox.py, licences in THIRD_PARTY.md.' }
        if ($TimPage) { 'TIM, the Tiger Item Manager, in tools/item_manager/tim/: Destiny Item Manager (https://github.com/DestinyItemManager/DIM, MIT) at the commit pinned in tools/tim/build.py, with tools/tim/tim.patch. Its licences are beside it.' }
        ''
        $Licence
        'Bring your own game: this release contains no game files, keys or captures. You need your own legally obtained dump of Destiny for PS4 at build 56578 (CUSA00219 is the confirmed region; setup accepts any known region whose executable is that build). See docs/TESTING.md.'
        'Not affiliated with Bungie.'
    ) -join "`n"
    $utf8 = New-Object System.Text.UTF8Encoding($false)
    [IO.File]::WriteAllText((Join-Path $stage 'RELEASE.txt'), $release + "`n", $utf8)

    # SHA256SUMS.txt: every file we added to the snapshot (binaries, runtime files, RELEASE.txt).
    $added = @($binaries.Keys) + @($emuExtra.Path) + $pwshFiles + $pythonFiles + $nativeFiles + $sandboxFiles + 'RELEASE.txt' | Sort-Object -Unique
    $sums = foreach ($p in $added) { '{0}  {1}' -f (Get-FileHash -LiteralPath (Join-Path $stage $p) -Algorithm SHA256).Hash.ToLowerInvariant(), $p }
    [IO.File]::WriteAllText((Join-Path $stage 'SHA256SUMS.txt'), ($sums -join "`n") + "`n", $utf8)

    $zip = Join-Path $Out $zipName
    $zipSums = Join-Path $Out $zipSumsName
    Add-Type -AssemblyName System.IO.Compression.FileSystem
    [IO.Compression.ZipFile]::CreateFromDirectory($stage, $archiveTemp, [IO.Compression.CompressionLevel]::Optimal, $false)
    $zipSha = (Get-FileHash -LiteralPath $archiveTemp -Algorithm SHA256).Hash.ToLowerInvariant()
    $sumsText = "$zipSha  $zipName`n"
    [IO.File]::WriteAllText($zipSumsTemp, $sumsText, $utf8)
    [IO.File]::Move($archiveTemp, $zip, $true)
    [IO.File]::Move($zipSumsTemp, $zipSums, $true)
    Write-Host $zip
    Write-Host $zipSums
    Write-Host "sha256 $zipSha"
}
finally {
    Remove-PwshWork
    if (Test-Path -LiteralPath $stage) { Remove-Item -LiteralPath $stage -Recurse -Force }
    if (Test-Path -LiteralPath $tmpZip) { Remove-Item -LiteralPath $tmpZip -Force }
    if (Test-Path -LiteralPath $archiveTemp) { Remove-Item -LiteralPath $archiveTemp -Force }
    if (Test-Path -LiteralPath $zipSumsTemp) { Remove-Item -LiteralPath $zipSumsTemp -Force }
}
