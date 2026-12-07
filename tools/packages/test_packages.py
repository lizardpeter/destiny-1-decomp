#!/usr/bin/env python3
"""Tests for the package reader (tiger.py) and the Oodle route (oodle.py, eboot.py).

    python3 -I tools/packages/test_packages.py                   synthetic packages only
    python3 -I tools/packages/test_packages.py <eboot.bin>       also decode real blocks with the game's Oodle

The synthetic part builds v24 packages in a temporary directory: two patch files, a block owned by an older
patch, an entry that spans blocks, the named table, and a stored block whose bytes no longer match its SHA-1
(must be refused); then a version 11 (X360 alpha, big-endian) package with an entry spanning blocks, and the
same package with a damaged entry table (refused). The real part downloads two pinned files of the investment
package (patches 5 and 6 of 012f, public R2 keys, sha256 checked), decodes the globals and progression
definitions tags with the game's decoder and checks them against analysis/ps4-0133/investment/index.tsv; then
the alpha's investment globals package (pinned), whose root it decodes with the same decoder and checks byte
for byte. (A damaged stream is never handed to the
decoder: its error path reaches unbound imports, eboot.py. The SHA-1 check in front of it is what the synthetic
part tests.)
"""
import hashlib
import json
import struct
import sys
import tempfile
import urllib.parse
import urllib.request
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import tiger  # noqa: E402
import item_table  # noqa: E402
import wire_schema  # noqa: E402

ROOT = HERE.parents[1]
R2 = "https://r2.houseofkublai.com/"
REAL = {"ps4_investment_globals_012f_5.pkg": "eed252147702c4c0a8e26b6273ee60de13b62f1399a4a6d2e50d53c4beaaab59",
        "ps4_investment_globals_012f_6.pkg": "64c3ca342bdb741e4672aa4593e2925466f8122e5ed7aba20b862af88d61bbb9",
        # the item definitions (item_table.py)
        "ps4_investment_globals_0131_2.pkg": "0c8f3e926413cd54227523706c598bdf3e2edcf84068f416823488e8a48b4dd1",
        "ps4_investment_globals_0131_3.pkg": "adc28dd039064ec4787b3e1127e57f5de6631e91ab8780c0e1fe550092380385",
        "ps4_investment_globals_0131_4.pkg": "22e15d06cdd0439471311665f7a0f25964d7deae94a0476144e4db2591d78b41",
        "ps4_investment_globals_0131_5.pkg": "5e808f4b7b6a16f57d446c4bab29824d55bb964f9a37458dbf09e0570a9382ca",
        "ps4_investment_globals_0131_6.pkg": "47bdd13ca9b0186318077ef6ea0b1b0fa38dce2f406658253857af6503de9ecc",
        "ps4_investment_globals_0132_2.pkg": "d10d863cbd6704302de594fa931a53a89f4b5793fc43cf3ad527e61aa5a5e83a",
        "ps4_investment_globals_0132_3.pkg": "de2aab9df11b314765c69c475bbdce3dd8f572ad91ef25b4df6fb498a88f2330",
        "ps4_investment_globals_0132_4.pkg": "a3bbb632d7a1871c7ecefa64a09dd3c595919af959d42c33b7b678abafb5fa3a",
        "ps4_investment_globals_0132_5.pkg": "55bb47b8a762145bfaeefb7a81a188583d1db6af13295e1cf438f10acc2cd25a",
        "ps4_investment_globals_0132_6.pkg": "6f978a6c98d57af7cbeab4d7a84fc2a0bbc7c98a6fab4832051fb1cffc2b1eea"}
GLOBALS, PROGRESSIONS = 0x80A5FFB4, 0x80A5FFC4
ALPHA = ("destiny/X360 Internal Alpha 2013-12-03/packages/360_investment_globals_0071_0.pkg",
         "24c238224c7463dd81abe839b75c6d8b14a6aa53846b9a335152244442d8c652")
ALPHA_ROOT = 0x808E2002   # the alpha's investment root (class 0x80801b2d): 528 bytes, 64 handles from +0xc


