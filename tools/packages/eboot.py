"""The original executable mapped into this process, for calling its own code from the tools.

The tools decompress package blocks with the game's statically linked Oodle LZ decoder, as d1-native does
(native/src/package_scan.cpp), instead of a separate Oodle runtime. The pinned eboot.bin (sha256 from
target.toml) is mapped at d1-native's base 0x800000000 with its loadable segments at their addresses and its
relative relocations applied, so code that reads pointer tables works. Of the imports only the libc memory
functions are bound (to the host's, the same System V functions): code that calls any other import must not be
run. The slots come from analysis/<build>/imports.tsv.

Linux x86-64 only (the game's calling convention is the host's System V).
"""
import ctypes
import hashlib
import struct
import tomllib
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
IMAGE_BASE = 0x800000000
PT_LOAD, PT_DYNAMIC, PT_SCE_DYNLIBDATA = 1, 2, 0x61000000
DT_SCE_RELA, DT_SCE_RELASZ = 0x6100002F, 0x61000031
R_X86_64_RELATIVE = 8

_libc = ctypes.CDLL(None, use_errno=True)
_libc.mmap.restype = ctypes.c_void_p
_libc.mmap.argtypes = [ctypes.c_void_p, ctypes.c_size_t, ctypes.c_int, ctypes.c_int, ctypes.c_int, ctypes.c_long]
PROT_RWX, MAP_PRIVATE_ANON, MAP_FIXED_NOREPLACE = 7, 0x22, 0x100000

_mapped = None
HOST_LIBC = ("memcpy", "memmove", "memset", "memcmp")


def pinned_sha256(build="ps4-0133"):
    cfg = tomllib.loads((ROOT / "target.toml").read_text())
    return next(b for b in cfg["build"] if b["id"] == build)["exe"]["sha256"]


def relative_relocations(data):
    """{image-relative address: addend} of every R_X86_64_RELATIVE relocation (SCE dynlib tables)."""
    phoff, = struct.unpack_from("<Q", data, 0x20)
    phentsize, phnum = struct.unpack_from("<HH", data, 0x36)
    dyn = dlib = None
    for i in range(phnum):
        t, _f, off, _va, _pa, fsz, _msz, _al = struct.unpack_from("<IIQQQQQQ", data, phoff + i * phentsize)
        if t == PT_DYNAMIC:
            dyn = (off, fsz)
        elif t == PT_SCE_DYNLIBDATA:
            dlib = off
    if dyn is None or dlib is None:
        raise ValueError("no dynamic table or SCE dynlib segment")
    tags = {}
    for o in range(dyn[0], dyn[0] + dyn[1], 16):
        t, v = struct.unpack_from("<qQ", data, o)
        tags.setdefault(t, v)
    base, out = dlib + tags[DT_SCE_RELA], {}
    for o in range(0, tags[DT_SCE_RELASZ], 24):
        off, info, add = struct.unpack_from("<QQq", data, base + o)
        if info & 0xFFFFFFFF == R_X86_64_RELATIVE:
            out[off] = add
    return out


def map_eboot(path, build="ps4-0133"):
    """Map the pinned executable once per process; returns the base address."""
    global _mapped
    if _mapped is not None:
        return _mapped
    data = Path(path).read_bytes()
    if hashlib.sha256(data).hexdigest() != pinned_sha256(build):
        raise ValueError(f"{path}: not the pinned original eboot.bin of {build}")
    phoff, = struct.unpack_from("<Q", data, 0x20)
    count, = struct.unpack_from("<H", data, 0x38)
    loads = []
    for i in range(count):
        ptype, _, off, va, _, filesz, memsz, _ = struct.unpack_from("<IIQQQQQQ", data, phoff + 56 * i)
        if ptype == PT_LOAD:
            loads.append((off, va, filesz, memsz))
    size = (max(va + memsz for _, va, _, memsz in loads) + 0xFFFF) & ~0xFFFF
    addr = _libc.mmap(IMAGE_BASE, size, PROT_RWX, MAP_PRIVATE_ANON | MAP_FIXED_NOREPLACE, -1, 0)
    if addr != IMAGE_BASE:
        raise OSError(f"can't map eboot.bin at {IMAGE_BASE:#x}: errno {ctypes.get_errno()}")
    for off, va, filesz, _ in loads:
        ctypes.memmove(addr + va, data[off:off + filesz], filesz)
    for va, addend in relative_relocations(data).items():
        struct.pack_into("<Q", (ctypes.c_char * 8).from_address(addr + va), 0, IMAGE_BASE + addend)
    with open(ROOT / "analysis" / build / "imports.tsv") as f:
        rows = [line.rstrip("\n").split("\t") for line in f][1:]
    for slot, _table, _nid, library, name in rows:
        if library == "libc" and name in HOST_LIBC:
            target = ctypes.cast(getattr(_libc, name), ctypes.c_void_p).value
            struct.pack_into("<Q", (ctypes.c_char * 8).from_address(addr + int(slot, 16)), 0, target)
    _mapped = addr
    return addr
