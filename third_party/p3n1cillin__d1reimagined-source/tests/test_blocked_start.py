# SPDX-License-Identifier: GPL-2.0-or-later
"""Start-D1ContainedBoot.ps1's refusal when Windows won't start a release program (Get-D1BlockedStartHint), offline.

On a tester's Windows 11 PC (0.1.15) a security program blocked d1-relay.exe while it loaded, and the start was refused with
a bare "This command cannot be run due to the error: Access is denied." The hint names the cause and what to do instead.
"""
import re
import tempfile
import unittest
from pathlib import Path

from test_hosted_session import BOOT, EXTRACT, PWSH, run_pwsh

DIAG = Path(__file__).resolve().parents[1] / 'tools' / 'launcher' / 'tests' / 'diag_tests.cpp'


@unittest.skipUnless(PWSH, 'pwsh is not installed')
class BlockedStartHint(unittest.TestCase):
    def hint(self, message):
        with tempfile.TemporaryDirectory() as tmp:
            drv = Path(tmp) / 'driver.ps1'
            drv.write_text(EXTRACT + f"Get-D1BlockedStartHint 'd1-relay.exe' '{message}'\n", encoding='utf-8')
            r = run_pwsh(['-File', str(drv)], {'D1_TEST_SRC': str(BOOT), 'D1_TEST_FUNCS': 'Get-D1BlockedStartHint'})
            self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
            return r.stdout

    def test_access_denied_names_the_security_block(self):
        out = self.hint('This command cannot be run due to the error: Access is denied.')
        self.assertIn('Refusing: Windows would not start d1-relay.exe', out)
        self.assertIn('Allow the release folder in your security program', out)

    def test_other_errors_pass_through(self):
        out = self.hint('The system cannot find the file specified.')
        self.assertIn('Hosted servers: d1-relay.exe could not start: The system cannot find the file specified.', out)
        self.assertNotIn('security program', out)

    def test_a_blocked_local_server_is_named_and_the_others_are_stopped(self):
        with tempfile.TemporaryDirectory() as tmp:
            drv = Path(tmp) / 'driver.ps1'
            drv.write_text(EXTRACT + """
$ErrorActionPreference = 'Stop'
function Start-Process { [CmdletBinding()] param($FilePath, $ArgumentList, [switch]$PassThru, $WindowStyle, $RedirectStandardOutput, $RedirectStandardError)
    throw 'This command cannot be run due to the error: Access is denied.' }
function Stop-WinServers { 'STOPPED' | Out-Host }
try { Start-D1Server (Join-Path 'bin' 'd1-activity-host.exe') @('serve') 'o' 'e' } catch { $_.Exception.Message }
""", encoding='utf-8')
            r = run_pwsh(['-File', str(drv)], {'D1_TEST_SRC': str(BOOT), 'D1_TEST_FUNCS': 'Get-D1BlockedStartHint,Start-D1Server'})
            self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
            self.assertIn('STOPPED', r.stdout)
            self.assertIn('Refusing: Windows would not start d1-activity-host.exe', r.stdout)
            self.assertIn('security program', r.stdout)

    def test_the_windows_code_decides_in_any_language(self):
        with tempfile.TemporaryDirectory() as tmp:
            drv = Path(tmp) / 'driver.ps1'
            drv.write_text(EXTRACT + """
foreach ($c in 5, 225, 1260) {
    $inner = [ComponentModel.Win32Exception]::new($c, 'Zugriff verweigert')
    Get-D1BlockedStartHint 'shadPS4.exe' 'Zugriff verweigert' -Exception ([Exception]::new('outer', $inner))
    # Start-Process keeps only Windows' own text, in the language of this Windows
    Get-D1BlockedStartHint 'd1-relay.exe' "prefix: $([ComponentModel.Win32Exception]::new($c).Message)"
}
Get-D1BlockedStartHint 'shadPS4.exe' 'Datei nicht gefunden' -Exception ([ComponentModel.Win32Exception]::new(2))
""", encoding='utf-8')
            r = run_pwsh(['-File', str(drv)], {'D1_TEST_SRC': str(BOOT), 'D1_TEST_FUNCS': 'Get-D1BlockedStartHint'})
            self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
            for code in (5, 225, 1260):
                self.assertIn(f'would not start shadPS4.exe (Windows error {code}): ', r.stdout)
                self.assertIn(f'would not start d1-relay.exe (Windows error {code}): ', r.stdout)
            self.assertIn('could not start: Datei nicht gefunden', r.stdout)

    def test_the_launcher_window_is_tested_with_this_text(self):
        # diag_tests.cpp puts these lines through the window's filter: they must stay what the script writes.
        cpp = dict(re.findall(r'const std::string (kBlocked\w+) = "(Refusing: [^"]*)";', DIAG.read_text(encoding='utf-8')))
        with tempfile.TemporaryDirectory() as tmp:
            drv = Path(tmp) / 'driver.ps1'
            drv.write_text(EXTRACT + """
function Get-ItemProperty { throw 'not this PC''s Smart App Control setting' }
foreach ($n in 'shadPS4.exe', 'd1-relay.exe') {
    (Get-D1BlockedStartHint $n 'x' -Exception ([ComponentModel.Win32Exception]::new(5))) -split "`n" | Select-Object -First 1
}
""", encoding='utf-8')
            r = run_pwsh(['-File', str(drv)], {'D1_TEST_SRC': str(BOOT), 'D1_TEST_FUNCS': 'Get-D1BlockedStartHint'})
            self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
            self.assertEqual(r.stdout.splitlines(), [cpp.get('kBlockedEmulator'), cpp.get('kBlockedRelay')])

    def test_every_program_the_boot_starts_uses_it(self):
        text = BOOT.read_text(encoding='utf-8')
        self.assertEqual(text.count('Start-Process -FilePath'), 2)   # the relay and Start-D1Server, which both name a blocked program
        self.assertRegex(text, r'Get-D1BlockedStartHint \(Split-Path \$exe -Leaf\) \$emuStartError .*\$emuStartException\)')

    def test_the_relay_start_uses_it(self):
        text = BOOT.read_text(encoding='utf-8')
        self.assertIn("throw (Get-D1BlockedStartHint 'd1-relay.exe' $_.Exception.Message -Exception $_.Exception)", text)


if __name__ == '__main__':
    unittest.main()