def build_package(path, pid, patch, entries, blocks, named=(), version=24):
    """entries: [(reference, info, block, offset, size)]; blocks: [(patch, payload, offset in an older patch's
    file or None: stored in this file)]. Version 24 (PS4, little-endian) or 11 (X360 alpha, big-endian: tables
    at 0x100 / 0x11c with their SHA-1, each SHA-1 stored as byte-swapped words, no named table)."""
    order = "<" if version == 24 else ">"
    sha = (lambda d: hashlib.sha1(d).digest()) if version == 24 else (lambda d: tiger.swap_words(hashlib.sha1(d).digest()))
    body = bytearray(0x1000)
    table_entries = b"".join(struct.pack(order + "IIQ", r, i, b | (o >> 4) << 14 | s << 28) for r, i, b, o, s in entries)
    block_rows, data = [], bytearray()
    for bpatch, payload, elsewhere in blocks:
        off = 0x4000 + len(data) if elsewhere is None else elsewhere
        if elsewhere is None:
            data += payload
        block_rows.append(struct.pack(order + "III", off, len(payload), bpatch) + sha(payload))
    named_rows = b"".join(struct.pack("<II", h, c) + n.encode().ljust(60, b"\0") for h, c, n in named)
    rows = b"".join(block_rows)
    h = bytearray(0x140)
    struct.pack_into(order + "HHH", h, 0, version, 7 if version == 24 else 3, pid)
    if version == 24:
        struct.pack_into("<HH", h, 0x20, patch, 0)
        struct.pack_into("<II", h, 0xB4, len(entries), 0x400)
        struct.pack_into("<II", h, 0xD0, len(blocks), 0x800)
        struct.pack_into("<II", h, 0xEC, len(named), 0xC00)
    else:
        struct.pack_into(">II", h, 0x100, len(entries), 0x400)
        h[0x108:0x11C] = sha(table_entries)
        struct.pack_into(">II", h, 0x11C, len(blocks), 0x800)
        h[0x124:0x138] = sha(rows)
    body[:0x140] = h
    body[0x400:0x400 + len(table_entries)] = table_entries
    body[0x800:0x800 + len(rows)] = rows
    body[0xC00:0xC00 + len(named_rows)] = named_rows
    body += b"\0" * (0x4000 - len(body)) + data
    Path(path).write_bytes(bytes(body))


def synthetic():
    with tempfile.TemporaryDirectory() as tmp:
        b0 = bytes(range(256)) * 64          # 16 KiB, owned by patch 0
        b1 = b"\xAB" * 0x40000               # a full block in patch 1
        b2 = b"tail" * 100
        entries = [(0x80801750, 16, 0, 0x10, 0x100),              # inside block 0
                   (0x80801779, 16 | 1 << 24, 1, 0x3FFF0, 0x20),   # spans blocks 1 and 2
                   (0x1234, 8, 2, 0, len(b2))]
        build_package(Path(tmp) / "test_pkg_0042_0.pkg", 0x42, 0, entries[:1], [(0, b0, None)])
        build_package(Path(tmp) / "test_pkg_0042_1.pkg", 0x42, 1, entries,
                      [(0, b0, 0x4000), (1, b1, None), (1, b2, None)], named=[(0x80840002, 0x80801779, "two")])
        pkgs = tiger.Packages(tmp)
        assert pkgs.ids() == [0x42]
        p = pkgs.package(0x42)
        assert p.patches == [0, 1] and len(p.entries) == 3 and p.named == [(0x80840002, 0x80801779, "two")]
        assert pkgs.read(tiger.file_hash(0x42, 0)) == b0[0x10:0x110]
        assert pkgs.read(tiger.file_hash(0x42, 1)) == b1[0x3FFF0:] + b2[:0x10]
        assert pkgs.entry(tiger.file_hash(0x42, 1)).subtype == 1
        assert tiger.split_hash(tiger.file_hash(0x42, 7)) == (0x42, 7)
        assert pkgs.has(tiger.file_hash(0x42, 2)) and not pkgs.has(tiger.file_hash(0x42, 3))
        assert not pkgs.has(0x12345678)
        # A stored block that no longer matches its SHA-1 is refused.
        f = Path(tmp) / "test_pkg_0042_1.pkg"
        raw = bytearray(f.read_bytes())
        raw[0x4000 + 5] ^= 1
        f.write_bytes(bytes(raw))
        try:
            tiger.Packages(tmp).read(tiger.file_hash(0x42, 1))
        except ValueError as e:
            assert "SHA-1" in str(e)
        else:
            raise AssertionError("corrupted block was accepted")
    # Version 11 (X360 alpha): the same entries, big-endian, with checked tables.
    with tempfile.TemporaryDirectory() as tmp:
        b0 = bytes(range(256)) * 64
        b1 = b"\xCD" * 0x40000
        entries = [(0x80801B2D, 0x400B00, 0, 0x20, 0x80), (0x808001AC, 0x400700, 0, 0x3FF0, 0x20)]
        f = Path(tmp) / "360_test_0071_0.pkg"
        build_package(f, 0x71, 0, entries, [(0, b0, None), (0, b1, None)], version=11)
        pkgs = tiger.Packages(tmp)
        p = pkgs.package(0x71)
        assert (p.version, p.platform, len(p.entries), p.named) == (11, 3, 2, [])
        assert pkgs.entry(tiger.file_hash(0x71, 0)).reference == 0x80801B2D
        assert pkgs.read(tiger.file_hash(0x71, 0)) == b0[0x20:0xA0]
        assert pkgs.read(tiger.file_hash(0x71, 1)) == b0[0x3FF0:] + b1[:0x10]  # spans both blocks
        raw = bytearray(f.read_bytes())
        raw[0x400] ^= 1                       # the entry table no longer matches its SHA-1
        f.write_bytes(bytes(raw))
        try:
            tiger.Packages(tmp).package(0x71)
        except ValueError as e:
            assert "entry table" in str(e)
        else:
            raise AssertionError("damaged version 11 entry table was accepted")
    print("tiger: synthetic packages ok (versions 24 and 11)")


