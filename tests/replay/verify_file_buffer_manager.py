"""Simple buffers and priority scheduling, including actual 00076d30 and 00077410.

The clock, list owners and request processors are deterministic stand-ins. Processing
removes nodes in place, so a missed saved link changes both the trace and the outcome.
"""
import ctypes as C
import random
import struct
import sys

import replay

FUNCTIONS = [
    ("ps4-0133", "0007c2a0", "file_read_buffers_init"),
    ("ps4-0133", "0007cb10", "file_request_services_init"),
    ("ps4-0133", "0007cbf0", "file_read_buffers_invalidate"),
    ("ps4-0133", "0007cd00", "file_request_services_dispose"),
    ("ps4-0133", "0007ce00", "file_request_age"),
    ("ps4-0133", "0007cf20", "file_request_service_priority"),
]


def entries(lib):
    return [
        (lib.recon_init, None, C.c_void_p, C.c_uint16),
        (lib.recon_start, None),
        (lib.recon_invalidate, None, C.c_void_p, C.c_int32),
        (lib.recon_dispose, None),
        (lib.recon_age, None, C.c_uint32),
        (lib.recon_service, C.c_bool, C.c_int32),
    ]


CASES = 2048
QUEUE = 0x1a23920
MANAGER = QUEUE + 0xf0
SELECTED = 0x1a1f180
NONE = 0xffff


