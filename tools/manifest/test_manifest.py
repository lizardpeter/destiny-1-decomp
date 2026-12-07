#!/usr/bin/env python3
"""Tests of tools/manifest/manifest.py (CI: .github/workflows/tools.yml).

1. A synthetic content database (the real one's layout: one JSON definition per row) is extracted and every
   table checked cell by cell, so a change to a column, its order, the row order or the cell escaping fails.
2. The committed analysis/bungie-manifest/ tables are well formed: each row has its header's width, the rows are
   in hash order, and the hashes are unique where they are keys.

3. The committed archive (analysis/research/bungie-manifest/, sha256 in target.toml) is unpacked and extracted
   again, and every table must equal the committed one; an archive with one byte changed must be refused.
   The mirror's index (cdn_index.tsv) must list exactly the files tools/manifest/cdn.py derives from the
   committed world and asset databases. The crosscheck tables need the 01.33 packages and are checked only for their shape.
"""
import csv
import json
import sqlite3
import sys
import tempfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import manifest  # noqa: E402

TABLES = ["DestinyInventoryItemDefinition", "DestinyActivityDefinition", "DestinyActivityTypeDefinition",
          "DestinyDestinationDefinition", "DestinyVendorDefinition", "DestinyProgressionDefinition",
          "DestinyRewardSourceDefinition"]


def database(path):
    db = sqlite3.connect(path)
    for t in TABLES:
        db.execute(f"CREATE TABLE {t} (id INTEGER PRIMARY KEY, json BLOB)")

    def put(table, d):
        signed = d["hash"] - (1 << 32) if d["hash"] >= 1 << 31 else d["hash"]
        db.execute(f"INSERT INTO {table} VALUES (?, ?)", (signed, json.dumps(d)))

    put("DestinyInventoryItemDefinition", {
        "hash": 4000000000, "itemName": "Tab\tand\nline", "itemTypeName": "Helmet", "itemType": 2, "itemSubType": 0,
        "tierType": 5, "tierTypeName": "Legendary", "classType": 1, "bucketTypeHash": 3448274439, "qualityLevel": 0,
        "maxStackSize": 1, "instanced": True, "equippable": True, "nonTransferrable": False, "talentGridHash": 7,
        "statGroupHash": 9, "sourceHashes": [11, 12], "objectiveHashes": [], "perkHashes": [5],
        "sources": [{"level": 20, "minQuality": 60, "maxQuality": 61, "minLevelRequired": 20, "maxLevelRequired": 21,
                     "exclusivity": 0, "computedStats": {
                         "300": {"statHash": 300, "value": 3, "minimum": 1, "maximum": 4},
                         "1000": {"statHash": 1000, "value": 2, "minimum": 2, "maximum": 2}}}],
        "setItemHashes": [8, 6]})
    put("DestinyInventoryItemDefinition", {"hash": 3, "itemName": "Glimmer", "sourceHashes": None})
    put("DestinyActivityDefinition", {
        "hash": 1846390409, "activityName": "A Guardian Rises", "activityLevel": 1, "activityPower": 0,
        "activityTypeHash": 1686739444, "destinationHash": 1, "placeHash": 2, "completionFlagHash": 3146801882,
        "tier": 0, "isMatchmade": False, "isPlaylist": False, "minParty": 1, "maxParty": 3, "maxPlayers": 3,
        "rewards": [{"rewardItems": [{"itemHash": 3, "value": 1}, {"itemHash": 4000000000, "value": 0}]},
                    {"rewardItems": [{"itemHash": 3, "value": 15}]}]})
    put("DestinyActivityTypeDefinition", {"hash": 1686739444, "identifier": "STORY", "activityTypeName": "Story"})
    put("DestinyDestinationDefinition", {"hash": 1, "destinationName": "Cosmodrome, Earth", "placeHash": 2})
    put("DestinyVendorDefinition", {
        "hash": 2187745808, "unlockValueHash": 0,
        "summary": {"vendorName": "Package", "vendorDescription": "1 Guaranteed"},
        "categories": [{"categoryHash": 765804473, "displayTitle": "Guaranteed Item (1)", "quantityAvailable": 0}],
        "sales": [{"categoryIndex": 0, "itemHash": 3, "quantityPurchased": 2, "requiredLevel": 40, "minimumLevel": 0,
                   "maximumLevel": 0, "currencies": [{"itemHash": 3, "quantity": 250}, {"itemHash": 8, "quantity": 1}],
                   "weight": 0.0, "seedOverride": 0, "refundPolicy": 0, "refundLimit": 15}]})
    put("DestinyProgressionDefinition", {
        "hash": 2158037182, "name": "destination_chests_venus", "scope": 1, "repeatLastStep": False,
        "steps": [{"progressTotal": 1, "rewardItems": []}, {"progressTotal": 5, "rewardItems": [{"itemHash": 3, "value": 2}]}]})
    put("DestinyRewardSourceDefinition", {"hash": 2179714245, "category": 2, "identifier": "SOURCE_VENDOR_BLACK_MARKET",
                                          "sourceName": "Xur"})
    db.commit()
    db.close()


