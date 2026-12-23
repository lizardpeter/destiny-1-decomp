# SPDX-License-Identifier: GPL-2.0-or-later
"""The Linux launcher's live mission status (linux/d1-launcher.py), offline: the parse, the labels, and the failure modes of the fetch.

The Windows launcher has the same rules in tools/launcher/src/mission_status.{h,cpp}. PyQt6 is not needed (see test_launcher_live_updates.py);
the fetch is tested with a stand-in for http_open, so nothing touches the network.
"""
import io
import json
import time
import unittest

from test_launcher_live_updates import L


def doc(missions, version=1):
    return json.dumps({"version": version, "missions": missions})


def entry(status, note="", updated="2026-12-12T10:00:00Z"):
    return {"status": status, "note": note, "updated": updated}


class Reply(io.BytesIO):
    def __enter__(self):
        return self

    def __exit__(self, *a):
        return False


class Parse(unittest.TestCase):
    def test_each_status_replaces_the_baked_label(self):
        live = L.parse_mission_status(doc({"168": entry("works"), "170": entry("issues", "no ammo"), "79": entry("broken", "hangs"),
                                          "12": entry("crash", "at the door"), "13": entry("untested")}))
        self.assertEqual(L.mission_marker("untested", live[168]), "(works)")
        self.assertEqual(L.mission_marker("whole-assisted", live[170]), "(issues: no ammo)")
        self.assertEqual(L.mission_marker("whole-assisted", live[79]), "(broken: hangs)")
        self.assertEqual(L.mission_marker("whole-assisted", live[12]), "(crashes: at the door)")
        self.assertEqual(L.mission_marker("whole-assisted", live[13]), "(untested)")

    def test_empty_note(self):
        live = L.parse_mission_status(doc({"1": entry("issues"), "2": entry("broken"), "3": entry("crash"), "4": {"status": "issues"}}))
        self.assertEqual([L.mission_marker("untested", live[i]) for i in (1, 2, 3, 4)], ["(issues)", "(broken)", "(crashes)", "(issues)"])

    def test_note_cap_and_plain_text(self):
        live = L.parse_mission_status(doc({"1": entry("issues", "x" * 300), "2": entry("broken", "<b>hi</b>\x00\n&amp;\x7f")}))
        self.assertEqual(live[1][1], "x" * 100)
        self.assertEqual(L.mission_marker("", live[1]), "(issues: " + "x" * 100 + ")")
        self.assertEqual(live[2][1], "<b>hi</b>&amp;")           # kept as text: the labels are drawn as PlainText, never interpreted

    def test_bidi_format_and_c1_controls_are_dropped(self):
        evil = "a\u202eb\u202ac\u2066d\u2069e\u200ef\u200fg\u0085h\u009fi"
        live = L.parse_mission_status(doc({"1": entry("issues", evil)}))
        self.assertEqual(live[1][1], "abcdefghi")

    def test_works_and_untested_show_no_note(self):
        live = L.parse_mission_status(doc({"1": entry("works", "fine"), "2": entry("untested", "n/a")}))
        self.assertEqual((L.mission_marker("", live[1]), L.mission_marker("", live[2])), ("(works)", "(untested)"))

    def test_unknown_status_or_index_keeps_the_baked_label(self):
        live = L.parse_mission_status(doc({"1": entry("fine"), "x": entry("works"), "0": entry("works"), "70000": entry("works"),
                                          "-3": entry("works"), "5": entry("works"), "6": "works", "7": {"note": "n"}}))
        self.assertEqual(sorted(live), [5])                      # the valid entry stands
        self.assertEqual(L.mission_marker("untested", live.get(1)), "(untested)")
        self.assertEqual(L.mission_marker("untested-stand-in-start", None), "(untested, placeholder start)")
        self.assertEqual(L.mission_marker("whole-assisted", None), "")

    def test_wrong_version_or_shape(self):
        for bad in (doc({"1": entry("works")}, version=2), doc({"1": entry("works")}, version="1"), doc({"1": entry("works")}, version=True),
                    "not json", "", "[]", json.dumps({"version": 1}), json.dumps({"version": 1, "missions": []})):
            self.assertEqual(L.parse_mission_status(bad), {}, bad)

    def test_oversized_body(self):
        big = doc({"1": entry("works", "y" * 100)}) + " " * (L.MISSION_STATUS_MAX_BYTES + 1)
        self.assertEqual(L.parse_mission_status(big), {})


class Fetch(unittest.TestCase):
    def setUp(self):
        self.saved = (L.http_open, L.MISSION_STATUS_TIMEOUT)

    def tearDown(self):
        L.http_open, L.MISSION_STATUS_TIMEOUT = self.saved

    def test_good_answer(self):
        L.http_open = lambda url, accept="*/*", timeout=20, same_host=False: Reply(doc({"1": entry("works")}).encode())
        self.assertEqual(L.parse_mission_status(L.fetch_mission_status_text("https://example.test/api/mission-status")), {1: ("works", "")})

    def test_timeout_gives_nothing(self):
        L.MISSION_STATUS_TIMEOUT = 0.2

        def slow(url, accept="*/*", timeout=20, same_host=False):
            time.sleep(1.0)
            return Reply(doc({"1": entry("works")}).encode())
        L.http_open = slow
        t = time.monotonic()
        self.assertEqual(L.fetch_mission_status_text("https://example.test/x"), "")
        self.assertLess(time.monotonic() - t, 0.9)

    def test_oversized_answer_gives_nothing(self):
        L.http_open = lambda url, accept="*/*", timeout=20: Reply(b" " * (L.MISSION_STATUS_MAX_BYTES + 5000))
        self.assertEqual(L.fetch_mission_status_text("https://example.test/x"), "")

    def test_network_error_gives_nothing(self):
        def boom(url, accept="*/*", timeout=20, same_host=False):
            raise OSError("no route")
        L.http_open = boom
        self.assertEqual(L.fetch_mission_status_text("https://example.test/x"), "")
        self.assertEqual(L.fetch_mission_status_text(""), "")

    def test_bad_json_answer_gives_baked(self):
        L.http_open = lambda url, accept="*/*", timeout=20: Reply(b"<html>502</html>")
        self.assertEqual(L.parse_mission_status(L.fetch_mission_status_text("https://example.test/x")), {})


class Redirect(unittest.TestCase):
    def test_only_the_same_host(self):
        h = L._SameHostRedirect()
        req = L.urllib.request.Request("https://d1reimagined.com/api/mission-status")
        with self.assertRaises(L.UpdateError):
            h.redirect_request(req, None, 302, "Found", {}, "https://evil.example/x")
        self.assertIsNotNone(h.redirect_request(req, None, 302, "Found", {}, "https://d1reimagined.com/other"))


class Url(unittest.TestCase):
    def test_default_and_override(self):
        import os
        saved = {k: os.environ.pop(k, None) for k in (L.MISSION_STATUS_URL_ENV, L.UPDATE_ENV)}
        try:
            self.assertEqual(L.mission_status_url(), "https://d1reimagined.com/api/mission-status")
            os.environ[L.MISSION_STATUS_URL_ENV] = "https://test.example/ms"
            self.assertEqual(L.mission_status_url(), "https://test.example/ms")
            os.environ[L.MISSION_STATUS_URL_ENV] = "http://insecure.example/ms"
            self.assertEqual(L.mission_status_url(), "")
        finally:
            for k, v in saved.items():
                os.environ.pop(k, None)
                if v is not None:
                    os.environ[k] = v


if __name__ == "__main__":
    unittest.main()
