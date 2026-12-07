#!/usr/bin/env python3
"""Bungie's public Destiny 1 content database -> analysis/bungie-manifest/ (generated tables).

    python3 -I tools/manifest/manifest.py unpack <dest-dir>       the committed copy (analysis/research/bungie-manifest/)
    python3 -I tools/manifest/manifest.py fetch <dest-dir>        download it from Bungie instead
    python3 -I tools/manifest/manifest.py extract <db> [out-dir]  write the tables (default analysis/bungie-manifest)
    python3 -I tools/manifest/manifest.py crosscheck <db> <packages-dir> <eboot> [out-dir]
                                                                   compare its hashes with the 01.33 investment tables

The database is the "mobile world content" of the Bungie.net API: an SQLite file whose tables hold one JSON
definition per row. It is Bungie's data for the final live Destiny 1, not the game's packages; what it does and
does not say is in docs/bungie-manifest.md. Both unpack and fetch verify the archive's sha256 (target.toml
[[source]]) and write <dest-dir>/world.sqlite. The archive as Bungie served it is committed, so nothing else needs
a key; downloading needs a Bungie.net API key, read from BUNGIE_API_KEY
and sent as X-API-Key (where a proxy adds the header itself, the variable may be left unset).
"""
import hashlib
import io
import json
import os
import sqlite3
import struct
import sys
import tomllib
import urllib.request
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
DEFAULT_OUT = ROOT / "analysis" / "bungie-manifest"


def source():
    cfg = tomllib.loads((ROOT / "target.toml").read_text())
    return next(s for s in cfg["source"] if s["id"] == "bungie-manifest")


def unpack_archive(data, dest):
    """Verify an archive's sha256 against target.toml and write its one member as <dest>/world.sqlite."""
    spec = source()
    digest = hashlib.sha256(data).hexdigest()
    if digest != spec["sha256"]:
        sys.exit(f"sha256 mismatch for the Bungie manifest: {digest}")
    dest = Path(dest)
    dest.mkdir(parents=True, exist_ok=True)
    with zipfile.ZipFile(io.BytesIO(data)) as z:
        names = z.namelist()
        if len(names) != 1 or "/" in names[0] or "\\" in names[0] or names[0].startswith("."):
            sys.exit(f"unexpected archive members: {names}")
        out = dest / "world.sqlite"
        out.write_bytes(z.read(names[0]))
    print(out)
    return out


def unpack(dest):
    return unpack_archive((ROOT / source()["copy"]).read_bytes(), dest)


def fetch(dest):
    headers = {"User-Agent": "destiny-1/manifest"}
    if os.environ.get("BUNGIE_API_KEY"):
        headers["X-API-Key"] = os.environ["BUNGIE_API_KEY"]
    with urllib.request.urlopen(urllib.request.Request(source()["url"], headers=headers)) as r:
        return unpack_archive(r.read(), dest)


def rows(db, table):
    """Every definition in a table, in hash order (the hash is the JSON's own 'hash', a u32)."""
    out = [json.loads(j) for (j,) in db.execute(f"SELECT json FROM {table}")]
    return sorted(out, key=lambda d: d["hash"])


def text(v):
    """A cell: None is empty, booleans are 0/1, strings lose tabs and line breaks (kept as \\n)."""
    if v is None:
        return ""
    if isinstance(v, bool):
        return "1" if v else "0"
    if isinstance(v, float):
        return repr(v)
    return str(v).replace("\\", "\\\\").replace("\t", " ").replace("\r", "").replace("\n", "\\n")


def write(out, name, header, body):
    lines = ["\t".join(header)] + ["\t".join(text(c) for c in r) for r in body]
    (out / name).write_text("\n".join(lines) + "\n", encoding="utf-8")
    return len(lines) - 1


def joined(pairs):
    return ";".join(f"{a}:{b}" for a, b in pairs)


