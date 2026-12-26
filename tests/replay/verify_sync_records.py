"""Check record bytes and callback traces with simulated platform objects."""
import ctypes as C
import random
import struct
import sys

from memory_calls import P, U8, U32, U64, run

I = C.c_int32
SPECS = [
    ("000f7060", "sync_wait_init", None, P, U32, U32),
    ("000f2bc0", "sync_mutex_init", None, P, U32, U32, P),
    ("000f2c50", "sync_mutex_destroy", I, P),
    ("000f2c60", "sync_mutex_lock", None, U32, I),
    ("000f2d10", "sync_mutex_try_lock", U8, U32),
    ("000f2dc0", "sync_mutex_unlock", None, U32, I),
    ("000f2e30", "sync_scope_enter", None, P, U32),
    ("000f2e70", "sync_scope_leave", None, P),
    ("000f4a90", "sync_type2_init", None, P, U32, U32, P),
    ("000f4b30", "sync_type2_reset", None, P),
    ("000f4ce0", "sync_semaphore_init", None, P, U32, U32, P),
    ("000f4e20", "sync_semaphore_destroy", U8, P),
    ("000f4e40", "sync_semaphore_signal", U32, U32, P),
    ("000f4ee0", "sync_semaphore_wait", None, U32),
    ("000f4f80", "sync_semaphore_wait_ms", U8, U32, I),
    ("000f5030", "sync_semaphore_maximum", I, U32),
    ("000f5730", "sync_event_init", None, P, U32, P),
    ("000f57b0", "sync_event_destroy", None, P),
    ("000f57e0", "sync_event_wait", None, U32),
    ("000f5850", "sync_event_wait_ms", U8, U32, I),
    ("000f58d0", "sync_event_set", None, U32),
    ("000f5900", "sync_event_reset", None, U32),
    ("000f71f0", "sync_lock_dependencies", None, P),
    ("000f72b0", "sync_unlock_dependencies", None, P),
]
FUNCTIONS = [("ps4-0133", va, name) for va, name, *_ in SPECS]


def compare(t):
    buf = C.create_string_buffer(512)
    base = C.addressof(buf)
    obj, spec, scope = base + 16, base + 224, base + 288
    rng = random.Random(0xf2bc0)
    t.watch(base, len(buf))
    guard = U64(0x123456789)
    P.from_address(t.mem.addr + 0x1a1f100).value = C.addressof(guard)

    def inspect(*args):
        t.log.append(("record", C.string_at(obj, 168)))
        return ok

    def signal(handle, out):
        t.log.append(("signal", handle, U32.from_address(out).value))
        if trial & 4:
            U32.from_address(out).value = value
        return ok

    def query(queue, key, capacity, flags, out):
        t.log.append(("query", queue, key, capacity, flags))
        if capacity != 8:
            raise AssertionError(capacity)
        for i, handle in enumerate(deps):
            U32.from_address(out + 4 * i).value = handle
        return len(deps)

    def finish(trace):
        # The stack address differs between implementations.
        t.log.append(("finish", C.string_at(trace + 8, 8), C.string_at(obj, 32)))

    t.stub(0xf7070, None, [P], finish, record=False)
    t.stub(0xf6b40, P, [], lambda: base + 384)
    t.stub(0xf3e90, I, [P, U32, U32, U32, P], query, record=False)
    t.stub(0xed7d0, None, [U32, I])
    for va in (0xf6f90, 0xf6fc0, 0xf6ff0):
        t.stub(va, P, [U32], lambda _: obj)
    for va in (0xf7020, 0xf7040):
        t.stub(va, P, [U32], lambda _: spec)
    t.stub(0xf6ac0, I, [], lambda: thread)
    t.stub(0xf3030, None, [P, U32], lambda out, mode: setattr(U64.from_address(out), "value", value))
    for va in (0xf30a0, 0xf30b0, 0xf30d0):
        t.stub(va, I, [P], lambda arg: inspect(arg) - 1)
    t.stub(0xf30c0, U8, [P], inspect)
    t.stub(0xf51c0, U64, [I, I], lambda *_: value)
    t.stub(0xf5210, U8, [U64], inspect)
    t.stub(0xf5220, U8, [U64, P], signal, record=False)
    t.stub(0xf5240, U8, [U64], inspect)
    t.stub(0xf5280, U8, [U64, I], inspect)
    t.stub(0xf5a80, U64, [U8, U8], lambda *_: value)
    for va in (0xf5ad0, 0xf5b00, 0xf5be0, 0xf5c00):
        t.stub(va, None, [U64], inspect)
    t.stub(0xf5b60, U8, [U64, I], inspect)

    for trial in range(512):
        buf.raw = rng.randbytes(len(buf))
        thread = rng.randrange(32)
        h, value = rng.getrandbits(32), rng.getrandbits(64)
        tag = 0xffffffff if trial % 5 == 0 else rng.getrandbits(32)
        deps = [(rng.randint(1, 3) << 24) | rng.randrange(32) for _ in range(trial % 9)]
        ok = trial & 1
        nested = trial % 3
        ms = rng.choice((0, -1, 1, 0x7fffffff, rng.randrange(10000)))
        struct.pack_into("<I", buf, 24, tag)
        struct.pack_into("<I", buf, 36, rng.choice((0, 1, 2, 0xffffffff)))
        buf[48] = (trial >> 1) & 1
        struct.pack_into("<I", buf, 56 + 4 * thread, rng.choice((0, 1, 3, 0xffffffff, 0x80000000)))
        for off in (8, 9, 13, 16):
            buf[224 + off] = rng.choice((0, 1))
        buf[292] = trial & 1
        before = bytes(buf)
        args = [(scope, h, tag), (obj, h, tag, spec), (obj,), (h, nested), (h,), (h, nested),
                (scope, tag), (scope,), (obj, h, tag, spec), (obj,), (obj, h, tag, spec),
                (obj,), (h, scope if trial % 3 else None), (h,), (h, ms), (h,), (obj, h, spec),
                (obj,), (h,), (h, ms), (h,), (h,), (obj,), (obj,)]
        for (_, name, *_), arguments in zip(SPECS, args, strict=True):
            C.memmove(buf, before, len(buf))
            t.check(name, *arguments)


def main(eboot):
    run(eboot, "../core/sync_records.cpp", SPECS, compare)


if __name__ == "__main__":
    main(sys.argv[1])
