#!/usr/bin/env python3
"""Archive everything the Bungie.net API serves for Destiny 1 and Destiny 2.

    python tools/archive/bungie_archive.py <out-dir> [--games d1,d2] [--langs all|en,fr,...] [--no-assets] [--no-images]
                             [--no-components] [--account NAME] [--threads 8]

On Windows, double-click "Download Destiny Archive.bat" beside this file instead. docs/bungie-manifest.md says
what is still to be downloaded and what to do with it; tools/archive/test_archive.py tests it offline (CI).

Needs a Bungie.net API key in the environment variable BUNGIE_API_KEY (PowerShell, this session only:
    $env:BUNGIE_API_KEY = "..."
). Standard library only (Python 3.9+). Run it again to resume: files already on disk are kept. Every file whose
name is an MD5 (gear, geometry, textures, most content files) is checked against it; everything downloaded is
listed in <out-dir>/<game>/index.tsv with size and sha256, and what failed in failed.tsv (run again to retry).

What it fetches, per game (<out-dir>/d1, <out-dir>/d2), each file at its Bungie.net path:
  - the manifest response (api/manifest.json) and everything it names: content databases in every language
    (SQLite in a zip), for D2 also the JSON content (one file per language) and, unless --no-components, the
    per-definition JSON components; the gear asset databases; the D2 clan banner database
  - unless --no-assets: the mobile gear files, geometry and textures every gear asset database names
  - unless --no-images: every icon and image the content (English, or the first language asked for) names
  - D1: the Advisors (daily/weekly rotation, v1 and v2), grimoire definition, stat definitions, events
    D2: the public milestones, the global settings, the stat definitions
  - with --account NAME: that player's public data (accounts/<game>/<name>/): D1 summary, items, each character
    (complete, inventory with every item's detail, progression, activities, advisors), grimoire, stats and
    activity history; D2 profile with every component, each character's activity history and stats
"""
import argparse
import concurrent.futures
import hashlib
import json
import os
import re
import sqlite3
import sys
import threading
import time
import urllib.error
import urllib.parse
import urllib.request
import zipfile
from pathlib import Path

UUID4 = re.compile(r"[0-9a-f]{12}4[0-9a-f]{3}[89ab][0-9a-f]{15}")
HOST = "https://www.bungie.net"
SAFE = re.compile(r"^/[A-Za-z0-9_./~-]+$")
IMAGE = re.compile(r'"(/(?:common|img)/[^"\s]+\.(?:png|jpg|jpeg|gif|webp))"')


