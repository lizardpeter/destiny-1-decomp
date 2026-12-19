#!/usr/bin/env python3
"""Download one build's originals (the executable, and Sony's libc.prx where listed) from R2 and verify their sha256.

    python3 tools/fetch_originals.py <build-id> <dest-dir>
"""
import hashlib
import sys
import tomllib
import urllib.parse
import urllib.request
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def main():
    build_id, dest = sys.argv[1], Path(sys.argv[2])
    cfg = tomllib.loads((ROOT / "target.toml").read_text())
    build = next(b for b in cfg["build"] if b["id"] == build_id)
    dest.mkdir(parents=True, exist_ok=True)
    for role, ext in (("exe", "elf"), ("libc", "libc.prx")):
        if role not in build:
            continue
        spec = build[role]
        out = dest / f"{build_id}.{ext}"
        url = cfg["r2_public"] + urllib.parse.quote(spec["key"])
        h = hashlib.sha256()
        req = urllib.request.Request(url, headers={"User-Agent": "destiny-1/fetch"})
        with urllib.request.urlopen(req) as r, open(out, "wb") as f:
            while chunk := r.read(1 << 20):
                h.update(chunk)
                f.write(chunk)
        if h.hexdigest() != spec["sha256"]:
            sys.exit(f"sha256 mismatch for {spec['key']}: {h.hexdigest()}")
        print(f"{role}: {out} ok")


if __name__ == "__main__":
    main()
