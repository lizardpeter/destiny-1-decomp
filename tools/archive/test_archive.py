#!/usr/bin/env python3
"""Offline tests of tools/archive/bungie_archive.py (CI: .github/workflows/tools.yml).

A local HTTP server stands in for Bungie.net, so the downloader's own rules are checked without the network or a
key:
1. A file named by its MD5 is kept and marked checked; one whose content does not match is deleted and listed as
   failed; a name shaped like a version-4 UUID is kept unchecked; other names are kept unchecked; a 404 and an
   unsafe path are listed as failed. index.tsv and failed.tsv are compared whole.
2. A second run downloads nothing it already has (resume).
3. A refused Platform call (an HTTP error with Bungie's JSON body) is returned as that body, not raised.
4. gear_paths names every gear, geometry, texture, plate-region and shader file of a synthetic asset database.
"""
import hashlib
import http.server
import json
import os
import sqlite3
import sys
import tempfile
import threading
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import bungie_archive as ba  # noqa: E402

GOOD = b"gear file"
GOOD_NAME = hashlib.md5(GOOD).hexdigest()
BAD_NAME = hashlib.md5(b"something else").hexdigest()
UUID_NAME = "026cca8bb5d843f295114e0f88d1b289"  # a real vendor image name: version-4 UUID, not an MD5
FILES = {
    f"/common/gear/{GOOD_NAME}.js": GOOD,
    f"/common/gear/{BAD_NAME}.js": b"damaged",
    f"/img/vendor/{UUID_NAME}.png": b"vendor icon",
    "/img/theme/icon_sm.png": b"named icon",
}
REFUSED = {"ErrorCode": 1601, "ErrorStatus": "DestinyAccountNotFound", "Message": "not found"}
hits = []


class Server(http.server.BaseHTTPRequestHandler):
    def do_GET(self):
        hits.append(self.path)
        if self.path.startswith("/Platform/"):
            body = json.dumps(REFUSED).encode()
            self.send_response(404)
        elif self.path in FILES:
            body = FILES[self.path]
            self.send_response(200)
        else:
            body = b"missing"
            self.send_response(404)
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)

    def log_message(self, *args):
        pass


def test_downloads(host):
    os.environ["BUNGIE_API_KEY"] = "test"
    with tempfile.TemporaryDirectory() as tmp:
        wanted = sorted(FILES) + ["/img/gone.png", "/img/../escape.png"]
        a = ba.Archive(tmp, 4)
        a.get_all("d1", wanted, "test")
        a.write_index()
        index = (Path(tmp) / "d1" / "index.tsv").read_text()
        row = lambda p, v: f"{p}\t{len(FILES[p])}\t{hashlib.sha256(FILES[p]).hexdigest()}\t{v}\n"
        assert index == ("path\tsize\tsha256\tverified\n" + row(f"/common/gear/{GOOD_NAME}.js", "md5")
                         + row("/img/theme/icon_sm.png", "-") + row(f"/img/vendor/{UUID_NAME}.png", "-")), index
        failed = (Path(tmp) / "d1" / "failed.tsv").read_text()
        assert failed == (f"/common/gear/{BAD_NAME}.js\tmd5 does not match the name\n"
                          "/img/../escape.png\tunsafe path\n"
                          "/img/gone.png\tHTTP Error 404: Not Found\n"), failed
        assert not (Path(tmp) / "d1" / "common" / "gear" / f"{BAD_NAME}.js").exists()
        assert (Path(tmp) / "d1" / "common" / "gear" / f"{GOOD_NAME}.js").read_bytes() == GOOD

        hits.clear()
        again = ba.Archive(tmp, 4)
        again.get_all("d1", sorted(FILES), "test")
        assert sorted(hits) == [f"/common/gear/{BAD_NAME}.js"], hits  # only the rejected file is fetched again
        assert again.done["d1"] == a.done["d1"]

        assert a.api("/Platform/Destiny2/2/Profile/1/") == REFUSED


def test_gear_paths():
    with tempfile.TemporaryDirectory() as tmp:
        db = sqlite3.connect(Path(tmp) / "asset.sqlite")
        db.execute("CREATE TABLE DestinyGearAssetsDefinition (id INTEGER, json BLOB)")
        rows = [{"gear": ["g1.js"], "content": [{"geometry": ["m1.tgxm"], "textures": ["t1.tgxm.bin"],
                                                 "plate_regions": ["p1.png"], "shaders": ["s1.js"]}]},
                {"gear": ["g2.js"], "content": [{"textures": ["t2.tgxm.bin"]}, {"geometry": ["m2.tgxm"]}]}]
        for i, r in enumerate(rows):
            db.execute("INSERT INTO DestinyGearAssetsDefinition VALUES (?, ?)", (i, json.dumps(r).encode()))
        db.commit()
        db.close()
        cdn = {"Gear": "/g", "Geometry": "/m", "Texture": "/t", "PlateRegion": "/p", "Shader": "/s"}
        got = ba.gear_paths(Path(tmp) / "asset.sqlite", cdn)
        assert got == {"/g/g1.js", "/g/g2.js", "/m/m1.tgxm", "/m/m2.tgxm", "/t/t1.tgxm.bin", "/t/t2.tgxm.bin",
                       "/p/p1.png", "/s/s1.js"}, got


if __name__ == "__main__":
    os.environ["no_proxy"] = os.environ["NO_PROXY"] = "127.0.0.1"
    server = http.server.ThreadingHTTPServer(("127.0.0.1", 0), Server)
    threading.Thread(target=server.serve_forever, daemon=True).start()
    ba.HOST = f"http://127.0.0.1:{server.server_port}"
    ba.time.sleep = lambda s: None  # no backoff waits between retries of a 404
    test_downloads(ba.HOST)
    test_gear_paths()
    server.shutdown()
    print("archive: ok")