class Archive:
    def __init__(self, root, threads):
        self.root, self.threads = Path(root), threads
        self.key = os.environ.get("BUNGIE_API_KEY", "")
        if not self.key:
            sys.exit("set BUNGIE_API_KEY first (PowerShell: $env:BUNGIE_API_KEY = \"...\")")
        self.lock = threading.Lock()
        self.done, self.failed = {}, {}

    def request(self, url, data=None):
        headers = {"User-Agent": "destiny-archive/1.0", "X-API-Key": self.key}
        if data is not None:
            headers["Content-Type"] = "application/json"
        for attempt in range(6):
            try:
                req = urllib.request.Request(url, data=data, headers=headers)
                with urllib.request.urlopen(req, timeout=300) as r:
                    return r.read()
            except urllib.error.HTTPError as e:
                if e.code == 404 or e.code == 403:
                    raise
                time.sleep(2 ** attempt)
            except Exception:
                if attempt == 5:
                    raise
                time.sleep(2 ** attempt)
        raise RuntimeError(url)

    def api(self, path, params=None, data=None):
        """A Platform call; returns the parsed body and keeps it as served under api/ or accounts/."""
        url = HOST + path + (("?" + urllib.parse.urlencode(params)) if params else "")
        for attempt in range(5):
            try:
                body = json.loads(self.request(url, data))
            except urllib.error.HTTPError as e:
                # Bungie answers a refused call (a private or empty profile, a removed endpoint) with an error
                # status and a JSON body: keep that body as the answer instead of stopping the run.
                try:
                    body = json.loads(e.read())
                except Exception:
                    body = {"ErrorCode": -1, "ErrorStatus": f"HTTP {e.code}", "Message": url}
                return body
            if body.get("ThrottleSeconds"):
                time.sleep(body["ThrottleSeconds"])
            if body.get("ErrorCode") in (1, None):
                return body
            if body.get("ErrorStatus") in ("ThrottleLimitExceeded", "DestinyThrottledByGameServer"):
                time.sleep(5 * (attempt + 1))
                continue
            return body
        return body

    def save_json(self, game, rel, body):
        target = self.root / game / rel
        target.parent.mkdir(parents=True, exist_ok=True)
        data = json.dumps(body, ensure_ascii=False, indent=1).encode("utf-8")
        target.write_bytes(data)
        self.record(game, "/" + rel, data)

    def record(self, game, path, data, verified="-"):
        with self.lock:
            self.done.setdefault(game, {})[path] = (len(data), hashlib.sha256(data).hexdigest(), verified)

    def get(self, game, path):
        if not SAFE.match(path) or ".." in path:
            with self.lock:
                self.failed.setdefault(game, {})[path] = "unsafe path"
            return None
        target = self.root / game / path.lstrip("/")
        try:
            if not target.exists():
                data = self.request(HOST + path)
                target.parent.mkdir(parents=True, exist_ok=True)
                part = target.with_name(target.name + ".part")
                part.write_bytes(data)
                part.replace(target)
            data = target.read_bytes()
            name = target.name.split(".")[0]
            verified = "-"
            if re.fullmatch(r"[0-9a-f]{32}", name) and "/sqlite/" not in path and "/json" not in path:
                if hashlib.md5(data).hexdigest() == name:
                    verified = "md5"
                elif not UUID4.fullmatch(name):  # some images are named by a random UUID, not their MD5
                    target.unlink()
                    raise ValueError("md5 does not match the name")
            self.record(game, path, data, verified)
            return target
        except Exception as e:
            with self.lock:
                self.failed.setdefault(game, {})[path] = str(e)[:200]
            return None

    def get_all(self, game, paths, label):
        paths = sorted(set(paths))
        print(f"{game}: {label}: {len(paths)} files", flush=True)
        with concurrent.futures.ThreadPoolExecutor(self.threads) as pool:
            for i, _ in enumerate(pool.map(lambda p: self.get(game, p), paths), 1):
                if i % 2000 == 0:
                    print(f"  {i}/{len(paths)}", flush=True)

    def write_index(self):
        for game in sorted(set(self.done) | set(self.failed)):
            d = self.root / game
            d.mkdir(parents=True, exist_ok=True)
            rows = sorted(self.done.get(game, {}).items())
            (d / "index.tsv").write_text("path\tsize\tsha256\tverified\n" +
                                         "".join(f"{p}\t{s}\t{h}\t{v}\n" for p, (s, h, v) in rows))
            fails = sorted(self.failed.get(game, {}).items())
            (d / "failed.tsv").write_text("".join(f"{p}\t{e}\n" for p, e in fails))
            print(f"{game}: {len(rows)} files, {sum(s for s, _, _ in dict(rows).values())} bytes, "
                  f"{len(fails)} failed")


def unzip_sqlite(path):
    """A content database as served is a zip holding one SQLite file; unpack it beside, once."""
    out = path.with_name(path.name + ".sqlite")
    if not out.exists():
        with zipfile.ZipFile(path) as z:
            (name,) = z.namelist()
            out.write_bytes(z.read(name))
    return out


def sqlite_json(db_path):
    db = sqlite3.connect(f"file:{db_path}?mode=ro", uri=True)
    for (t,) in db.execute("SELECT name FROM sqlite_master WHERE type='table'"):
        for row in db.execute(f"SELECT * FROM {t}"):
            for v in row:
                if isinstance(v, (bytes, str)):
                    yield v if isinstance(v, str) else v.decode("utf-8", "replace")


def gear_paths(asset_db, cdn):
    out = set()
    for j in sqlite_json(asset_db):
        try:
            d = json.loads(j)
        except ValueError:
            continue
        if not isinstance(d, dict):
            continue
        out.update(cdn["Gear"] + "/" + g for g in d.get("gear") or [])
        for c in d.get("content") or []:
            out.update(cdn["Geometry"] + "/" + g for g in c.get("geometry") or [])
            out.update(cdn["Texture"] + "/" + t for t in c.get("textures") or [])
            out.update(cdn["PlateRegion"] + "/" + t for t in c.get("plate_regions") or [])
            out.update(cdn["Shader"] + "/" + s for s in c.get("shaders") or [])
    return out


def languages(paths, wanted):
    return {k: v for k, v in paths.items() if wanted == ["all"] or k in wanted}


