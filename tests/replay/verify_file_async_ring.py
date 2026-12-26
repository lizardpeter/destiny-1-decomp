"""Block completion, sweep and pending fill against the pinned ring code.

Worker, request-list services, copy and read submission are recorded calls. Exercise
wrapped and full rings, retries, short reads, cancelled and coalesced requests, and
a waiting head followed by a buffer release (B0208). The test supplies no file data.
"""
import ctypes as C
import random
import struct
import sys

import replay

FUNCTIONS = [
    ("ps4-0133", "000815c0", "file_async_read_completed"),
    ("ps4-0133", "00081d20", "file_async_advance_slots"),
    ("ps4-0133", "00082140", "file_async_fill_slots"),
]


def entries(lib):
    return [
        (lib.recon_complete, None, C.c_uint16, C.c_void_p, C.c_int32),
        (lib.recon_advance, C.c_bool, C.c_void_p),
        (lib.recon_fill, C.c_bool, C.c_void_p),
    ]


CASES = 4096
NONE = 0xffff
QUEUE = 0x1a23920
DEVICE_POINTER = 0x1a1f1a0

# One arena with a device, an indexed request pool, destination lists and byte buffers.
REMOVED, POOL, LINKS, REQUESTS = 0x328, 0x340, 0x380, 0x400
DESTINATIONS, DATA, OUTPUT = 0xd00, 0x1100, 0x1500