def extract(db_path, out=DEFAULT_OUT):
    db = sqlite3.connect(f"file:{db_path}?mode=ro", uri=True)
    out = Path(out)
    out.mkdir(parents=True, exist_ok=True)
    counts = {}

    items = rows(db, "DestinyInventoryItemDefinition")
    counts["items.tsv"] = write(out, "items.tsv",
        ["hash", "name", "type_name", "item_type", "item_subtype", "tier", "tier_name", "class", "bucket",
         "quality", "max_stack", "instanced", "equippable", "non_transferrable", "talent_grid", "stat_group",
         "source_hashes", "objectives", "perks"],
        [[i["hash"], i.get("itemName"), i.get("itemTypeName"), i.get("itemType"), i.get("itemSubType"),
          i.get("tierType"), i.get("tierTypeName"), i.get("classType"), i.get("bucketTypeHash"),
          i.get("qualityLevel"), i.get("maxStackSize"), i.get("instanced"), i.get("equippable"),
          i.get("nonTransferrable"), i.get("talentGridHash"), i.get("statGroupHash"),
          ",".join(map(str, i.get("sourceHashes") or [])), ",".join(map(str, i.get("objectiveHashes") or [])),
          ",".join(map(str, i.get("perkHashes") or []))] for i in items])
    counts["item_sources.tsv"] = write(out, "item_sources.tsv",
        ["item", "index", "level", "min_quality", "max_quality", "min_level_required", "max_level_required",
         "exclusivity", "stats"],
        [[i["hash"], k, s.get("level"), s.get("minQuality"), s.get("maxQuality"), s.get("minLevelRequired"),
          s.get("maxLevelRequired"), s.get("exclusivity"),
          ";".join(f"{h}={v['value']}:{v['minimum']}:{v['maximum']}"
                   for h, v in sorted((s.get("computedStats") or {}).items(), key=lambda kv: int(kv[0])))]
         for i in items for k, s in enumerate(i.get("sources") or [])])
    counts["item_sets.tsv"] = write(out, "item_sets.tsv", ["item", "index", "member"],
        [[i["hash"], k, m] for i in items for k, m in enumerate(i.get("setItemHashes") or [])])

    acts = rows(db, "DestinyActivityDefinition")
    counts["activities.tsv"] = write(out, "activities.tsv",
        ["hash", "name", "level", "power", "type", "destination", "place", "completion_flag", "tier",
         "matchmade", "playlist", "min_party", "max_party", "max_players"],
        [[a["hash"], a.get("activityName"), a.get("activityLevel"), a.get("activityPower"),
          a.get("activityTypeHash"), a.get("destinationHash"), a.get("placeHash"), a.get("completionFlagHash"),
          a.get("tier"), a.get("isMatchmade"), a.get("isPlaylist"), a.get("minParty"), a.get("maxParty"),
          a.get("maxPlayers")] for a in acts])
    counts["activity_rewards.tsv"] = write(out, "activity_rewards.tsv", ["activity", "group", "index", "item", "value"],
        [[a["hash"], g, k, r["itemHash"], r.get("value")]
         for a in acts for g, grp in enumerate(a.get("rewards") or [])
         for k, r in enumerate(grp.get("rewardItems") or [])])
    counts["activity_types.tsv"] = write(out, "activity_types.tsv", ["hash", "identifier", "name"],
        [[t["hash"], t.get("identifier"), t.get("activityTypeName")] for t in rows(db, "DestinyActivityTypeDefinition")])
    counts["destinations.tsv"] = write(out, "destinations.tsv", ["hash", "name", "place"],
        [[d["hash"], d.get("destinationName"), d.get("placeHash")] for d in rows(db, "DestinyDestinationDefinition")])

    vendors = rows(db, "DestinyVendorDefinition")
    counts["vendors.tsv"] = write(out, "vendors.tsv", ["hash", "name", "description", "unlock_value"],
        [[v["hash"], v["summary"].get("vendorName"), v["summary"].get("vendorDescription"), v.get("unlockValueHash")]
         for v in vendors])
    counts["vendor_categories.tsv"] = write(out, "vendor_categories.tsv",
        ["vendor", "index", "category", "title", "quantity_available"],
        [[v["hash"], k, c.get("categoryHash"), c.get("displayTitle"), c.get("quantityAvailable")]
         for v in vendors for k, c in enumerate(v.get("categories") or [])])
    counts["vendor_sales.tsv"] = write(out, "vendor_sales.tsv",
        ["vendor", "index", "category_index", "item", "quantity", "required_level", "minimum_level",
         "maximum_level", "costs", "weight", "seed_override", "refund_policy", "refund_limit"],
        [[v["hash"], k, s.get("categoryIndex"), s["itemHash"], s.get("quantityPurchased"), s.get("requiredLevel"),
          s.get("minimumLevel"), s.get("maximumLevel"),
          joined((c["itemHash"], c["quantity"]) for c in s.get("currencies") or []), s.get("weight"),
          s.get("seedOverride"), s.get("refundPolicy"), s.get("refundLimit")]
         for v in vendors for k, s in enumerate(v.get("sales") or [])])

    progs = rows(db, "DestinyProgressionDefinition")
    counts["progressions.tsv"] = write(out, "progressions.tsv", ["hash", "name", "scope", "repeat_last_step", "steps"],
        [[p["hash"], p.get("name"), p.get("scope"), p.get("repeatLastStep"), len(p.get("steps") or [])] for p in progs])
    counts["progression_steps.tsv"] = write(out, "progression_steps.tsv",
        ["progression", "step", "progress_total", "reward_items"],
        [[p["hash"], k, s.get("progressTotal"), joined((r["itemHash"], r.get("value")) for r in s.get("rewardItems") or [])]
         for p in progs for k, s in enumerate(p.get("steps") or [])])
    counts["reward_sources.tsv"] = write(out, "reward_sources.tsv", ["hash", "category", "identifier", "name"],
        [[r["hash"], r.get("category"), r.get("identifier"), r.get("sourceName")]
         for r in rows(db, "DestinyRewardSourceDefinition")])
    for name, n in counts.items():
        print(f"{name}\t{n}")
    return counts