def destiny1(a, args):
    g = "d1"
    m = a.api("/d1/Platform/Destiny/Manifest/")
    a.save_json(g, "api/manifest.json", m)
    r = m["Response"]
    worlds = languages(r["mobileWorldContentPaths"], args.langs)
    a.get_all(g, list(worlds.values()) + [r["mobileAssetContentPath"]] +
              [x["path"] for x in r.get("mobileGearAssetDataBases") or []], "content databases")
    for name, path, params in [("advisors-v1", "/d1/Platform/Destiny/Advisors/", None),
                               ("advisors-v2", "/d1/Platform/Destiny/Advisors/V2/", None),
                               ("grimoire-definition", "/d1/Platform/Destiny/Vanguard/Grimoire/Definition/", None),
                               ("stats-definition", "/d1/Platform/Destiny/Stats/Definition/", None),
                               ("events", "/d1/Platform/Destiny/Events/", None)]:
        a.save_json(g, f"api/{name}.json", a.api(path, params))
    first = a.root / g / next(iter(worlds.values())).lstrip("/")
    if not args.no_assets:
        paths = set()
        for x in {x["path"] for x in r.get("mobileGearAssetDataBases") or []}:
            f = a.root / g / x.lstrip("/")
            if f.exists():
                paths |= gear_paths(unzip_sqlite(f), r["mobileGearCDN"])
        a.get_all(g, paths, "gear assets")
    if not args.no_images and first.exists():
        a.get_all(g, {p for j in sqlite_json(unzip_sqlite(first)) for p in IMAGE.findall(j)}, "images")


def destiny2(a, args):
    g = "d2"
    m = a.api("/Platform/Destiny2/Manifest/")
    a.save_json(g, "api/manifest.json", m)
    r = m["Response"]
    files = list(languages(r["mobileWorldContentPaths"], args.langs).values())
    files += list(languages(r["jsonWorldContentPaths"], args.langs).values())
    if not args.no_components:
        for comps in languages(r["jsonWorldComponentContentPaths"], args.langs).values():
            files += list(comps.values())
    files += [r["mobileAssetContentPath"], r.get("mobileClanBannerDatabasePath")]
    files += [x["path"] for x in r.get("mobileGearAssetDataBases") or []]
    a.get_all(g, [f for f in files if f], "content")
    for name, path in [("milestones", "/Platform/Destiny2/Milestones/"),
                       ("settings", "/Platform/Settings/"),
                       ("stats-definition", "/Platform/Destiny2/Stats/Definition/")]:
        a.save_json(g, f"api/{name}.json", a.api(path))
    if not args.no_assets:
        paths = set()
        for x in {x["path"] for x in r.get("mobileGearAssetDataBases") or []} | {r["mobileAssetContentPath"]}:
            f = a.root / g / x.lstrip("/")
            if f.exists():
                paths |= gear_paths(unzip_sqlite(f), r["mobileGearCDN"])
        a.get_all(g, paths, "gear assets")
    if not args.no_images:
        lang = "en" if "en" in r["jsonWorldContentPaths"] else next(iter(r["jsonWorldContentPaths"]))
        if args.langs != ["all"] and lang not in args.langs:
            lang = args.langs[0]
        f = a.root / g / r["jsonWorldContentPaths"][lang].lstrip("/")
        if f.exists():
            a.get_all(g, set(IMAGE.findall(f.read_text("utf-8"))), "images")


def account_d1(a, name):
    g = "d1"
    found = a.api(f"/d1/Platform/Destiny/SearchDestinyPlayer/-1/{urllib.parse.quote(name)}/")
    base = f"accounts/{name}"
    a.save_json(g, f"{base}/search.json", found)
    for acc in found.get("Response") or []:
        t, mid = acc["membershipType"], acc["membershipId"]
        p = f"/d1/Platform/Destiny/{t}/Account/{mid}"
        d = f"{base}/{t}-{mid}"
        summary = a.api(p + "/Summary/")
        a.save_json(g, f"{d}/summary.json", summary)
        a.save_json(g, f"{d}/items.json", a.api(p + "/Items/"))
        a.save_json(g, f"{d}/grimoire.json", a.api(f"/d1/Platform/Destiny/Vanguard/Grimoire/{t}/{mid}/",
                                                    {"flavour": "true"}))
        a.save_json(g, f"{d}/stats-account.json", a.api(f"/d1/Platform/Destiny/Stats/Account/{t}/{mid}/"))
        a.save_json(g, f"{d}/triumphs.json", a.api(p + "/Triumphs/"))
        for ch in (summary.get("Response") or {}).get("data", {}).get("characters", []):
            cid = ch["characterBase"]["characterId"]
            c = f"{p}/Character/{cid}"
            cd = f"{d}/character-{cid}"
            for part in ("Complete", "Inventory", "Progression", "Activities", "Advisors/V2"):
                a.save_json(g, f"{cd}/{part.lower().replace('/', '-')}.json", a.api(c + f"/{part}/"))
            a.save_json(g, f"{cd}/stats.json", a.api(f"/d1/Platform/Destiny/Stats/{t}/{mid}/{cid}/"))
            a.save_json(g, f"{cd}/aggregate-activity-stats.json",
                        a.api(f"/d1/Platform/Destiny/Stats/AggregateActivityStats/{t}/{mid}/{cid}/"))
            history, page = [], 0
            while True:
                h = a.api(f"/d1/Platform/Destiny/Stats/ActivityHistory/{t}/{mid}/{cid}/",
                          {"mode": "None", "count": 250, "page": page})
                acts = ((h.get("Response") or {}).get("data") or {}).get("activities") or []
                history += acts
                if len(acts) < 250:
                    break
                page += 1
            a.save_json(g, f"{cd}/activity-history.json", history)
            inv = a.api(c + "/Inventory/")
            for bucket in ((inv.get("Response") or {}).get("data") or {}).get("buckets", {}).values():
                for b in bucket:
                    for item in b.get("items", []):
                        iid = item.get("itemInstanceId")
                        if iid and iid != "0":
                            a.save_json(g, f"{cd}/items/{iid}.json", a.api(c + f"/Inventory/{iid}/"))
        print(f"d1: account {name} ({t}-{mid}) saved", flush=True)