EXPECTED = {
    "items.tsv": [
        ["3", "Glimmer", "", "", "", "", "", "", "", "", "", "", "", "", "", "", "", "", ""],
        ["4000000000", "Tab and\\nline", "Helmet", "2", "0", "5", "Legendary", "1", "3448274439", "0", "1", "1", "1",
         "0", "7", "9", "11,12", "", "5"]],
    "item_sources.tsv": [["4000000000", "0", "20", "60", "61", "20", "21", "0", "300=3:1:4;1000=2:2:2"]],
    "item_sets.tsv": [["4000000000", "0", "8"], ["4000000000", "1", "6"]],
    "activities.tsv": [["1846390409", "A Guardian Rises", "1", "0", "1686739444", "1", "2", "3146801882", "0", "0",
                        "0", "1", "3", "3"]],
    "activity_rewards.tsv": [["1846390409", "0", "0", "3", "1"], ["1846390409", "0", "1", "4000000000", "0"],
                             ["1846390409", "1", "0", "3", "15"]],
    "activity_types.tsv": [["1686739444", "STORY", "Story"]],
    "destinations.tsv": [["1", "Cosmodrome, Earth", "2"]],
    "vendors.tsv": [["2187745808", "Package", "1 Guaranteed", "0"]],
    "vendor_categories.tsv": [["2187745808", "0", "765804473", "Guaranteed Item (1)", "0"]],
    "vendor_sales.tsv": [["2187745808", "0", "0", "3", "2", "40", "0", "0", "3:250;8:1", "0.0", "0", "0", "15"]],
    "progressions.tsv": [["2158037182", "destination_chests_venus", "1", "0", "2"]],
    "progression_steps.tsv": [["2158037182", "0", "1", ""], ["2158037182", "1", "5", "3:2"]],
    "reward_sources.tsv": [["2179714245", "2", "SOURCE_VENDOR_BLACK_MARKET", "Xur"]],
}


def read(path):
    with open(path, encoding="utf-8", newline="") as f:
        return list(csv.reader(f, delimiter="\t", quoting=csv.QUOTE_NONE))


def test_synthetic():
    with tempfile.TemporaryDirectory() as tmp:
        db = Path(tmp) / "world.sqlite"
        database(db)
        out = Path(tmp) / "out"
        counts = manifest.extract(db, out)
        assert set(counts) == set(EXPECTED), sorted(counts)
        for name, body in EXPECTED.items():
            got = read(out / name)
            assert got[1:] == body, (name, got[1:], body)
            assert counts[name] == len(body)


KEYED = {"items.tsv", "activities.tsv", "activity_types.tsv", "destinations.tsv", "vendors.tsv",
         "progressions.tsv", "reward_sources.tsv"}


def test_committed():
    out = manifest.DEFAULT_OUT
    names = sorted(p.name for p in out.glob("*.tsv"))
    assert set(EXPECTED) <= set(names), names
    for name in names:
        table = read(out / name)
        width = len(table[0])
        assert all(len(r) == width for r in table), name
        if name == CDN_INDEX:
            continue  # keyed by path, checked by test_cdn_index
        if name == "crosscheck.tsv":
            assert all(r[3] == r[4] == r[5] for r in table[1:]), table
            continue
        first = [int(r[0]) for r in table[1:]]
        assert first == sorted(first), f"{name}: rows not in hash order"
        if name in KEYED:
            assert len(set(first)) == len(first), f"{name}: duplicate hash"


