#!/usr/bin/env python3
"""Tests for the package reader (tiger.py) and the Oodle route (oodle.py, eboot.py).

    python3 -I tools/packages/test_packages.py                   synthetic packages only
    python3 -I tools/packages/test_packages.py <eboot.bin>       also decode real blocks with the game's Oodle

The synthetic part builds v24 packages in a temporary directory: two patch files, a block owned by an older
patch, an entry that spans blocks, the named table, and a stored block whose bytes no longer match its SHA-1
(must be refused). The real part downloads two pinned files of the investment package (patches 5 and 6 of
012f, public R2 keys, sha256 checked), decodes the globals and progression definitions tags with the game's
decoder and checks them against analysis/ps4-0133/investment/index.tsv. (A damaged stream is never handed to the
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


def build_package(path, pid, patch, entries, blocks, named=()):
    """entries: [(reference, info, block, offset, size)]; blocks: [(patch, payload, offset in an older patch's
    file or None: stored in this file)]."""
    body = bytearray(0x1000)
    table_entries = b"".join(struct.pack("<IIQ", r, i, b | (o >> 4) << 14 | s << 28) for r, i, b, o, s in entries)
    block_rows, data = [], bytearray()
    for bpatch, payload, elsewhere in blocks:
        off = 0x4000 + len(data) if elsewhere is None else elsewhere
        if elsewhere is None:
            data += payload
        block_rows.append(struct.pack("<IIHH", off, len(payload), bpatch, 0) + hashlib.sha1(payload).digest())
    named_rows = b"".join(struct.pack("<II", h, c) + n.encode().ljust(60, b"\0") for h, c, n in named)
    h = bytearray(0x140)
    struct.pack_into("<HHH", h, 0, 24, 7, pid)
    struct.pack_into("<HH", h, 0x20, patch, 0)
    struct.pack_into("<II", h, 0xB4, len(entries), 0x400)
    struct.pack_into("<II", h, 0xD0, len(blocks), 0x800)
    struct.pack_into("<II", h, 0xEC, len(named), 0xC00)
    body[:0x140] = h
    body[0x400:0x400 + len(table_entries)] = table_entries
    rows = b"".join(block_rows)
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
    print("tiger: synthetic packages ok")


def real(eboot):
    expected = {}
    for line in (ROOT / "analysis/ps4-0133/investment/index.tsv").read_text().splitlines()[2:]:
        _off, h, _cls, size, sha = line.split("\t")
        expected[int(h, 16)] = (int(size), sha)
    with tempfile.TemporaryDirectory() as tmp:
        for name, sha in REAL.items():
            url = R2 + urllib.parse.quote(f"destiny/CUSA00219_01.33/packages/{name}")
            data = urllib.request.urlopen(urllib.request.Request(url, headers={"User-Agent": "destiny-1/test"})).read()
            if hashlib.sha256(data).hexdigest() != sha:
                raise AssertionError(f"{name}: sha256 mismatch")
            (Path(tmp) / name).write_bytes(data)
        pkgs = tiger.Packages(tmp, eboot)
        for h in (GLOBALS, PROGRESSIONS):
            blob = pkgs.read(h)
            assert (len(blob), hashlib.sha256(blob).hexdigest()) == expected[h], hex(h)
        g = pkgs.read(GLOBALS)
        assert struct.unpack_from("<h", g, 8 + 0x166)[0] == 117  # the level progression's index
    print("oodle: real blocks decoded with the game's decoder and match index.tsv")


if __name__ == "__main__":
    synthetic()
    if len(sys.argv) > 1:
        real(sys.argv[1])