def fetch(key, sha, directory):
    url = R2 + urllib.parse.quote(key)
    data = urllib.request.urlopen(urllib.request.Request(url, headers={"User-Agent": "destiny-1/test"})).read()
    if hashlib.sha256(data).hexdigest() != sha:
        raise AssertionError(f"{key}: sha256 mismatch")
    (Path(directory) / Path(key).name).write_bytes(data)


def schema():
    """wire_schema.py on a synthetic executable and message table; the committed messages against the committed
    message table."""
    data = bytearray(0x400)
    struct.pack_into("<QIIII", data, 0xE0, 0x10, 0x1234ABCD, 0, 0x80801899, 0x18)  # hash record of the 0x18-byte type
    struct.pack_into("<QIIII", data, 0xF8, 0x10, 0x0BADF00D, 0, 0x80801899, 0x20)  # nearer, another size: not its hash
    struct.pack_into("<I", data, 0x13C, wire_schema.DESCRIPTOR_CLASS)
    struct.pack_into("<qIIIIII", data, 0x140, 3, 0x80801732, 0x18, 0, 0, 0, 0)
    m = [0x160 + 0x28 * i for i in range(3)]
    struct.pack_into("<i", data, m[0], 0); data[m[0] + 0x10] = 5; struct.pack_into("<Iiii", data, m[0] + 0x14, 0xFFFFFFFF, 0, 4, 0)
    struct.pack_into("<i", data, m[1], 4); data[m[1] + 0x10:m[1] + 0x12] = bytes([1, 1])
    struct.pack_into("<Iiii", data, m[1] + 0x14, 0x80800023, 1, 0, 0)
    struct.pack_into("<i", data, m[2], 8); data[m[2] + 0x10] = 11; struct.pack_into("<Iiii", data, m[2] + 0x14, 0xFFFFFFFF, -3, 9, 7)
    struct.pack_into("<I", data, 0x1EC, wire_schema.DESCRIPTOR_CLASS)               # an array type, no hash
    struct.pack_into("<qIIIIII", data, 0x1F0, 1, 0x80800023, 8, 0, 0, 2, 0)
    struct.pack_into("<i", data, 0x210, 4); data[0x220] = 5; struct.pack_into("<Iiii", data, 0x224, 0xFFFFFFFF, -2**31, 32, 0)
    table = bytearray(0x20 + 0x10 + 0x40)
    struct.pack_into("<qq", table, 0x18, 1, 0x10)
    struct.pack_into("<III", table, 0x40 + 0x10, 0x1F7, 0x80801732, 0x80800023)
    got = wire_schema.schema(bytes(data), bytes(table))
    assert got == {"messages": {"0x1f7": {"req": "0x80801732", "res": "0x80800023"}}, "types": {
        "0x80801732": {"hash": "0x1234abcd", "size": 0x18, "members": [
            {"kind": 5, "off": 0, "bits": 4}, {"kind": 1, "off": 4, "pres": 1, "type": "0x80800023", "count_at": 0},
            {"kind": 11, "off": 8, "bias": -3, "bits": 9, "p2": 7}]},
        "0x80800023": {"size": 8, "array": 2, "members": [{"kind": 5, "off": 4, "bias": -2**31, "bits": 32}]}}}, got
    data[m[2] + 0x10] = 60                                                         # an impossible kind: not a type
    assert "0x80801732" not in wire_schema.types(bytes(data))
    committed = json.loads((wire_schema.INVESTMENT / "wire_schema.json").read_text())
    tags = wire_schema.INVESTMENT / "tags" / f"{wire_schema.MESSAGE_TABLE:08x}.bin"
    assert committed["messages"] == wire_schema.messages(tags.read_bytes()) and len(committed["messages"]) == 101
    missing = {t for msg in committed["messages"].values() for t in msg.values()} - set(committed["types"])
    assert not missing, missing
    print(f"schema: synthetic descriptors ok; {len(committed['messages'])} messages, {len(committed['types'])} types")


