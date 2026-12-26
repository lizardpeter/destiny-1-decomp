"""Scheduler dispatch, tag resolution and worker passes against mapped code.

The original list move and category lookup execute in place. Request processors, typed
priority passes and the slot loop are recorders. Recycling edits the finished list and
the free count so both reverse traversal and low-water termination are observable.
"""
import ctypes as C
import random
import struct
import sys

import replay

FUNCTIONS = [
    ("ps4-0133", "0007d070", "file_request_ready"),
    ("ps4-0133", "0007d370", "file_request_dispatch"),
    ("ps4-0133", "0007d580", "file_request_pump"),
    ("ps4-0133", "0007fec0", "file_request_category"),
    ("ps4-0133", "0007ffd0", "file_reset_closed_state"),
]


def entries(lib):
    return [
        (lib.recon_ready, C.c_bool, C.c_uint32),
        (lib.recon_dispatch, None, C.c_uint32),
        (lib.recon_pump, None),
        (lib.recon_category, C.c_uint32, C.c_void_p),
        (lib.recon_reset, None, C.c_void_p),
    ]


CASES = 4096
QUEUE = 0x1a23920
MANAGER = QUEUE + 0xf0
DEVICE = 0x1ac4be0
TAGS = 0x1a238a0
NONE = 0xffff
PROCESSORS = (0x7e710, 0x7e9b0, 0x7f3e0, 0x7ee40, 0x7eca0, 0x7f280, 0x7dff0, 0x7eb30)


