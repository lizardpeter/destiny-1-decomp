"""Tiger package reader (Destiny 1 PS4, package version 24). Layout: docs/tiger-package-format.md.

A logical package is the set of files <name>_<id>_<patch>.pkg; the highest patch holds the current entry and
block tables, and each block names the patch file that stores it. Stored blocks are checked against their
SHA-1 before use; compressed blocks (flag 1) are decoded with the game's own Oodle decoder (oodle.py).

    pkgs = Packages("<dir with .pkg files>")
    data = pkgs.read(0x80a5ffbe)   # a tag by its file hash (0x80800000 + (package id << 13) + entry index)
"""
import hashlib
import re
import struct
from collections import OrderedDict
from pathlib import Path

import oodle

HEADER_SIZE = 0x140
FILE_HASH_BASE = 0x80800000
_NAME = re.compile(r"^(?P<base>.+)_(?P<id>[0-9a-f]{4})_(?P<patch>\d+)\.pkg$")


def file_hash(package_id, index):
    return FILE_HASH_BASE + (package_id << 13) + index


def split_hash(h):
    """(package id, entry index) of a file hash, or None when it is not one."""
    if not FILE_HASH_BASE <= h < 0x81000000 + 0x7FFFFFF and h & 0x80000000:
        return None
    rel = h - FILE_HASH_BASE
    if rel < 0:
        return None
    return rel >> 13, rel & 0x1FFF


class Entry:
    __slots__ = ("reference", "info", "block", "offset", "size")

    def __init__(self, reference, info, packed):
        self.reference, self.info = reference, info
        self.block = packed & 0x3FFF
        self.offset = ((packed >> 14) & 0x3FFF) << 4
        self.size = (packed >> 28) & 0x3FFFFFFF

    @property
    def type(self):
        return self.info & 0xFF

    @property
    def subtype(self):
        return self.info >> 24


class Block:
    __slots__ = ("offset", "size", "patch", "flags", "sha1")

    def __init__(self, raw):
        self.offset, self.size, self.patch, self.flags = struct.unpack_from("<IIHH", raw, 0)
        self.sha1 = bytes(raw[12:32])


class Package:
    def __init__(self, directory, base, package_id, patches):
        self.directory, self.base, self.id = Path(directory), base, package_id
        self.patches = sorted(patches)
        latest = self.path(self.patches[-1])
        with open(latest, "rb") as f:
            h = f.read(HEADER_SIZE)
            version, platform, pid = struct.unpack_from("<HHH", h, 0)
            if version != 24 or pid != package_id:
                raise ValueError(f"{latest}: version {version}, id {pid:#x}")
            self.platform = platform
            self.patch_id, self.language = struct.unpack_from("<HH", h, 0x20)
            ne, eo = struct.unpack_from("<II", h, 0xB4)
            nb, bo = struct.unpack_from("<II", h, 0xD0)
            nn, no = struct.unpack_from("<II", h, 0xEC)
            f.seek(eo)
            raw = f.read(16 * ne)
            self.entries = [Entry(*struct.unpack_from("<IIQ", raw, 16 * i)) for i in range(ne)]
            f.seek(bo)
            raw = f.read(32 * nb)
            self.blocks = [Block(raw[32 * i:32 * i + 32]) for i in range(nb)]
            f.seek(no)
            raw = f.read(68 * nn)
            self.named = []
            for i in range(nn):
                fh, cls = struct.unpack_from("<II", raw, 68 * i)
                name = raw[68 * i + 8:68 * i + 68].split(b"\0", 1)[0].decode("latin1")
                self.named.append((fh, cls, name))
        self._files = {}
        self._cache = OrderedDict()

    def path(self, patch):
        return self.directory / f"{self.base}_{self.id:04x}_{patch}.pkg"

    def block(self, i):
        if i in self._cache:
            self._cache.move_to_end(i)
            return self._cache[i]
        b = self.blocks[i]
        if b.flags & ~1:
            raise ValueError(f"package {self.id:04x} block {i}: unsupported flags {b.flags:#x}")
        f = self._files.get(b.patch)
        if f is None:
            f = self._files[b.patch] = open(self.path(b.patch), "rb")
        f.seek(b.offset)
        raw = f.read(b.size)
        if len(raw) != b.size or hashlib.sha1(raw).digest() != b.sha1:
            raise ValueError(f"package {self.id:04x} block {i} (patch {b.patch}): stored bytes fail SHA-1")
        data = oodle.decompress(raw) if b.flags & 1 else raw
        self._cache[i] = data
        if len(self._cache) > 64:
            self._cache.popitem(last=False)
        return data

    def read(self, index):
        e = self.entries[index]
        out = bytearray()
        bi, off = e.block, e.offset
        while len(out) < e.size:
            b = self.block(bi)
            if off > len(b):
                raise ValueError(f"package {self.id:04x} entry {index}: offset past block {bi}")
            n = min(e.size - len(out), len(b) - off)
            if n == 0:
                raise ValueError(f"package {self.id:04x} entry {index}: empty block {bi}")
            out += b[off:off + n]
            bi, off = bi + 1, 0
        return bytes(out)


class Packages:
    """Every package in a directory, by id (one language: language-specific variants are skipped)."""

    def __init__(self, directory, eboot=None):
        if eboot:
            oodle.init(eboot)
        groups = {}
        for p in Path(directory).glob("*.pkg"):
            m = _NAME.match(p.name)
            if not m:
                continue
            key = (m["base"], int(m["id"], 16))
            groups.setdefault(key, []).append(int(m["patch"]))
        self.directory = Path(directory)
        self._groups = {}
        for (base, pid), patches in groups.items():
            self._groups.setdefault(pid, (base, patches))
        self._open = {}

    def ids(self):
        return sorted(self._groups)

    def package(self, pid):
        if pid not in self._open:
            base, patches = self._groups[pid]
            self._open[pid] = Package(self.directory, base, pid, patches)
        return self._open[pid]

    def has(self, h):
        s = split_hash(h)
        return s is not None and s[0] in self._groups and s[1] < len(self.package(s[0]).entries)

    def entry(self, h):
        pid, idx = split_hash(h)
        return self.package(pid).entries[idx]

    def read(self, h):
        pid, idx = split_hash(h)
        return self.package(pid).read(idx)
