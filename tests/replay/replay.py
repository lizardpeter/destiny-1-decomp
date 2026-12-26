"""Native replay: the original code and the reconstruction run side by side in one Linux process.

Modelled on lizardpeter/black-ops-2-decomp's tests/replay (its Store build). The pinned eboot.bin is mapped at
d1-native's base (0x800000000, include/d1/image.h), its loadable segments at their addresses. The original is
called through a function pointer at base + va (System V, the host's own convention on Linux); the
reconstruction is the same src/ file d1-native links, built for the test into a shared library together with the
test's probe (tests/replay/<unit>_probe.cpp). The reconstruction reads the game's globals in the mapped image,
so both sides run on the same memory: a test sets the state, runs one side, records the result and every byte of
the state it cares about, puts the state back and runs the other side.

Only the segments are mapped: no relocations or imports are applied, so a function under test must not reach an
absolute pointer in the image's data or an import. Its callees are hooked by the probe where it needs them.

A test module (verify_<unit>.py) declares FUNCTIONS, [(build, va, name), ...] for what it verifies, and
main(eboot_path). run.py runs them, writes build/replay-results.tsv and checks records/functions.tsv against it.
"""
import ctypes
import hashlib
import pathlib
import shutil
import struct
import subprocess
import tempfile

ROOT = pathlib.Path(__file__).resolve().parents[2]
EBOOT_SHA256 = "672f03411c0503dfbcda804cbb9fb27cdd9a8d73a8bcb71bf0c4f688073b0833"  # ps4-0133 (target.toml)
IMAGE_BASE = 0x800000000

# The geometry stress runner sets this in its isolated worker processes.
OPTIMIZATION = "-O2"
CXX = None

_libc = ctypes.CDLL(None, use_errno=True)
_libc.mmap.restype = ctypes.c_void_p
_libc.mmap.argtypes = [ctypes.c_void_p, ctypes.c_size_t, ctypes.c_int, ctypes.c_int, ctypes.c_int, ctypes.c_long]
_libc.munmap.argtypes = [ctypes.c_void_p, ctypes.c_size_t]
PROT_RWX, MAP_PRIVATE_ANON, MAP_FIXED_NOREPLACE = 7, 0x22, 0x100000


class Image:
    """The mapped eboot: index and slice it by image-relative address; a context manager that unmaps it."""

    def __init__(self, addr, size):
        self.addr, self.size = addr, size
        self.view = memoryview((ctypes.c_char * size).from_address(addr)).cast("B")

    def __getitem__(self, key):
        return self.view[key]

    def __setitem__(self, key, value):
        self.view[key] = value

    def __enter__(self):
        return self

    def __exit__(self, *exc):
        self.view.release()
        _libc.munmap(ctypes.c_void_p(self.addr), ctypes.c_size_t(self.size))

    def function(self, va, restype, *argtypes):
        """The original function at va, callable from Python."""
        return ctypes.CFUNCTYPE(restype, *argtypes)(self.addr + va)


def map_image(path, sha256=EBOOT_SHA256):
    data = pathlib.Path(path).read_bytes()
    if hashlib.sha256(data).hexdigest() != sha256:
        raise ValueError(f"{path}: not the pinned original eboot.bin")
    if data[:4] != b"\x7fELF":
        raise ValueError(f"{path}: not a decrypted ELF")
    phoff, = struct.unpack_from("<Q", data, 0x20)
    count, = struct.unpack_from("<H", data, 0x38)
    loads = []
    for i in range(count):
        ptype, _, off, va, _, filesz, memsz, _ = struct.unpack_from("<IIQQQQQQ", data, phoff + 56 * i)
        if ptype == 1:  # PT_LOAD
            loads.append((off, va, filesz, memsz))
    size = (max(va + memsz for _, va, _, memsz in loads) + 0xFFFF) & ~0xFFFF
    addr = _libc.mmap(IMAGE_BASE, size, PROT_RWX, MAP_PRIVATE_ANON | MAP_FIXED_NOREPLACE, -1, 0)
    if addr != IMAGE_BASE:
        raise OSError(f"can't map eboot.bin at {IMAGE_BASE:#x}: errno {ctypes.get_errno()}")
    mem = Image(addr, size)
    for off, va, filesz, _ in loads:
        mem[va:va + filesz] = data[off:off + filesz]
    return mem


LIBC_SHA256 = "c464526471be636de799780112d7f2f91e57164e75a8d53d1117d480d6203937"  # ps4-0133 libc.prx (target.toml)
LIBC_BASE = 0x910000000  # where d1-native loads it


def libc_path(eboot):
    """Sony's libc.prx next to the eboot: <eboot stem>.libc.prx (tools/fetch_originals.py), or sce_module/libc.prx
    in an installed game folder."""
    eboot = pathlib.Path(eboot)
    for p in (eboot.with_suffix(".libc.prx"), eboot.parent / "sce_module" / "libc.prx"):
        if p.exists():
            return p
    raise FileNotFoundError(f"libc.prx not found next to {eboot}")


