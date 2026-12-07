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
import struct
import sys
import tempfile
import urllib.parse
import urllib.request
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import tiger  # noqa: E402

ROOT = HERE.parents[1]
R2 = "https://r2.houseofkublai.com/"
REAL = {"ps4_investment_globals_012f_5.pkg": "eed252147702c4c0a8e26b6273ee60de13b62f1399a4a6d2e50d53c4beaaab59",
        "ps4_investment_globals_012f_6.pkg": "64c3ca342bdb741e4672aa4593e2925466f8122e5ed7aba20b862af88d61bbb9"}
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


def real(eboot):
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


if __name__ == "__main__":
    synthetic()
    if len(sys.argv) > 1:
        real(sys.argv[1])
