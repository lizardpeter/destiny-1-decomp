# SPDX-License-Identifier: GPL-2.0-or-later
"""Play is refused only for this install's own emulator and servers (Start-D1Session.ps1), offline.

A player who has another shadPS4 open for something else must still be able to press Play. The two functions that decide it are
cut out of the script by its syntax tree and run against throwaway copies of a harmless Windows program renamed to zzprobe.exe:
one in a folder that stands for the install, one elsewhere. The copies are named zzprobe.exe, not shadPS4.exe, so that a real launcher's
own check never sees them (the functions take the names to look for). Nothing of the project is started; the copies are stopped by process id.
"""
import json
import os
import re
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path

REPO = Path(__file__).resolve().parents[1]
SESSION = REPO / 'tools' / 'launcher' / 'Start-D1Session.ps1'
PWSH = shutil.which('pwsh')
WINDOWS = os.name == 'nt'

DRIVER = r'''
param([string]$Script, [string]$Own, [string]$Other, [string]$Dummy)
$ErrorActionPreference = 'Stop'
$ast = [Management.Automation.Language.Parser]::ParseFile($Script, [ref]$null, [ref]$null)
foreach ($n in 'ConvertTo-D1LongPath', 'Get-D1OwnRunningProcess', 'Get-D1OwnRunningText') {
    $f = $ast.Find({ param($a) $a -is [Management.Automation.Language.FunctionDefinitionAst] -and $a.Name -eq $n }, $true)
    if (-not $f) { throw "missing $n" }
    . ([scriptblock]::Create($f.Extent.Text))
}
New-Item -ItemType Directory -Force (Join-Path $Own 'emu'), (Join-Path $Other 'emu') | Out-Null
$ownExe = Join-Path $Own 'emu\zzprobe.exe'; $otherExe = Join-Path $Other 'emu\zzprobe.exe'
Copy-Item $Dummy $ownExe; Copy-Item $Dummy $otherExe
$started = @()
try {
    $none = @(Get-D1OwnRunningProcess @('zzprobe') @((Join-Path $Own 'emu')))
    $o = Start-Process $otherExe -ArgumentList '-n', '40', '127.0.0.1' -WindowStyle Hidden -PassThru; $started += $o
    Start-Sleep -Milliseconds 600
    $onlyOther = @(Get-D1OwnRunningProcess @('zzprobe') @((Join-Path $Own 'emu')))
    $m = Start-Process $ownExe -ArgumentList '-n', '40', '127.0.0.1' -WindowStyle Hidden -PassThru; $started += $m
    Start-Sleep -Milliseconds 600
    $both = @(Get-D1OwnRunningProcess @('zzprobe') @((Join-Path $Own 'emu')))
    $wrongName = @(Get-D1OwnRunningProcess @('d1-zzother') @((Join-Path $Own 'emu')))
    # The install reached through a junction: the same folder, so a process running from it still counts.
    $junc = Join-Path $Own 'junc'
    cmd /c mklink /J "$junc" (Join-Path $Own 'emu') | Out-Null
    $viaJunction = if (Test-Path -LiteralPath (Join-Path $junc 'zzprobe.exe')) { @(Get-D1OwnRunningProcess @('zzprobe') @($junc)).Count } else { -1 }
    # A sibling folder that only shares the start of the name is not the install.
    New-Item -ItemType Directory -Force (Join-Path $Own 'rel'), (Join-Path $Own 'rel2') | Out-Null
    Copy-Item $Dummy (Join-Path $Own 'rel2\zzprobe.exe')
    $r2 = Start-Process (Join-Path $Own 'rel2\zzprobe.exe') -ArgumentList '-n', '40', '127.0.0.1' -WindowStyle Hidden -PassThru; $started += $r2
    Start-Sleep -Milliseconds 600
    $sibling = @(Get-D1OwnRunningProcess @('zzprobe') @((Join-Path $Own 'rel')) | Where-Object { $_.Id -eq $r2.Id }).Count
    $siblingOwn = @(Get-D1OwnRunningProcess @('zzprobe') @((Join-Path $Own 'rel2')) | Where-Object { $_.Id -eq $r2.Id }).Count
    $noFolders = @(Get-D1OwnRunningProcess @('zzprobe') @())
    $text = Get-D1OwnRunningText $both
    $textUnknown = Get-D1OwnRunningText $noFolders -FoldersUnknown
    [pscustomobject]@{ none = $none.Count; onlyOther = $onlyOther.Count; both = @($both | ForEach-Object { $_.Id }); mine = $m.Id; other = $o.Id
        wrongName = $wrongName.Count; noFolders = $noFolders.Count; viaJunction = $viaJunction; sibling = $sibling; siblingOwn = $siblingOwn; text = $text; textUnknown = $textUnknown } | ConvertTo-Json -Compress
} finally {
    foreach ($p in $started) { try { Stop-Process -Id $p.Id -Force -ErrorAction SilentlyContinue } catch { } }
}
'''


@unittest.skipUnless(PWSH and WINDOWS, 'needs pwsh on Windows (it runs a renamed copy of a Windows program)')
class OwnProcessesOnly(unittest.TestCase):
    def test_another_emulator_does_not_block_play_but_this_installs_does(self):
        dummy = Path(os.environ.get('SystemRoot', r'C:\Windows')) / 'System32' / 'PING.EXE'
        if not dummy.is_file():
            self.skipTest('no ping.exe to copy')
        with tempfile.TemporaryDirectory() as tmp:
            tmp = Path(tmp)
            driver = tmp / 'driver.ps1'
            driver.write_text(DRIVER, encoding='utf-8')
            r = subprocess.run([PWSH, '-NoProfile', '-File', str(driver), str(SESSION), str(tmp / 'own'), str(tmp / 'other'), str(dummy)],
                               capture_output=True, text=True, stdin=subprocess.DEVNULL, timeout=120)
            self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
            got = json.loads(r.stdout.strip().splitlines()[-1])
        self.assertEqual(got['none'], 0)
        self.assertEqual(got['onlyOther'], 0, 'a shadPS4 from another folder must not block Play')
        self.assertEqual(got['both'], [got['mine']] if not isinstance(got['both'], int) else got['both'])
        self.assertNotIn(got['other'], got['both'] if isinstance(got['both'], list) else [got['both']])
        self.assertEqual(got['wrongName'], 0)
        if got['viaJunction'] == -1:
            print('junction not created: the junction case was skipped')
        else:
            self.assertGreaterEqual(got['viaJunction'], 1, 'a folder reached through a junction is the same folder')
        self.assertEqual(got['sibling'], 0, 'rel2 is not inside rel')
        self.assertEqual(got['siblingOwn'], 1)
        self.assertGreaterEqual(got['noFolders'], 2, 'with no folders known it falls back to refusing by name')
        self.assertIn('could not be read', got['textUnknown'])
        self.assertNotIn('Other emulator windows', got['textUnknown'])
        self.assertIn('process id %d' % got['mine'], got['text'])
        self.assertIn('Task Manager', got['text'])
        self.assertNotIn('lab run', got['text'])

    def test_the_script_uses_it_and_no_longer_refuses_by_name_alone(self):
        text = SESSION.read_text(encoding='utf-8')
        self.assertIn('Get-D1OwnRunningProcess $ownNames $ownFolders', text)
        self.assertNotRegex(text, r'Get-Process shadPS4, d1-activity-host')
        self.assertNotIn('A lab run is active', text)


if __name__ == '__main__':
    unittest.main()