def main(eboot):
    with replay.tempdir() as tmp, replay.map_image(eboot) as mem:
        lib = replay.build("file_buffer_manager_probe.cpp", tmp, ["evil/shared/engine/source/engine/io/file_buffer_manager.cpp"])
        calls = []
        for (_, va, name), (fn, result, *args) in zip(FUNCTIONS, entries(lib), strict=True):
            fn.argtypes, fn.restype = args, result
            calls.append((name, mem.function(int(va, 16), result, *args), fn))
        ptr, u16, u32, i32, u64 = C.c_void_p, C.c_uint16, C.c_uint32, C.c_int32, C.c_uint64
        arena = C.create_string_buffer(0xb00)
        local = C.addressof(arena)
        pool = local + 0x200
        data = C.create_string_buffer(0x42000)
        hooks, trace = [], []

        def snapshot():
            return arena.raw, bytes(mem[QUEUE:QUEUE + 0x2c0]), bytes(mem[SELECTED:SELECTED + 8])

        def hook(va, fn, result=None, *types):
            def record(*args):
                trace.append((va, args, snapshot()))
                return fn(*args)
            cb = C.CFUNCTYPE(result, *types)(record)
            hooks.append(cb)
            mem[va:va + 14] = b"\xff\x25\0\0\0\0" + struct.pack("<Q", C.cast(cb, ptr).value)

        def allocate(parent, mode, size, kind, name, out):
            u16.from_address(out).value = allocation
            return start

        def remove(rid):
            group, = struct.unpack_from("<I", arena, 0x280 + rid * 0x100 + 0x60)
            pos = QUEUE + 0x28 + group * 0x30 + priority * 8
            head, tail, count = struct.unpack_from("<HHI", mem.view, pos)
            nxt, prev = struct.unpack_from("<HH", arena, 0x240 + rid * 4)
            if prev == NONE:
                head = nxt
            else:
                struct.pack_into("<H", arena, 0x240 + 4 * prev, nxt)
            if nxt == NONE:
                tail = prev
            else:
                struct.pack_into("<H", arena, 0x242 + 4 * nxt, prev)
            struct.pack_into("<HHI", mem.view, pos, head, tail, count - 1)
            struct.pack_into("<HH", arena, 0x240 + rid * 4, NONE, NONE)

        def dispatch(rid):
            remove(rid)
            group, = struct.unpack_from("<I", arena, 0x2e0 + rid * 0x100)
            active = u16.from_address(mem.addr + MANAGER + 0x112 + 2 * group)
            active.value += 1

        hook(0xaf600, allocate, ptr, u16, u32, u64, u32, ptr, ptr)
        hook(0xaf8f0, lambda tag: None, None, u16)
        hook(0x1df0, lambda: 0, i32)
        hook(0x70530, lambda *args: None, None, ptr, ptr, u32, u64, u64, u32, i32, u16, i32, u32, u32)
        for va in (0x7bc20, 0x7bda0, 0x6e0d0, 0x6fd50):
            hook(va, lambda obj: None, None, ptr)
        hook(0x68e80, lambda: now, u64)
        hook(0x68ea0, lambda: frequency, C.c_int64)
        hook(0x7e090, lambda rid, *args: remove(rid), None, u64, u32, u64, u32, u32, u32)
        hook(0x7d070, lambda rid: bool(ready & (1 << rid)), C.c_bool, u32)
        hook(0x7d370, dispatch, None, u32)
        rng = random.Random(0x7c2a0)
        promoted = 0
        seen = set()
        for case in range(CASES):
            state = bytearray(rng.randbytes(0x2c0))
            local_image = bytearray(rng.randbytes(C.sizeof(arena)))
            limit = rng.choice((0, 1, 10, 0xffff))
            allocation = rng.randrange(65535)
            start = ((C.addressof(data) + 0x7ff) & -0x800) + rng.choice((0, 1, 0x7ff, rng.randrange(2048)))
            handle = rng.getrandbits(32)
            ready = rng.randrange(256)
            priority = case % 6
            now = rng.getrandbits(64)
            frequency = rng.choice((0, 1, 100, 1000, 1000, 1 << 30))
            struct.pack_into("<Q", state, 8, pool)
            struct.pack_into("<HH", state, 0xf0, rng.choice((NONE, 3)), rng.choice((NONE, 5)))
            struct.pack_into("<H", state, 0x200, limit)
            struct.pack_into("<QQQ", state, 0x210, 0x30, 0x88, 0x18)
            struct.pack_into("<QQQ", local_image, 0x120, 0x30, 0x88, 0x18)
            struct.pack_into("<QQQ", local_image, 0x200, 0x80, 0x38, 0x100)
            active_ids = []
            for group in range(4):
                struct.pack_into("<H", state, 0x202 + 2 * group, rng.choice((0, limit, 1, 11)))
                struct.pack_into("<I", local_image, 0x15c + 24 * group, rng.choice((handle, handle, 7)))
                for p in range(6):
                    struct.pack_into("<HHI", state, 0x28 + group * 0x30 + 8 * p, NONE, NONE, 0)
                n = rng.randint(1 if group == 0 else 0, 2)
                first = 2 * group
                struct.pack_into("<HHI", state, 0x28 + group * 0x30 + 8 * priority,
                                 first if n else NONE, first + n - 1 if n else NONE, n)
                for rid in range(first, first + n):
                    active_ids.append(rid)
                    struct.pack_into("<HH", local_image, 0x240 + 4 * rid,
                                     rid + 1 if rid + 1 < first + n else NONE, NONE if rid == first else rid - 1)
                    r = 0x280 + 0x100 * rid
                    struct.pack_into("<II", local_image, r + 0x54, priority, rng.choice((0, 1, 1, 1)))
                    struct.pack_into("<I", local_image, r + 0x60, group)
                    struct.pack_into("<III", local_image, r + 0x68, rng.choice((0, 0, 0, 1)),
                                     rng.choice((0, 0, 0, 1)), rng.choice((0, 0, 0, 1)))
                    elapsed = rng.choice((-1, 0, 1, frequency, frequency - 1, frequency + 1, 2**63 - 1))
                    delay = rng.choice((0.0, -1.0, 0.125, 1.0, 1.0, 1.0, float("inf"), float("nan")))
                    struct.pack_into("<Qf", local_image, r + 0x98, (now - elapsed) % (1 << 64), delay)
            selected = rng.choice(active_ids)
            args = [(local, limit), (), (local, handle), (), (selected,), (priority,)]

            def run(fn, argv):
                arena.raw = bytes(local_image)
                mem[QUEUE:QUEUE + 0x2c0] = state
                struct.pack_into("<Q", mem.view, SELECTED, mem.addr + QUEUE)
                trace.clear()
                result = fn(*argv)
                return result, snapshot(), tuple(trace)

            for index, ((name, original, recon), argv) in enumerate(zip(calls, args, strict=True)):
                a, b = run(original, argv), run(recon, argv)
                assert a == b, (name, case, a[0], b[0], [t[:2] for t in a[2]], [t[:2] for t in b[2]])
                if index == 4:
                    promoted += struct.unpack_from("<I", arena, 0x2d4 + selected * 0x100)[0] != priority
                seen.update(t[0] for t in a[2])
        assert promoted > 50 and {0x7e090, 0x7d070, 0x7d370} <= seen
        print(f"File buffer manager: {len(calls)} entries x {CASES} identical, {promoted} promotions", flush=True)


if __name__ == "__main__":
    main(sys.argv[1])
