# SPDX-License-Identifier: GPL-2.0-or-later
"""docs/KNOWN-ISSUES.md is posted to Discord's #known-issues as it is, so it keeps the shape its own header asks for.

  * the first line is "# Known issues: current tester build", and no version number is written anywhere in the file (it would go stale;
    the release page names the current build);
  * the whole file stays under 1,900 characters (a Discord message holds 2,000; the rest is headroom);
  * plain text only: no tables, images or HTML other than the header comment, which Discord would show raw.
"""
from pathlib import Path
import re
import unittest

KNOWN_ISSUES = Path(__file__).resolve().parents[1] / 'docs' / 'KNOWN-ISSUES.md'
LIMIT = 1900


class KnownIssues(unittest.TestCase):
    def setUp(self):
        self.text = KNOWN_ISSUES.read_text(encoding='utf-8')
        self.lines = self.text.splitlines()

    def test_the_first_line_names_the_tester_build(self):
        self.assertEqual(self.lines[0], '# Known issues: current tester build')

    def test_no_release_number_is_written_in_it(self):
        for pattern in (r'\b0\.\d+\.\d+\b', r'(?i)\b(build|version|release|v)\s*\d+\.\d+(\.\d+)?\b'):
            self.assertNotRegex(self.text, pattern, 'a release number goes stale: point at the release page instead')

    def test_it_fits_one_discord_message(self):
        self.assertLess(len(self.text), LIMIT, f'{len(self.text)} characters: trim it under {LIMIT}')

    def test_plain_bullets_only(self):
        body = [line for line in self.lines[1:] if not re.match(r'^<!--.*-->$', line)]
        for line in body:
            self.assertFalse(line.lstrip().startswith('|'), f'a table row: {line!r}')
            self.assertNotIn('![', line, f'an image: {line!r}')
            self.assertNotRegex(line, r'<[a-zA-Z!/]', f'HTML: {line!r}')


if __name__ == '__main__':
    unittest.main()