def main(eboot):
    with replay.tempdir() as tmp, replay.map_image(eboot) as mem:
        lib = replay.build("file_request_dispatch_probe.cpp", tmp, ["evil/shared/engine/source/engine/io/file_request_dispatch.cpp"])
        calls = []
        for (_, va, name), (fn, result, *args) in zip(FUNCTIONS, entries(lib), strict=True):
            fn.argtypes, fn.restype = args, result
            calls.append((name, mem.function(int(va, 16), result, *args), fn))
        ptr, u32, i32, u64 = C.c_void_p, C.c_uint32, C.c_int32, C.c_uint64
        guard = u64(0x5151)
        struct.pack_into("<Q", mem.view, 0x1a1f100, C.addressof(guard))
        arena = C.create_string_buffer(0xc00)
        pool = C.addressof(arena)
        request, file, location = pool + 0x100, pool + 0xa00, pool + 0x900
        hooks, trace = [], []

        def snapshot():
            return (arena.raw, bytes(mem[QUEUE:QUEUE + 0x2c0]), bytes(mem[DEVICE:DEVICE + 0x350]),
                    bytes(mem[TAGS:TAGS + 8]))

        def hook(va, fn, result=None, *types):
            def record(*args):
                # The stack address differs. Record the lock id and the word carried to leave.
                logged = args
                if va == 0xf2e30:
                    logged = args[1:]
                elif va == 0xf2e70:
                    logged = (u64.from_address(args[0]).value,)
                trace.append((va, logged, snapshot()))
                return fn(*args)
            cb = C.CFUNCTYPE(result, *types)(record)
            hooks.append(cb)
            mem[va:va + 14] = b"\xff\x25\0\0\0\0" + struct.pack("<Q", C.cast(cb, ptr).value)

        def acquire(obj, key):
            u64.from_address(obj).value = (key << 32) | 0x5151

        def recycle(queue, rid, chain):
            head, tail, n = struct.unpack_from("<HHI", mem.view, QUEUE + 0x18)
            nxt, prev = struct.unpack_from("<HH", arena, 0x40 + 4 * rid)
            if prev == NONE:
                head = nxt
            else:
                struct.pack_into("<H", arena, 0x40 + 4 * prev, nxt)
            if nxt == NONE:
                tail = prev
            else:
                struct.pack_into("<H", arena, 0x42 + 4 * nxt, prev)
            struct.pack_into("<HHI", mem.view, QUEUE + 0x18, head, tail, n - 1)
            struct.pack_into("<HH", arena, 0x40 + 4 * rid, NONE, NONE)
            u32.from_address(pool + 0x28).value += 1

        def waiting(dev):
            nonlocal passes
            passes += 1
            return passes > retries

        hook(0xf2e30, acquire, None, ptr, u32)
        hook(0xf2e70, lambda obj: None, None, ptr)
        hook(0xb7bc0, lambda h: status, i32, i32)
        for va in PROCESSORS:
            hook(va, lambda rid: None, None, u32)
        hook(0x7c450, lambda: None)
        hook(0x7cf20, lambda p: p & 1, C.c_bool, i32)
        hook(0x81b80, lambda: mem.addr + DEVICE, ptr)
        hook(0x81cd0, lambda dev: False, C.c_bool, ptr)
        hook(0xb8ab0, lambda: None)
        hook(0x7bfd0, recycle, None, ptr, u64, ptr)
        hook(0x824a0, waiting, C.c_bool, ptr)

        rng = random.Random(0x7d070)
        seen = set()
        repeated = 0
        for case in range(CASES):
            state = bytearray(rng.randbytes(0x2c0))
            device = rng.randbytes(0x350)
            initial = bytearray(rng.randbytes(C.sizeof(arena)))
            struct.pack_into("<Q", state, 8, pool)
            struct.pack_into("<QQQ", initial, 0, 0x100, 0x38, 0xc0)
            struct.pack_into("<I", initial, 0x28, rng.choice((0, 20, 23, 24, 25, 26, 50)))
            struct.pack_into("<I", state, 0xf0 + 0x148, rng.choice((0, 1, 4)))

            # Two pools, single file in pool 0 and two location tags in pool 1.
            struct.pack_into("<Q", initial, 0x740, pool + 0x780)
            for rec, address, stride in ((0x780, file, 0x128), (0x7c0, location, 0x20)):
                struct.pack_into("<Q", initial, rec + 0x10, address)
                struct.pack_into("<II", initial, rec + 0x30, stride, 0)
            status = rng.choice((0, 1, 3, 3, 4))
            for pos in (0x900, 0x920):
                struct.pack_into("<ii", initial, pos, rng.choice((-1, 0, 3)), rng.randrange(7))
                struct.pack_into("<I", initial, pos + 0xc, rng.choice((0, 1, 2, 3, 4, 5, 0xffffffff)))
            struct.pack_into("<ii", initial, 0xa00, rng.choice((-1, 0x2000, 0x2001)), rng.randrange(8))
            struct.pack_into("<I", initial, 0xa10, rng.choice((0, 0, 1)))
            group, priority = rng.randrange(4), rng.randrange(6)
            kind = rng.choice((1, 2, 3, 4, 5, 5, 5, 6, 6, 9, 11, 0, 12, -1))
            handle = -1 if kind in (9, 11, 0) and case % 2 else 0
            struct.pack_into("<Iii", initial, 0x100, rng.randrange(4), rng.choice((-1, 0x2001)), handle)
            struct.pack_into("<iiii", initial, 0x154, priority, rng.choice((1, 1, 0)), kind, group)
            struct.pack_into("<I", initial, 0x168, rng.choice((0, 0, 0, 1)))
            struct.pack_into("<I", initial, 0x170, rng.choice((0, 0, 0, 1)))
            for pos in range(0x28, 0xe8, 8):
                struct.pack_into("<HHI", state, pos, NONE, NONE, 0)
            struct.pack_into("<HHI", state, 0x28 + group * 0x30 + 8 * priority, 0, 0, 1)
            struct.pack_into("<HH", initial, 0x40, NONE, NONE)
            active = 1 if case % 3 == 1 else NONE
            struct.pack_into("<HHI", state, 0x20, active, active, int(active != NONE))
            struct.pack_into("<HH", initial, 0x44, NONE, NONE)
            ids = list(range(2, rng.randrange(2, 9)))
            rng.shuffle(ids)
            struct.pack_into("<HHI", state, 0x18, ids[0] if ids else NONE, ids[-1] if ids else NONE, len(ids))
            for prev, rid, nxt in zip([NONE] + ids, ids, ids[1:] + [NONE]):
                struct.pack_into("<HH", initial, 0x40 + 4 * rid, nxt, prev)
                struct.pack_into("<I", initial, 0x158 + 0xc0 * rid, rng.choice((0, 1, 2)))
            retries = case % 4
            passes = 0

            def run(fn, args):
                nonlocal passes
                passes = 0
                arena.raw = bytes(initial)
                mem[QUEUE:QUEUE + 0x2c0] = state
                mem[DEVICE:DEVICE + 0x350] = device
                struct.pack_into("<Q", mem.view, TAGS, pool + 0x740)
                trace.clear()
                value = fn(*args)
                return value, snapshot(), tuple(trace)

            for idx, ((name, original, recon), args) in enumerate(zip(
                    calls, [(0,), (0,), (), (request,), (file,)], strict=True)):
                if idx == 2 and case % 5 == 0:
                    struct.pack_into("<I", state, 0x2c + group * 0x30 + 8 * priority,
                                     rng.choice((0, 0xffffffff)))
                a, b = run(original, args), run(recon, args)
                assert a == b, (name, case, a[0], b[0], [t[:2] for t in a[2]], [t[:2] for t in b[2]])
                seen.update(t[0] for t in a[2])
                repeated += int(idx == 2 and passes > 1)
        assert set(PROCESSORS) <= seen and repeated > 500
        print(f"Request dispatch: {len(calls)} entries x {CASES} identical, {repeated} repeated pumps", flush=True)


if __name__ == "__main__":
    main(sys.argv[1])