def real(eboot):
    out = Path(tempfile.mkdtemp()) / "wire_schema.json"
    table = (wire_schema.INVESTMENT / "tags" / f"{wire_schema.MESSAGE_TABLE:08x}.bin").read_bytes()
    wire_schema.write(wire_schema.schema(Path(eboot).read_bytes(), table), out)
    assert out.read_bytes() == (wire_schema.INVESTMENT / "wire_schema.json").read_bytes(), "wire_schema.json differs"
    print("schema: wire_schema.json regenerated from the executable, byte-identical")
    expected = {}
    for line in (ROOT / "analysis/ps4-0133/investment/index.tsv").read_text().splitlines()[2:]:
        _off, h, _cls, size, sha = line.split("\t")
        expected[int(h, 16)] = (int(size), sha)
    with tempfile.TemporaryDirectory() as tmp:
        for name, sha in REAL.items():
            fetch(f"destiny/CUSA00219_01.33/packages/{name}", sha, tmp)
        pkgs = tiger.Packages(tmp, eboot)
        for h in (GLOBALS, PROGRESSIONS):
            blob = pkgs.read(h)
            assert (len(blob), hashlib.sha256(blob).hexdigest()) == expected[h], hex(h)
        g = pkgs.read(GLOBALS)
        assert struct.unpack_from("<h", g, 8 + 0x166)[0] == 117  # the level progression's index
        out = Path(tmp) / "items.tsv"
        item_table.write(item_table.table(pkgs.read(item_table.ITEM_MAP),
                                          lambda h: (pkgs.entry(h).reference, pkgs.read(h))), out)
        assert out.read_bytes() == (item_table.INVESTMENT / "items.tsv").read_bytes(), "items.tsv differs"
        print("items: items.tsv regenerated from the real packages, byte-identical")
    print("oodle: real blocks decoded with the game's decoder and match index.tsv")
    # The X360 alpha (version 11): its blocks decode with the same decoder; the investment root's bytes are pinned.
    with tempfile.TemporaryDirectory() as tmp:
        fetch(*ALPHA, tmp)
        pkgs = tiger.Packages(tmp, eboot)
        root = pkgs.read(ALPHA_ROOT)
        assert pkgs.entry(ALPHA_ROOT).reference == 0x80801B2D
        assert (len(root), hashlib.sha256(root).hexdigest()) == (
            528, "9752c76a8cae6792014decff04f1400f75f5c24df2e31b9fbd445148b1d9fdd7"), hashlib.sha256(root).hexdigest()
        handles = [struct.unpack_from(">I", root, 0xC + 8 * k)[0] for k in range(64)]
        assert [i for i, h in enumerate(handles) if h == 0xFFFFFFFF] == [40, 41, 43, 44, 45]
        assert all(pkgs.has(h) for h in handles if h != 0xFFFFFFFF)
    print("oodle: alpha (version 11) blocks decoded with the same decoder; investment root as pinned")