def main(eboot):
    with replay.tempdir() as tmp, replay.map_image(eboot) as mem:
        lib = replay.build("file_async_ring_probe.cpp", tmp, ["evil/shared/engine/source/engine/io/file_async_ring.cpp"])
        calls = []
        for (_, va, name), (fn, result, *args) in zip(FUNCTIONS, entries(lib), strict=True):
            fn.argtypes, fn.restype = args, result
            calls.append((name, mem.function(int(va, 16), result, *args), fn))
        ptr, u32, u64, i32 = C.c_void_p, C.c_uint32, C.c_uint64, C.c_int32
        arena = C.create_string_buffer(0x1800)
        dev = C.addressof(arena)
        hooks, trace = [], []

        def snapshot():
            return arena.raw, bytes(mem[QUEUE:QUEUE + 0x20]), bytes(mem[DEVICE_POINTER:DEVICE_POINTER + 8])

        def hook(va, fn, result=None, *types):
            def record(*args):
                trace.append((va, args, snapshot()))
                return fn(*args)
            cb = C.CFUNCTYPE(result, *types)(record)
            hooks.append(cb)
            mem[va:va + 14] = b"\xff\x25\0\0\0\0" + struct.pack("<Q", C.cast(cb, ptr).value)

        def put(fmt, pos, *values):
            struct.pack_into("<" + fmt, arena, pos, *values)

        def get(fmt, pos):
            return struct.unpack_from("<" + fmt, arena, pos)

        def chain(pos, ids):
            put("HHI", pos, ids[0] if ids else NONE, ids[-1] if ids else NONE, len(ids))
            for prev, cur, nxt in zip([NONE] + ids, ids, ids[1:] + [NONE]):
                put("HH", LINKS + 4 * cur, nxt, prev)

        def move(queue, rid, source, dest):
            # As with 00077410, removal changes the moved node's next link.
            src, dst = source - dev, dest - dev
            _, tail, count = get("HHI", src)
            following, _ = get("HH", LINKS + 4 * rid)
            put("HHI", src, following, tail if following != NONE else NONE, count - 1)
            if following != NONE:
                put("H", LINKS + 4 * following + 2, NONE)
            head, tail, count = get("HHI", dst)
            put("HHI", dst, rid if head == NONE else head, rid, count + 1)
            if tail != NONE:
                put("H", LINKS + 4 * tail, rid)
            put("HH", LINKS + 4 * rid, NONE, tail)

        def remove(queue, rid, source):
            move(queue, rid, source, dev + REMOVED)

        def worker(slot):
            offset = slot - dev
            if not (work_mask & (1 << ((offset - 0x40) // 0xb0))):
                return False
            held, = get("Q", offset + 0x10)
            if held:
                put("Q", 8, held)
                put("Q", offset + 0x10, 0)
            put("I", offset + 0x88, 4)
            return True

        def submit(delay, file, dst, offset, size, priority, callback, context):
            return submission

        hook(0x7c280, lambda i: dev + REQUESTS + i * 0xc0, ptr, u64)
        hook(0x7bf30, move, None, ptr, u32, ptr, ptr)
        hook(0x7bf60, remove, None, ptr, u32, ptr)
        hook(0x7ffb0, lambda *args: None, None, u64, u32, C.c_bool, i32)
        hook(0x7d050, lambda *args: None, None, u64, ptr, u32)
        hook(0x81800, worker, C.c_bool, ptr)
        hook(0x82a70, lambda: None)
        hook(0x83d40, submit, u32, C.c_float, u32, u64, u32, u32, i32, u64, u64)
        hook(0x12aa7c0, C.memmove, ptr, ptr, ptr, u64)
        rng = random.Random(0x81d20)
        seen = set()
        callbacks = set()

        def prepare(case):
            arena.raw = rng.randbytes(C.sizeof(arena))
            put("QQQ", POOL, REQUESTS - POOL, LINKS - POOL - 8, 0xc0)
            chain(REMOVED, [])
            capacity = rng.randint(1, 4)
            head = rng.randrange(capacity)
            count = rng.randint(0, capacity)
            pause = rng.choice((0, 0, 1, 2, 0xffffffff))
            stall = case % 41 == 0
            if stall:
                capacity, head, count = 4, 3, 4
                put("QQQQ", 8, 0, 0, 0, 0)
            put("I", 0x28, pause)
            put("iii", 0x30, capacity, head, count)
            ids = list(range(11))
            rng.shuffle(ids)
            for i in range(4):
                active = i < capacity and (i - head) % capacity < count
                s = 0x40 + i * 0xb0
                put("Q", s, dev + DATA + i * 0x100)
                put("Q", s + 0x10, dev + 8 if not stall or i == 0 else 0)
                n = rng.randrange(3) if active else 0
                chain(s + 0x58, ids[:n])
                ids = ids[n:]
                state = rng.randint(1, 5)
                result = rng.choice((1, 1, 2, 2, 3, 4, -1))
                retries = rng.choice((0, 3, 4, 5, 255))
                if stall:
                    state, result = (3 if i in (0, 3) else 5), 2
                put("iiB", s + 0x88, state, result, retries)
                put("I", s + 0x6c, rng.choice((0, 1, 2047, 2048, 2049, 0xffffffff, rng.getrandbits(32))))
                put("I", s + 0x9c, rng.randint(0, 5))
                put("Q", s + 0xa8, dev + DESTINATIONS + i * 0x100)
                for j in range(5):
                    put("QII", DESTINATIONS + i * 0x100 + 16 * j,
                        dev + OUTPUT + j * 0x40, rng.randint(0, 64), rng.randrange(192))

            chain(0x300, ids[:rng.randint(0, len(ids))])
            for i in range(12):
                r = REQUESTS + i * 0xc0
                size = rng.choice((0, 1, 17, 63, 0xffffffff))
                done = rng.choice((0, size // 2, size, 0xffffffff))
                put("IIII", r + 8, rng.choice((1, 1, 1, 3)), rng.getrandbits(32), size, done)
                put("Q", r + 0x28, dev + OUTPUT + 0x40 * i)
                put("II", r + 0x34, rng.choice((0, 0, 0, 2048)), rng.choice((1, 2048, 2049, 0xffffffff)))
                put("I", r + 0x6c, rng.choice((0, 0, 0, 0, 1, 0x100)))

        for case in range(CASES):
            prepare(case)
            work_mask = 1 if case % 41 == 0 else rng.randrange(16)
            submission = rng.choice((0, 0xffff, rng.getrandbits(32)))
            before = arena.raw
            queue = bytearray(rng.randbytes(0x20))
            struct.pack_into("<Q", queue, 8, dev + POOL)
            result = rng.choice((2, 2, 2, 3, -1, 1))
            slot = dev + 0x40 + 0xb0 * (case % 4)

            def run(fn, argv):
                arena.raw = before
                mem[QUEUE:QUEUE + 0x20] = queue
                struct.pack_into("<Q", mem.view, DEVICE_POINTER, dev)
                trace.clear()
                value = fn(*argv)
                return value, snapshot(), tuple(trace)

            for index, ((name, original, recon), argv) in enumerate(zip(
                    calls, [(11, slot, result), (dev,), (dev,)], strict=True)):
                a, b = run(original, argv), run(recon, argv)
                assert a == b, (name, case, [t[:2] for t in a[2]], [t[:2] for t in b[2]])
                seen.update(t[0] for t in a[2])
                if index == 0:
                    callbacks.update(t[0] for t in a[2])
                if index == 1 and case % 41 == 0:
                    assert get("I", 0x40 + 3 * 0xb0 + 0x88) == (3,) and get("Q", 8)[0], (name, case)
        assert seen == {0x7c280, 0x7bf30, 0x7bf60, 0x7ffb0, 0x7d050, 0x81800, 0x82a70, 0x83d40, 0x12aa7c0}
        assert {0x83d40, 0x12aa7c0, 0x7ffb0} <= callbacks
        print(f"Async block ring: {len(calls)} entries x {CASES} cases identical", flush=True)


if __name__ == "__main__":
    main(sys.argv[1])