def account_d2(a, name):
    g = "d2"
    base = f"accounts/{name}"
    found = a.api("/Platform/User/Search/GlobalName/0/", data=json.dumps({"displayNamePrefix": name}).encode())
    a.save_json(g, f"{base}/search.json", found)
    members = []
    for r in (found.get("Response") or {}).get("searchResults") or []:
        members += r.get("destinyMemberships") or []
    if not members:
        # A platform name (a PSN or Xbox name) is not a Bungie name: find the platform account the way D1 does,
        # then ask Bungie for every membership linked to it (cross save may put the D2 profile elsewhere).
        old = a.api(f"/d1/Platform/Destiny/SearchDestinyPlayer/-1/{urllib.parse.quote(name)}/")
        for acc in old.get("Response") or []:
            linked = a.api(f"/Platform/User/GetMembershipsById/{acc['membershipId']}/{acc['membershipType']}/")
            a.save_json(g, f"{base}/memberships-{acc['membershipType']}-{acc['membershipId']}.json", linked)
            members += (linked.get("Response") or {}).get("destinyMemberships") or []
    seen = set()
    members = [m for m in members if not (m["membershipId"] in seen or seen.add(m["membershipId"]))]
    for mship in members:
        t, mid = mship["membershipType"], mship["membershipId"]
        d = f"{base}/{t}-{mid}"
        comps = ",".join(map(str, [100, 102, 103, 104, 105, 200, 201, 202, 203, 204, 205, 206, 300, 301, 302, 303,
                                   304, 305, 306, 307, 308, 309, 310, 400, 401, 402, 500, 600, 700, 800, 900, 1000,
                                   1100, 1200, 1300, 1400]))
        prof = a.api(f"/Platform/Destiny2/{t}/Profile/{mid}/", {"components": comps})
        a.save_json(g, f"{d}/profile.json", prof)
        a.save_json(g, f"{d}/stats-account.json", a.api(f"/Platform/Destiny2/{t}/Account/{mid}/Stats/"))
        chars = (((prof.get("Response") or {}).get("characters") or {}).get("data") or {})
        for cid in chars:
            cd = f"{d}/character-{cid}"
            history, page = [], 0
            while True:
                h = a.api(f"/Platform/Destiny2/{t}/Account/{mid}/Character/{cid}/Stats/Activities/",
                          {"count": 250, "page": page})
                acts = (h.get("Response") or {}).get("activities") or []
                history += acts
                if len(acts) < 250:
                    break
                page += 1
            a.save_json(g, f"{cd}/activity-history.json", history)
            a.save_json(g, f"{cd}/aggregate-activity-stats.json",
                        a.api(f"/Platform/Destiny2/{t}/Account/{mid}/Character/{cid}/Stats/AggregateActivityStats/"))
        print(f"d2: account {name} ({t}-{mid}) saved", flush=True)


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("out")
    p.add_argument("--games", default="d1,d2")
    p.add_argument("--langs", default="all")
    p.add_argument("--no-assets", action="store_true")
    p.add_argument("--no-images", action="store_true")
    p.add_argument("--no-components", action="store_true")
    p.add_argument("--account")
    p.add_argument("--threads", type=int, default=8)
    args = p.parse_args()
    args.langs = args.langs.split(",")
    a = Archive(args.out, args.threads)
    games = args.games.split(",")
    try:
        if "d1" in games:
            destiny1(a, args)
            if args.account:
                account_d1(a, args.account)
        if "d2" in games:
            destiny2(a, args)
            if args.account:
                account_d2(a, args.account)
    finally:
        a.write_index()


if __name__ == "__main__":
    main()