def items():
    """item_table.py on a synthetic definition, then the committed items.tsv against the committed item map and
    Bungie's manifest (every class it derives must be the class Bungie gives the same hash)."""
    blob = bytearray(0x200)
    struct.pack_into("<I", blob, 0x78, 0xDEADBEEF)
    blob[0x88:0x8b] = bytes([9, 20, 4])
    struct.pack_into("<q", blob, 0x18, 0xE0)                     # equip block at 0xf8
    struct.pack_into("<qq", blob, 0xF8, 1, 0x20)                  # one requirement list at 0x130
    struct.pack_into("<ib", blob, 0xF8 + 0x14, 7, 3)              # exclusive 7, equipment row 3
    struct.pack_into("<qq", blob, 0x130, 2, 0x18)                 # two flags at 0x160
    struct.pack_into("<IIII", blob, 0x160, 1, 2518, 1, 99)
    struct.pack_into("<q", blob, 0x50, 0x120)                     # stats at 0x170
    struct.pack_into("<qq", blob, 0x170, 2, 0x8)                  # at 0x190
    struct.pack_into("<BxxxiBxxxi", blob, 0x190, 1, -5, 12, 40)
    struct.pack_into("<q", blob, 0x60, 0x48)                      # arrangement at 0xa8
    struct.pack_into("<qq", blob, 0xA8, 2, 0xE0)                  # base list at 0xb0 + 0xe0 + 0x10 = 0x1a0
    struct.pack_into("<bBhbBh", blob, 0x1A0, 3, 0, 11, -1, 0, 1229)
    struct.pack_into("<qq", blob, 0xC8, 1, 0xE8)                  # gear list at 0xd0 + 0xe8 + 0x10 = 0x1c8
    struct.pack_into("<bBh", blob, 0x1C8, 5, 0, 4066)
    struct.pack_into("<h", blob, 0xA8 + 0x60, 39)
    imap = bytearray(0x30 + 0x18)
    struct.pack_into("<qq", imap, 8, 1, 0x10)                     # one row at 0x30
    struct.pack_into("<I", imap, 0x30, 0xDEADBEEF)
    struct.pack_into("<I", imap, 0x30 + 16, 0x80A62DA1)
    rows = item_table.table(bytes(imap), lambda h: (item_table.DEFINITION_CLASS, bytes(blob)))
    assert rows == [{"index": 0, "hash": 0xDEADBEEF, "definition": "80a62da1", "slot": 9, "level": 20, "tier": 4,
                     "equipment_row": 3, "exclusive": 7, "required_flags": "2518,99", "class": "warlock",
                     "stats": "1:-5,12:40", "pattern": 39, "base": 1229, "gear": "5:4066"}], rows
    for bad in (lambda h: (0x80801807, bytes(blob)), lambda h: (item_table.DEFINITION_CLASS, bytes(0x200))):
        try:
            item_table.table(bytes(imap), bad)
        except ValueError:
            pass
        else:
            raise AssertionError("a wrong class or hash was accepted")

    committed = [l.split("\t") for l in (item_table.INVESTMENT / "items.tsv").read_text().splitlines()[1:]]
    assert committed[0] == item_table.COLUMNS, committed[0]
    imap = (item_table.INVESTMENT / "tags" / f"{item_table.ITEM_MAP:08x}.bin").read_bytes()
    assert [(int(r[1]), int(r[2], 16)) for r in committed[1:]] == item_table.item_map(imap)
    assert [int(r[0]) for r in committed[1:]] == list(range(len(committed) - 1))
    manifest = {}
    with open(ROOT / "analysis/bungie-manifest/items.tsv") as f:
        header = f.readline().rstrip("\n").split("\t")
        for line in f:
            r = dict(zip(header, line.rstrip("\n").split("\t")))
            manifest[r["hash"]] = r
    names = {"0": "titan", "1": "hunter", "2": "warlock"}
    derived = [(r[1], r[9]) for r in committed[1:] if r[9]]
    assert len(derived) > 3000 and all(names.get(manifest[h]["class"]) == c for h, c in derived)
    print(f"items: synthetic definition ok; {len(committed) - 1} committed rows match the item map, "
          f"{len(derived)} classes match Bungie's manifest")


if __name__ == "__main__":
    synthetic()
    items()
    schema()
    if len(sys.argv) > 1:
        real(sys.argv[1])
