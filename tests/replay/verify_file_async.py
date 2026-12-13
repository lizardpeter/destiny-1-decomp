"""engine/io/file_async.cpp (00081cd0, the file async device's service loop) against the original (native replay,
replay.py).

The slot sweep (00081d20) and fill (00082140) are hooked to recorders that model what they do to the device
(file_async_probe.cpp). Each case sets up a device in probe memory: enabled or not, a ring of four slots with a
random head, count and slot states, a pending count, the two compressed read buffers free or held by slots, and
a paused sweep now and then. Both sides must make the same calls in the same order, return the same low byte
and leave the device the same.
"""
import ctypes as C
import random
import struct
import sys

import replay

FUNCTIONS = [("ps4-0133", "00081cd0", "file_async_service_slots")]
HOOKS = [0x081d20, 0x082140]
CASES = 5000


def hook(mem, va, target):
    mem[va:va + 12] = b"\x48\xb8" + struct.pack("<Q", target) + b"\xff\xe0"


def load(lib):
    for name in ("probe_hook", "probe_dev", "probe_dev_size", "probe_buffer"):
        getattr(lib, name).restype = C.c_uint64
    lib.probe_hook.argtypes = lib.probe_buffer.argtypes = [C.c_int]
    lib.probe_case.argtypes = [C.c_uint64, C.c_int]
    lib.probe_log.restype = C.c_uint32
    for name in ("recon", "recon_enhanced"):
        if hasattr(lib, name):
            getattr(lib, name).restype = C.c_uint8
            getattr(lib, name).argtypes = [C.c_uint64]


def device(lib, rng):
    """A device image (bytes) and whether the sweep is paused."""
    size = lib.probe_dev_size()
    b = bytearray(rng.getrandbits(8) for _ in range(size))  # (unknown fields: anything)
    head, count = rng.randrange(4), rng.randrange(5)
    struct.pack_into("<iii", b, 0x30, 4, head, count)
    struct.pack_into("<i", b, 0x304, rng.choice((0, 0, 1, 2, 5, 20)))
    b[0x320] = rng.choice((0, 1, 1, 1, 1, 7))
    buffers = [lib.probe_buffer(0), lib.probe_buffer(1)]
    free = list(buffers)
    for i in range(4):
        s = 0x40 + i * 0xb0
        in_use = (i - head) % 4 < count
        state = rng.choice((2, 3, 3, 5)) if in_use else 0
        buf = 0
        if state == 3 and free and rng.random() < 0.5:
            buf = free.pop()
        struct.pack_into("<Q", b, s + 0x10, buf)
        struct.pack_into("<i", b, s + 0x88, state)
    pool = free + [0] * (4 - len(free))
    rng.shuffle(pool)
    struct.pack_into("<QQQQ", b, 0x08, *pool)
    return bytes(b), rng.random() < 0.1


def run(lib, side, dev_bytes, seed, paused, out):
    dev = lib.probe_dev()
    C.memmove(dev, dev_bytes, len(dev_bytes))
    lib.probe_case(seed, paused)
    r = side(dev)
    n = lib.probe_log(out)
    return r & 0xff, list(out[:n]), C.string_at(dev, len(dev_bytes))


def main(eboot):
    with replay.tempdir() as tmp:
        lib = replay.build("file_async_probe.cpp", tmp, ["evil/shared/engine/source/engine/io/file_async.cpp"])
        load(lib)
        with replay.map_image(eboot) as mem:
            orig = C.CFUNCTYPE(C.c_uint8, C.c_uint64)(mem.addr + 0x081cd0)
            for i, va in enumerate(HOOKS):
                hook(mem, va, lib.probe_hook(i))
            out = (C.c_uint64 * (1 << 14))()
            rng = random.Random(81)
            sweeps = 0
            for case in range(CASES):
                dev, paused = device(lib, rng)
                seed = rng.getrandbits(64)
                a = run(lib, orig, dev, seed, paused, out)
                b = run(lib, lib.recon, dev, seed, paused, out)
                assert a == b, (case, a[0], b[0], len(a[1]), len(b[1]), a[1][:12], b[1][:12])
                sweeps += a[1][::3].count(1)
            print(f"file_async_service_slots: {CASES} cases identical ({sweeps} sweeps)", flush=True)


if __name__ == "__main__":
    main(sys.argv[1])
