"""Tiger package reader: Destiny 1 PS4 (package version 24, little-endian) and the December 2013 Xbox 360 internal
alpha (version 11, big-endian). Layout: docs/tiger-package-format.md.

A logical package is the set of files <name>_<id>_<patch>.pkg; the highest patch holds the current entry and
block tables, and each block names the patch file that stores it. Stored blocks are checked against their
SHA-1 before use (version 11 stores each SHA-1 as five byte-swapped words); compressed blocks (flag 1) are
decoded with the game's own Oodle decoder (oodle.py; the PS4 executable's decoder reads the alpha's blocks too).

    pkgs = Packages("<dir with .pkg files>")
    data = pkgs.read(0x80a5ffbe)   # a tag by its file hash (0x80800000 + (package id << 13) + entry index)

Packages.remote(<URL prefix>, <current patch file names>) reads packages served over HTTP with range requests
(RangeFile), fetching only the header, tables and the blocks that are read.
"""
import hashlib
import re
import struct
import time
import urllib.error
import urllib.parse
import urllib.request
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
        # reference: the tag's class (a type id shaped like a file hash, e.g. 0x80801750)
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

    def __init__(self, raw, order="<"):
        # +8 is one u32, patch | flags << 16, in the package's byte order
        self.offset, self.size, word = struct.unpack_from(order + "III", raw, 0)
        self.patch, self.flags = word & 0xFFFF, word >> 16
        self.sha1 = bytes(raw[12:32]) if order == "<" else swap_words(raw[12:32])


def swap_words(sha1):
    """A version 11 SHA-1: five 32-bit words stored byte-swapped."""
    return b"".join(sha1[i:i + 4][::-1] for i in range(0, 20, 4))


# Per version: byte order, entry table (count, offset, SHA-1) and block table header offsets, named-tag table.
FORMATS = {24: ("<", 0xB4, 0xD0, 0xEC), 11: (">", 0x100, 0x11C, None)}


class RangeFile:
    """A package file read over HTTP with range requests (read-only, seek and read), for a reader that needs a few
    tags from packages too large to download whole. Block contents are still checked against their SHA-1."""

    def __init__(self, url):
        self.url, self.pos = url, 0

    def seek(self, pos):
        self.pos = pos

    def read(self, n):
        if n <= 0:
            return b""
        req = urllib.request.Request(self.url, headers={"User-Agent": "destiny-1/tiger",
                                                         "Range": f"bytes={self.pos}-{self.pos + n - 1}"})
        for attempt in range(4):  # the server sometimes answers 5xx or drops a connection; retry those
            try:
                with urllib.request.urlopen(req, timeout=120) as r:
                    data = r.read()
                break
            except urllib.error.HTTPError as e:
                if e.code < 500 or attempt == 3:
                    raise
            except (urllib.error.URLError, OSError):
                if attempt == 3:
                    raise
            time.sleep(2 ** attempt)
        if len(data) != n:
            raise ValueError(f"{self.url}: asked for {n} bytes at {self.pos}, got {len(data)}")
        self.pos += len(data)
        return data

    def __enter__(self):
        return self

    def __exit__(self, *exc):
        return False


def _open(path):
    if isinstance(path, str) and path.startswith(("http://", "https://")):
        return RangeFile(path)
    return open(path, "rb")


