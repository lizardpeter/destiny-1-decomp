"""Compare both initialisers, publication, reservations and the frame history.

Single-threaded replay. Force a stale sample on entry to the publication CAS and
advance the read position inside the clock stub for reproducible wait/retry paths.
"""
import ctypes as C
import random
import struct

from memory_calls import P, U8, U32, U64, run

SPECS = [
    ("00075870", "fragment_ring_init", None, P, U64, U32, U32, P),
    ("00075940", "fragment_ring_init_ex", None, P, U32, U64, U32, U32, P),
    ("00075a10", "fragment_ring_clear", None, P),
    ("00075a40", "fragment_ring_publish", None, P, P),
    ("00075b90", "fragment_ring_advance", None, P),
    ("00075cd0", "fragment_ring_begin", None, P),
    ("00075d90", "fragment_ring_end", None, P),
    ("00075dd0", "fragment_ring_reserve", U8, P, U64, P, P, P),
    ("00076040", "fragment_ring_alloc", P, P, P, U64, U32, U32, U32, P),
    ("000760e0", "fragment_ring_report", U32, P, P),
]
FUNCTIONS = [("ps4-0133", va, name) for va, name, *_ in SPECS]


def compare(t):
    rng = random.Random(0x75870)
    buf = C.create_string_buffer(0x2000)
    base = C.addressof(buf)
    ring, sample, offset, gen, out = (base + i for i in (16, 0x2b0, 0x2c0, 0x2c8, 0x2e0))
    t.watch(base, len(buf))
    guard = U64(rng.getrandbits(64))
    struct.pack_into("<Q", t.mem.view, 0x1a1f100, C.addressof(guard))
    struct.pack_into("<Q", t.mem.view, 0x15b6068, rng.getrandbits(64))

    def clear(ptr, fill, n):
        if not base <= ptr <= base + len(buf) - n:
            raise AssertionError(("clear", ptr, n))
        return C.memset(ptr, fill, n)

    def clock():
        ticks = sum(va == 0x68e80 for va, _ in t.log)
        if ticks == 4:
            U64.from_address(ring).value = (64 << 33) | 48
        if ticks > 8:
            raise AssertionError("unexpected wait")
        return ticks

    report = C.CFUNCTYPE(None, U32, P, P, U32, U32, U32, U32, U32)(
        lambda *args: t.log.append(("report", args)))
    struct.pack_into("<Q", t.mem.view, 0x1a231f0, C.cast(report, P).value)
    t.stub(0x12aa980, P, [P, U32, U64], clear)
    t.stub(0xb48f0, P, [U64, U32], lambda *_: frames)
    t.stub(0xf7c30, U64, [], lambda: 0xfedcba9876543210)
    t.stub(0x68e80, U64, [], clock)
    t.stub(0x68ea0, U64, [], lambda: 48)

    for i in range(512):
        C.memmove(base, rng.randbytes(len(buf)), len(buf))
        frames = ((base + 0x400 + 127) & ~127) + (i % 8) * 16
        count = 1 + (i // 8) % 8
        size = rng.choice([1, 127, 128, 129, 345, 512])
        args = (size, count, rng.getrandbits(32), base + 0x380)
        t.check("fragment_ring_init", ring, *args)
        t.check("fragment_ring_clear", ring)
        t.check("fragment_ring_init_ex", ring, rng.getrandbits(32), *args)
        capacity = U32.from_address(ring + 0x18).value
        current = rng.randrange(count)
        U32.from_address(ring + 0x30).value = current
        U32.from_address(ring + 0x34).value = 2
        C.memmove(frames, rng.randbytes(count * 48), count * 48)
        cursor = U64.from_address(ring)
        # Exact fit, wrap, refusal, and failure to advance by zero.
        pos = rng.choice([0, 1, capacity - 16, capacity - 1, capacity + 32])
        high = rng.choice([0, 32, capacity, 0x7fffffff])
        cursor.value = (high << 33) | ((i % 4) << 31) | pos
        for j in range(2):
            struct.pack_into("<III", buf, 16 + 0x38 + j * 12,
                             rng.choice([0, 35, 65535, 65536]), rng.getrandbits(32), rng.getrandbits(32))
        t.check("fragment_ring_begin", ring)
        n = rng.choice([0, 1, 15, 16, 17, capacity, capacity + 5, 0xffffffff, 0x100000010])
        t.check("fragment_ring_reserve", ring, n, ring + 16, offset, gen if i % 5 else None)
        t.check("fragment_ring_alloc", out, ring, n, 0xffff, 0, 0, gen if i % 3 else None)
        t.check("fragment_ring_report", ring, out)
        low = rng.choice([0, 6 * capacity, 6 * capacity + 1, 0x7fffffff])
        cursor.value = (rng.getrandbits(33) << 31) | low
        U64.from_address(sample).value = cursor.value if i % 2 else rng.getrandbits(64)
        t.check("fragment_ring_publish", ring, sample)

        if i % 3:
            C.memmove(ring + 0x5c, rng.randbytes(512), 512)
        else:
            C.memset(frames, 0, count * 48)
            cursor.value = 0
        U32.from_address(ring + 0x260).value = rng.getrandbits(32)
        U32.from_address(ring + 0x280).value = rng.choice([0, 127, 128, 0xffffffff])
        t.check("fragment_ring_advance", ring)
        t.check("fragment_ring_end", ring)
        t.check("fragment_ring_report", ring, out)

    # The range [48,64) exactly fills the tail. B0319 charges another 16.
    for policy in (0, 1, 2):
        t.check("fragment_ring_init", ring, 128, 1, 3, base + 0x380)
        U32.from_address(ring + 0x18).value = 64
        U32.from_address(ring + 0x34).value = policy
        cursor.value = 48
        ok = t.check("fragment_ring_reserve", ring, 16, ring + 16, offset, gen)
        assert ok == (policy != 2)
        assert U32.from_address(offset).value == (64 if ok else 0)
        assert any(va == "report" for va, _ in t.log) == (policy == 0)


def main(eboot):
    run(eboot, "fragment_ring.cpp", SPECS, compare)