def map_libc(eboot, guard_slot=0xb4498):
    """libc.prx's loadable segments at LIBC_BASE, for tests that run its own code (its C library functions call
    each other by relative address). No relocations are applied: its stack-guard slot (an import) is pointed at
    a guard of the test's own; anything else it imports must not be reached. Indexed by module-relative address."""
    data = libc_path(eboot).read_bytes()
    if hashlib.sha256(data).hexdigest() != LIBC_SHA256:
        raise ValueError("not the pinned libc.prx")
    phoff, = struct.unpack_from("<Q", data, 0x20)
    count, = struct.unpack_from("<H", data, 0x38)
    loads = []
    for i in range(count):
        ptype, _, off, va, _, filesz, memsz, _ = struct.unpack_from("<IIQQQQQQ", data, phoff + 56 * i)
        if ptype == 1:
            loads.append((off, va, filesz, memsz))
    size = (max(va + memsz for _, va, _, memsz in loads) + 0xFFFF) & ~0xFFFF
    addr = _libc.mmap(LIBC_BASE, size, PROT_RWX, MAP_PRIVATE_ANON | MAP_FIXED_NOREPLACE, -1, 0)
    if addr != LIBC_BASE:
        raise OSError(f"can't map libc.prx at {LIBC_BASE:#x}: errno {ctypes.get_errno()}")
    mem = Image(addr, size)
    for off, va, filesz, _ in loads:
        mem[va:va + filesz] = data[off:off + filesz]
    # its relative relocations (pointers into itself: the locale's strings, tables), from the SCE dynamic data
    dyn = dlib = None
    for i in range(count):
        ptype, _, off, _, _, filesz, _, _ = struct.unpack_from("<IIQQQQQQ", data, phoff + 56 * i)
        if ptype == 2: dyn = (off, filesz)
        elif ptype == 0x61000000: dlib = off
    tags = {}
    for o in range(dyn[0], dyn[0] + dyn[1], 16):
        tag, val = struct.unpack_from("<qQ", data, o)
        if tag == 0: break
        tags.setdefault(tag, val)
    rela, relasz = dlib + tags[0x6100002f], tags[0x61000031]  # DT_SCE_RELA, DT_SCE_RELASZ
    for o in range(rela, rela + relasz, 24):
        where, info, addend = struct.unpack_from("<QQq", data, o)
        if info & 0xffffffff == 8:  # R_X86_64_RELATIVE
            struct.pack_into("<Q", mem.view, where, LIBC_BASE + addend)
    mem.guard = ctypes.c_uint64(0x5151)
    struct.pack_into("<Q", mem.view, guard_slot, ctypes.addressof(mem.guard))
    return mem


def build(probe, out_dir, sources=(), trap_native=False, *, cxxflags=()):
    """Compile tests/replay/<probe> and the src/ files it tests (paths relative to src/) into one shared library,
    with the flags d1-native uses for them (no contraction of multiplies and adds).

    trap_native: an enhanced/ file calls the native platform (d1::native_*, device_lists.h and the like); each
    such function the probe does not define is made a trap (ud2), so a case that reaches one fails."""
    out_dir = pathlib.Path(out_dir)
    so = out_dir / (pathlib.Path(probe).stem + ".so")
    cxx = CXX or shutil.which("clang++") or "g++"
    flags = ["-std=c++20", OPTIMIZATION, "-ffp-contract=off", "-fPIC", "-Wall", "-Wextra", "-Werror",
             f"-I{ROOT / 'include'}", f"-I{ROOT / 'src'}", f"-I{ROOT / 'native' / 'src'}",
             f"-I{ROOT / 'native' / 'gfx'}"]
    # (paths are relative to src/; an enhanced/ override is named "../enhanced/...". native/src is on the
    # include path for the platform interfaces enhanced code reads, which the probe defines.)
    files = [ROOT / "tests" / "replay" / probe, *[ROOT / "src" / f for f in sources]]
    subprocess.run([cxx, *flags, *cxxflags, "-shared", *map(str, files), "-o", str(so)], check=True)
    if trap_native:
        undefined = subprocess.run(["nm", "-u", str(so)], check=True, capture_output=True, text=True).stdout.split()
        traps = sorted(n for n in undefined if n.startswith("_ZN2d1"))
        if traps:
            stub = out_dir / "native_traps.S"
            stub.write_text("".join(f".globl {n}\n.type {n},@function\n{n}:\n  ud2\n" for n in traps) +
                            ".section .note.GNU-stack,\"\",@progbits\n")
            subprocess.run([cxx, *flags, *cxxflags, "-shared", *map(str, files), str(stub), "-o", str(so)], check=True)
    return ctypes.CDLL(str(so))


def tempdir():
    return tempfile.TemporaryDirectory()
