"""Poll active transfers and finish direct reads, buffered reads and writes.

Invoke the mapped result and status helpers and original list operations. Stand-ins
record translated errors, completions and copies. All byte ranges are fixture-owned,
including cases where a short prefix makes the original copy too many bytes.
"""
import ctypes as C
import random
import struct
import sys

import replay

FUNCTIONS = [
    ("ps4-0133", "0007c450", "file_request_poll"),
    ("ps4-0133", "0007c600", "file_request_complete_direct"),
    ("ps4-0133", "0007c730", "file_request_complete_buffered"),
    ("ps4-0133", "0007ca10", "file_request_complete_write"),
]


def entries(lib):
    return [
        (lib.recon_poll, None),
        (lib.recon_direct, None, C.c_uint32, C.c_int32, C.c_uint32),
        (lib.recon_buffered, None, C.c_uint64, C.c_int32, C.c_int64),
        (lib.recon_write, None, C.c_uint32, C.c_int32, C.c_uint32),
    ]


CASES = 4096
QUEUE = 0x1a23920
TAGS = 0x1a238a0
NONE = 0xffff


def main(eboot):
    with replay.tempdir() as tmp, replay.map_image(eboot) as mem:
        lib = replay.build("file_request_completion_probe.cpp", tmp, ["evil/shared/engine/source/engine/io/file_request_completion.cpp"])
        calls = []
        for (_, va, name), (fn, result, *args) in zip(FUNCTIONS, entries(lib), strict=True):
            fn.argtypes, fn.restype = args, result
            calls.append((name, mem.function(int(va, 16), result, *args), fn))
        ptr, u32, u64 = C.c_void_p, C.c_uint32, C.c_uint64
        arena = C.create_string_buffer(0x1200)
        pool = C.addressof(arena)
        guard = u64(0x5151)
        struct.pack_into("<Q", mem.view, 0x1a1f100, C.addressof(guard))
        trace, hooks = [], []

        def snapshot():
            return arena.raw, bytes(mem[QUEUE:QUEUE + 0x2c0]), bytes(mem[TAGS:TAGS + 8])

        def hook(va, fn, result=None, *types):
            def record(*args):
                trace.append((va, args, snapshot()))
                return fn(*args)
            cb = C.CFUNCTYPE(result, *types)(record)
            hooks.append(cb)
            mem[va:va + 14] = b"\xff\x25\0\0\0\0" + struct.pack("<Q", C.cast(cb, ptr).value)

        hook(0x12aa7c0, C.memmove, ptr, ptr, ptr, u64)
        hook(0x80820, lambda status: status ^ 0x51, u32, u32)
        hook(0x7e090, lambda *args: None, None, u64, u32, u64, u32, u32, u32)
        rng = random.Random(0x7c450)
        seen = set()
        resumed = excess = 0
        for case in range(CASES):
            initial = bytearray(rng.randbytes(C.sizeof(arena)))
            state = bytearray(rng.randbytes(0x2c0))
            struct.pack_into("<Q", state, 8, pool)
            struct.pack_into("<QQQ", initial, 0, 0x100, 0x38, 0xc0)
            struct.pack_into("<QQQ", state, 0x210, 0x30, 0x88, 0x18)
            struct.pack_into("<HHI", state, 0x234, NONE, NONE, 0)
            for off in range(0x28, 0xe8, 8):
                struct.pack_into("<HHI", state, off, NONE, NONE, 0)
            ids = list(range(4))
            rng.shuffle(ids)
            for off in (0x20, 0x2b0):
                struct.pack_into("<HHI", state, off, ids[0], ids[-1], 4)
            for prev, cur, nxt in zip([NONE] + ids, ids, ids[1:] + [NONE]):
                struct.pack_into("<HH", initial, 0x40 + 4 * cur, nxt, prev)
                struct.pack_into("<HH", state, 0x2a0 + 4 * cur, nxt, prev)
            # File tag 0 and a linked location tag 0x2000 in a second pool.
            struct.pack_into("<Q", initial, 0x500, pool + 0x540)
            for rec, obj, stride in ((0x540, 0x600, 0x128), (0x580, 0x740, 0x20)):
                struct.pack_into("<Q", initial, rec + 0x10, pool + obj)
                struct.pack_into("<II", initial, rec + 0x30, stride, 0)
            struct.pack_into("<i", initial, 0x600, rng.choice((-1, 0x2000)))
            struct.pack_into("<I", initial, 0x74c, rng.randrange(8))
            for rid in range(4):
                r = 0x100 + 0xc0 * rid
                struct.pack_into("<I", initial, r, rng.choice((1, 2, 2, 3)))
                struct.pack_into("<I", initial, r + 8, 0)
                struct.pack_into("<IIIII", initial, r + 0xc, rng.randrange(64), rng.randrange(96),
                                 rng.randrange(32), rng.choice((0, 1, 25, 64, 0xffffffff)), rng.randrange(32))
                struct.pack_into("<I", initial, r + 0x20, rng.choice((0, 127, 256)))
                struct.pack_into("<QH", initial, r + 0x28, pool + 0xe00 + rid * 0x100, rid)
                struct.pack_into("<IIII", initial, r + 0x54, rng.randrange(6), rng.choice((0, 1, 1)),
                                 rng.choice((4, 5, 5, 6)), rng.randrange(4))
                struct.pack_into("<II", initial, r + 0x68, rng.choice((0, 0, 1)), rng.choice((0, 0, 1)))
                struct.pack_into("<I", initial, r + 0x94, rng.choice((0, 0, 0x80820010, 27)))
                struct.pack_into("<Q", state, 0x240 + 24 * rid, pool + 0x800 + 0x100 * rid)
            chosen = case % 4
            status = rng.choice((0, 0, 0, 0x80820010, 0x80020002, 7))
            count = rng.choice((-1, 0, 1, 16, 63, 96, 0xffffffff))
            common = (chosen, status, count)

            def run(fn, args):
                arena.raw = bytes(initial)
                mem[QUEUE:QUEUE + 0x2c0] = state
                struct.pack_into("<Q", mem.view, TAGS, pool + 0x500)
                trace.clear()
                result = fn(*args)
                return result, snapshot(), tuple(trace)

            for index, ((name, original, recon), args) in enumerate(zip(
                    calls, [(), common, common, common], strict=True)):
                a, b = run(original, args), run(recon, args)
                assert a == b, (name, case, [t[:2] for t in a[2]], [t[:2] for t in b[2]])
                seen.update(t[0] for t in a[2])
                if index == 2:
                    resumed += struct.unpack_from("<H", arena, 0x130 + 0xc0 * chosen)[0] == NONE
                    excess += any(va == 0x12aa7c0 and argv[2] > count for va, argv, _ in a[2])
        assert resumed > 50 and excess > 50 and len(seen) == 3
        print(f"Request completion: {len(calls)} entries x {CASES} identical, "
              f"{resumed} requeues, {excess} over-count copies", flush=True)


if __name__ == "__main__":
    main(sys.argv[1])