# 01.33 investment tables whose element hashes the manifest's definitions name (docs/bungie-manifest.md)
CROSSCHECK = [
    ("DestinyInventoryItemDefinition", 0x288),
    ("DestinyObjectiveDefinition", 0x2c8),
    ("DestinyProgressionDefinition", 0x338),
    ("DestinyTalentGridDefinition", 0x468),
    ("DestinySandboxPerkDefinition", 0x4d8),
    ("DestinyUnlockFlagDefinition", 0x538),
]
INVESTMENT_ROOT = 0x80A58001
ARRAY_MARKER = 0x80800184


PROGRESSIONS = 0x338  # root offset of the progression definitions: 0x38-byte rows, steps at +8 (8-byte, i32 cost)


def tag_array(data, at):
    """(count, offset of the first element) of a 01.33 TagArray {i64 count; i64 offset} at `at`."""
    count, rel = struct.unpack_from("<qq", data, at)
    return count, at + 8 + rel + 0x10


def progression_steps(db, data, out):
    """Every progression's step costs in the 01.33 packages against the manifest's progressTotal values."""
    manifest_steps = {p["hash"]: [s.get("progressTotal") for s in p.get("steps") or []]
                      for p in rows(db, "DestinyProgressionDefinition")}
    count, first = tag_array(data, 8)
    body = []
    for k in range(count):
        row = first + 0x38 * k
        h = struct.unpack_from("<I", data, row)[0]
        n, at = tag_array(data, row + 8)
        package = [struct.unpack_from("<i", data, at + 8 * j)[0] for j in range(n)]
        theirs = manifest_steps.get(h)
        body.append([h, k, ",".join(map(str, package)), "" if theirs is None else ",".join(map(str, theirs)),
                     theirs == package])
    body.sort(key=lambda r: r[0])
    write(out, "crosscheck_progression_steps.tsv",
          ["hash", "package_index", "package_steps", "manifest_steps", "same"], body)
    same = sum(1 for r in body if r[4])
    print(f"progression steps: {same} of {len(body)} the same")


def crosscheck(db_path, packages_dir, eboot, out=DEFAULT_OUT):
    sys.path.insert(0, str(ROOT / "tools" / "packages"))
    import tiger
    pk = tiger.Packages(packages_dir, eboot)
    root = pk.read(INVESTMENT_ROOT)
    db = sqlite3.connect(f"file:{db_path}?mode=ro", uri=True)
    body = []
    for table, offset in CROSSCHECK:
        hashes = {d["hash"] for d in rows(db, table)}
        tag = struct.unpack_from("<I", root, offset)[0]
        data = pk.read(tag)
        at = data.find(struct.pack("<I", ARRAY_MARKER))
        count = struct.unpack_from("<q", data, at + 4)[0]
        words = {struct.unpack_from("<I", data, o)[0] for o in range(0, len(data) - 3, 4)}
        body.append([table, f"{offset:x}", f"{tag:08x}", count, len(hashes), len(hashes & words)])
    out = Path(out)
    out.mkdir(parents=True, exist_ok=True)
    progression_steps(db, pk.read(struct.unpack_from("<I", root, PROGRESSIONS)[0]), out)
    write(out, "crosscheck.tsv", ["manifest_table", "root_offset", "tag", "tag_rows", "manifest_rows",
                                  "manifest_hashes_in_tag"], body)
    for r in body:
        print("\t".join(map(str, r)))
    return body


def main():
    cmd = sys.argv[1] if len(sys.argv) > 1 else ""
    if cmd == "unpack" and len(sys.argv) == 3:
        unpack(sys.argv[2])
    elif cmd == "fetch" and len(sys.argv) == 3:
        fetch(sys.argv[2])
    elif cmd == "extract" and len(sys.argv) in (3, 4):
        extract(sys.argv[2], *sys.argv[3:])
    elif cmd == "crosscheck" and len(sys.argv) in (5, 6):
        crosscheck(sys.argv[2], sys.argv[3], sys.argv[4], *sys.argv[5:])
    else:
        sys.exit(__doc__)


if __name__ == "__main__":
    main()