class Package:
    def __init__(self, directory, base, package_id, patches, *, startup=False, language=None):
        self.startup = startup
        self.language_suffix = "_" + language if language else ""
        self.directory, self.base, self.id = directory, base, package_id
        self.patches = sorted(patches)
        latest = self.path(self.patches[-1])
        with _open(latest) as f:
            h = f.read(HEADER_SIZE)
            version = struct.unpack_from("<H", h, 0)[0]
            if version not in FORMATS:
                version = struct.unpack_from(">H", h, 0)[0]
            if version not in FORMATS:
                raise ValueError(f"{latest}: unknown package version")
            order, entries_at, blocks_at, named_at = FORMATS[version]
            self.version, self.order = version, order
            self.platform, pid = struct.unpack_from(order + "HH", h, 2)
            if pid != package_id:
                raise ValueError(f"{latest}: id {pid:#x}")
            if version == 24:
                self.patch_id, self.language = struct.unpack_from("<HH", h, 0x20)
            else:
                self.patch_id, self.language = self.patches[-1], None  # not located in the version 11 header
            ne, eo = struct.unpack_from(order + "II", h, entries_at)
            nb, bo = struct.unpack_from(order + "II", h, blocks_at)
            f.seek(eo)
            raw = f.read(16 * ne)
            if version == 11 and hashlib.sha1(raw).digest() != swap_words(h[entries_at + 8:entries_at + 28]):
                raise ValueError(f"{latest}: entry table fails its SHA-1")
            self.entries = [Entry(*struct.unpack_from(order + "IIQ", raw, 16 * i)) for i in range(ne)]
            f.seek(bo)
            raw = f.read(32 * nb)
            if version == 11 and hashlib.sha1(raw).digest() != swap_words(h[blocks_at + 8:blocks_at + 28]):
                raise ValueError(f"{latest}: block table fails its SHA-1")
            self.blocks = [Block(raw[32 * i:32 * i + 32], order) for i in range(nb)]
            self.named = []
            if named_at is not None:
                nn, no = struct.unpack_from(order + "II", h, named_at)
                f.seek(no)
                raw = f.read(68 * nn)
                for i in range(nn):
                    fh, cls = struct.unpack_from("<II", raw, 68 * i)
                    name = raw[68 * i + 8:68 * i + 68].split(b"\0", 1)[0].decode("latin1")
                    self.named.append((fh, cls, name))
        self._files = {}
        self._cache = OrderedDict()

    def close(self):
        for f in self._files.values():
            if hasattr(f, "close"):
                f.close()
        self._files.clear()
        self._cache.clear()

    def path(self, patch):
        prefix = self.base if self.startup else f"{self.base}_{self.id:04x}{self.language_suffix}"
        name = f"{prefix}_{patch}.pkg"
        if isinstance(self.directory, str):  # a URL prefix (Packages.remote)
            return self.directory + urllib.parse.quote(name)
        return self.directory / name

    def block(self, i):
        if i in self._cache:
            self._cache.move_to_end(i)
            return self._cache[i]
        b = self.blocks[i]
        if b.flags & ~1:
            raise ValueError(f"package {self.id:04x} block {i}: unsupported flags {b.flags:#x}")
        f = self._files.get(b.patch)
        if f is None:
            f = self._files[b.patch] = _open(self.path(b.patch))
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
    """Index by ID. Include English packages on request, rejecting ambiguous IDs."""

    def __init__(self, directory, eboot=None, *, include_startup=False, include_english=False):
        if eboot:
            oodle.init(eboot)
        groups = {}
        self._startup = set()
        self._english = set()
        for p in Path(directory).glob("*.pkg"):
            if include_startup and (u := re.fullmatch(r"(.+_unp4)_(\d+)\.pkg", p.name)):
                with p.open("rb") as f:
                    version, _, pid = struct.unpack("<HHH", f.read(6))
                if version != 24:
                    raise ValueError(f"{p}: unsupported startup package version {version}")
                groups.setdefault((u[1], pid), []).append(int(u[2]))
                self._startup.add(pid)
                continue
            if include_english and (en := re.fullmatch(r"(.+)_([0-9a-f]{4})_en_(\d+)\.pkg", p.name)):
                pid = int(en[2], 16)
                self._english.add(pid)
                groups.setdefault((en[1], pid, "en"), []).append(int(en[3]))
                continue
            m = _NAME.match(p.name)
            if not m:
                continue
            key = (m["base"], int(m["id"], 16))
            groups.setdefault(key, []).append(int(m["patch"]))
        self.directory = Path(directory)
        self._groups = {}
        for (base, pid, *_), patches in groups.items():
            if (pid in self._startup or pid in self._english) and pid in self._groups:
                raise ValueError(f"ambiguous package id {pid:#x}")
            self._groups.setdefault(pid, (base, patches))
        self._open = {}

    @classmethod
    def remote(cls, url, names, eboot=None):
        """Packages served at url (a prefix ending in /), read with range requests: names lists each package's
        latest patch file (<name>_<id>_<patch>.pkg); older patch files are found from the block table."""
        if eboot:
            oodle.init(eboot)
        self = cls.__new__(cls)
        self.directory, self._groups, self._open = url, {}, {}
        self._startup = set()
        self._english = set()
        for n in names:
            m = _NAME.match(n)
            self._groups[int(m["id"], 16)] = (m["base"], [int(m["patch"])])
        return self

    def release_all(self):
        for pid in list(self._open):
            self.release(pid)

    def release(self, pid):
        """Release cached blocks and file handles after an offline package scan."""
        package = self._open.pop(pid, None)
        if package:
            package.close()

    def language(self, pid):
        return "en" if pid in self._english else None

    def ids(self):
        return sorted(self._groups)

    def package(self, pid):
        if pid not in self._open:
            base, patches = self._groups[pid]
            self._open[pid] = Package(self.directory, base, pid, patches, startup=pid in self._startup,
                                      language=self.language(pid))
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
