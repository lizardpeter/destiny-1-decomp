#!/usr/bin/env python3
"""Mirror the Destiny 1 files Bungie.net serves beside the manifest: the mobile gear assets and the images.

    python3 -I tools/manifest/cdn.py list <world.sqlite> <asset.sqlite>            print the paths
    python3 -I tools/manifest/cdn.py mirror <world.sqlite> <asset.sqlite> <dest> [threads]

The asset database (analysis/research/bungie-manifest/asset/asset_sql_content_6fe4d7d9b58c335d4d484ab081e3ef36.content,
unpacked) names, per item, a gear file (.js) and the mobile geometry (.tgxm) and textures (.tgxm.bin); the world
database names icons and images (.png, .jpg) under /common and /img. These are 1.66 GB, too large for git:
`mirror` downloads them under <dest> with their Bungie.net paths, skips files it already has, checks each file
whose name is 32 hex digits against its MD5 (Bungie names gear files by the MD5 of their content; a name that is
not its MD5 but has the shape of a version-4 UUID is kept unchecked), and writes
<dest>/index.tsv (path, size, sha256, md5 of the name checked or not). Run it again to resume. Requests carry
X-API-Key from BUNGIE_API_KEY when it is set. The index of the mirror is analysis/bungie-manifest/cdn_index.tsv.
"""
import concurrent.futures
import hashlib
import json
import os
import re
import sqlite3
import sys
import urllib.request
from pathlib import Path

HOST = "https://www.bungie.net"
GEAR = "/common/destiny_content/geometry/gear/"
GEOMETRY = "/common/destiny_content/geometry/platform/mobile/geometry/"
TEXTURES = "/common/destiny_content/geometry/platform/mobile/textures/"
IMAGE = re.compile(r'"(/(?:common|img)/[^"\s]+\.(?:png|jpg|jpeg|gif))"')
SAFE = re.compile(r"^/[A-Za-z0-9_./-]+$")


def paths(world, asset):
    out = set()
    db = sqlite3.connect(f"file:{asset}?mode=ro", uri=True)
    for (j,) in db.execute("SELECT json FROM DestinyGearAssetsDefinition"):
        d = json.loads(j)
        out.update(GEAR + g for g in d.get("gear") or [])
        for c in d.get("content") or []:
            out.update(GEOMETRY + g for g in c.get("geometry") or [])
            out.update(TEXTURES + t for t in c.get("textures") or [])
    db = sqlite3.connect(f"file:{world}?mode=ro", uri=True)
    for (t,) in db.execute("SELECT name FROM sqlite_master WHERE type='table'"):
        for (j,) in db.execute(f"SELECT json FROM {t}"):
            out.update(IMAGE.findall(j if isinstance(j, str) else j.decode("utf-8")))
    bad = [p for p in out if not SAFE.match(p) or ".." in p]
    if bad:
        raise ValueError(f"unexpected paths: {bad[:5]}")
    return sorted(out)


UUID4 = re.compile(r"[0-9a-f]{12}4[0-9a-f]{3}[89ab][0-9a-f]{15}")


def md5_name(path):
    stem = Path(path).name.split(".")[0]
    return stem if re.fullmatch(r"[0-9a-f]{32}", stem) else None


def get(path, dest):
    target = dest / path.lstrip("/")
    if not target.exists():
        headers = {"User-Agent": "destiny-1/archive"}
        if os.environ.get("BUNGIE_API_KEY"):
            headers["X-API-Key"] = os.environ["BUNGIE_API_KEY"]
        try:
            with urllib.request.urlopen(urllib.request.Request(HOST + path, headers=headers), timeout=120) as r:
                data = r.read()
        except Exception as e:  # recorded in the result, retried on the next run
            return path, None, str(e)
        target.parent.mkdir(parents=True, exist_ok=True)
        tmp = target.with_suffix(target.suffix + ".part")
        tmp.write_bytes(data)
        tmp.replace(target)
    data = target.read_bytes()
    expect = md5_name(path)
    if expect and hashlib.md5(data).hexdigest() != expect:
        if not UUID4.fullmatch(expect):
            target.unlink()
            return path, None, "md5 does not match the name"
        expect = None  # some vendor images are named by a random UUID (version 4, no dashes), not an MD5
    return path, (len(data), hashlib.sha256(data).hexdigest(), "md5" if expect else "-"), None


def mirror(world, asset, dest, threads=8):
    dest = Path(dest)
    dest.mkdir(parents=True, exist_ok=True)
    todo = paths(world, asset)
    done, failed = {}, {}
    with concurrent.futures.ThreadPoolExecutor(int(threads)) as pool:
        for i, (path, info, err) in enumerate(pool.map(lambda p: get(p, dest), todo), 1):
            if info:
                done[path] = info
            else:
                failed[path] = err
            if i % 1000 == 0:
                print(f"{i}/{len(todo)}", flush=True)
    lines = ["path\tsize\tsha256\tverified"] + [f"{p}\t{s}\t{h}\t{v}" for p, (s, h, v) in sorted(done.items())]
    (dest / "index.tsv").write_text("\n".join(lines) + "\n")
    (dest / "failed.tsv").write_text("".join(f"{p}\t{e}\n" for p, e in sorted(failed.items())))
    total = sum(s for s, _, _ in done.values())
    print(f"{len(done)} files, {total} bytes, {sum(1 for *_, v in done.values() if v == 'md5')} md5-checked; "
          f"{len(failed)} failed (failed.tsv)")
    return done, failed


def main():
    cmd = sys.argv[1] if len(sys.argv) > 1 else ""
    if cmd == "list" and len(sys.argv) == 4:
        print("\n".join(paths(sys.argv[2], sys.argv[3])))
    elif cmd == "mirror" and len(sys.argv) in (5, 6):
        mirror(*sys.argv[2:])
    else:
        sys.exit(__doc__)


if __name__ == "__main__":
    main()