def test_real():
    with tempfile.TemporaryDirectory() as tmp:
        db = manifest.unpack(Path(tmp) / "db")
        out = Path(tmp) / "out"
        counts = manifest.extract(db, out)
        for name in counts:
            assert (out / name).read_bytes() == (manifest.DEFAULT_OUT / name).read_bytes(), f"{name} differs"
        data = bytearray((manifest.ROOT / manifest.source()["copy"]).read_bytes())
        data[len(data) // 2] ^= 1
        try:
            manifest.unpack_archive(bytes(data), Path(tmp) / "bad")
        except SystemExit:
            pass
        else:
            raise AssertionError("a changed archive was accepted")


CDN_INDEX = "cdn_index.tsv"
# Paths the databases name that Bungie.net no longer serves (HTTP 404 when the mirror was made).
CDN_GONE = {"/img/destiny_content/sources/801000_sm.png"}


def test_cdn_index():
    """The mirror's index lists every path cdn.py derives from the committed databases (but the gone ones),
    once, in order, each with a sha256, and an MD5 check only where the name is an MD5 and not a UUID."""
    import re
    import zipfile
    import cdn
    table = read(manifest.DEFAULT_OUT / CDN_INDEX)
    assert table[0] == ["path", "size", "sha256", "verified"], table[0]
    listed = [r[0] for r in table[1:]]
    assert listed == sorted(set(listed)), "cdn_index.tsv: paths not sorted or not unique"
    for path, size, digest, verified in table[1:]:
        assert int(size) > 0 and re.fullmatch(r"[0-9a-f]{64}", digest), path
        assert verified in ("md5", "-"), path
        if verified == "md5":
            assert cdn.md5_name(path), path
        elif cdn.md5_name(path):
            assert cdn.UUID4.fullmatch(cdn.md5_name(path)), f"{path}: MD5-shaped name left unchecked"
    asset_zip = manifest.ROOT / "analysis/research/bungie-manifest/asset/asset_sql_content_6fe4d7d9b58c335d4d484ab081e3ef36.content"
    with tempfile.TemporaryDirectory() as tmp:
        world = manifest.unpack(Path(tmp) / "db")
        with zipfile.ZipFile(asset_zip) as z:
            [member] = z.namelist()
            asset = Path(tmp) / "asset.sqlite"
            asset.write_bytes(z.read(member))
        expected = set(cdn.paths(world, asset))
    assert CDN_GONE <= expected
    assert set(listed) == expected - CDN_GONE, sorted(set(listed) ^ (expected - CDN_GONE))[:10]


def test_research_copy():
    """The research copies (the manifest and the accounts) match their SHA256SUMS; the English database is pinned."""
    research = manifest.ROOT / "analysis" / "research"
    assert check_sums(research / "bungie-accounts")
    listed = check_sums(research / "bungie-manifest")
    assert listed[manifest.source()["copy"].split("bungie-manifest/", 1)[1]] == manifest.source()["sha256"]


def check_sums(folder):
    """Every file in folder matches its SHA256SUMS, and SHA256SUMS lists them all."""
    import hashlib
    listed = {}
    for line in (folder / "SHA256SUMS").read_text().splitlines():
        digest, name = line.split("  ", 1)
        listed[name.removeprefix("./")] = digest
    present = {str(p.relative_to(folder)) for p in folder.rglob("*") if p.is_file() and p.name != "SHA256SUMS"}
    assert present == set(listed), present ^ set(listed)
    for name, digest in listed.items():
        assert hashlib.sha256((folder / name).read_bytes()).hexdigest() == digest, name
    return listed


if __name__ == "__main__":
    test_research_copy()
    test_synthetic()
    test_committed()
    test_real()
    test_cdn_index()
    print("manifest: ok")
