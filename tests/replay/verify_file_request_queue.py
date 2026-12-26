"""Indexed request queue and completion wrappers.

The original pool initializer, reservation, allocation, move and release run on both sides.
Compare all queue bytes and links, including the links after the 750 initialization pushes.
"""
import ctypes as C
import random
import struct
import sys

import replay

FUNCTIONS = [
    ("ps4-0133", "0007ba40", "file_error_wrap"),
    ("ps4-0133", "0007bc20", "file_request_queue_init"),
    ("ps4-0133", "0007bda0", "file_request_queue_dispose"),
    ("ps4-0133", "0007beb0", "file_request_queue_at"),
    ("ps4-0133", "0007bed0", "file_request_chain_clear"),
    ("ps4-0133", "0007bf10", "file_request_chain_allocate"),
    ("ps4-0133", "0007bf30", "file_request_chain_move"),
    ("ps4-0133", "0007bf60", "file_request_chain_finish"),
    ("ps4-0133", "0007bfd0", "file_request_recycle"),
    ("ps4-0133", "0007c1c0", "file_request_group_count"),
    ("ps4-0133", "0007c1e0", "file_request_work_count"),
    ("ps4-0133", "0007c280", "file_request_at"),
    ("ps4-0133", "0007d050", "file_request_finish_cancelled"),
    ("ps4-0133", "0007d7a0", "file_request_resolve_file"),
    ("ps4-0133", "0007d7f0", "file_request_find"),
    ("ps4-0133", "0007ffb0", "file_request_finish_block"),
]


def entries(lib):
    return [
        (lib.recon_wrap, C.c_uint32, C.c_uint32),
        (lib.recon_init, None, C.c_void_p),
        (lib.recon_dispose, None, C.c_void_p),
        (lib.recon_at, C.c_void_p, C.c_void_p, C.c_uint64),
        (lib.recon_clear, None, C.c_void_p, C.c_void_p),
        (lib.recon_allocate, C.c_uint16, C.c_void_p, C.c_int32, C.c_void_p),
        (lib.recon_move, None, C.c_void_p, C.c_uint32, C.c_void_p, C.c_void_p),
        (lib.recon_finish, None, C.c_void_p, C.c_uint32, C.c_void_p),
        (lib.recon_recycle, None, C.c_void_p, C.c_uint64, C.c_void_p),
        (lib.recon_group_count, C.c_uint32, C.c_void_p, C.c_int32, C.c_int32),
        (lib.recon_work_count, C.c_uint32, C.c_void_p),
        (lib.recon_lookup, C.c_void_p, C.c_uint64),
        (lib.recon_cancel, None, C.c_uint64, C.c_void_p, C.c_uint32),
        (lib.recon_resolve, C.c_void_p, C.c_int32),
        (lib.recon_find, C.c_void_p, C.c_uint16),
        (lib.recon_finish_block, None, C.c_uint64, C.c_uint32, C.c_uint8, C.c_uint32),
    ]


CASES = 1024
NONE = 0xffff
GLOBAL = 0x1a23920
PENDING = 0x1ac4ee4
TAGS = 0x1a238a0


def main(eboot):
    with replay.tempdir() as tmp, replay.map_image(eboot) as mem:
        lib = replay.build("file_request_queue_probe.cpp", tmp, ["evil/shared/engine/source/engine/io/file_request_queue.cpp"])
        calls = []
        for (_, va, name), (fn, result, *args) in zip(FUNCTIONS, entries(lib), strict=True):
            fn.argtypes, fn.restype = args, result
            calls.append((name, mem.function(int(va, 16), result, *args), fn))
        ptr, u16, u32, u64 = C.c_void_p, C.c_uint16, C.c_uint32, C.c_uint64
        arena = C.create_string_buffer(0x2000)
        q = C.addressof(arena)
        storage = C.create_string_buffer(0x4e0a0)
        full = C.addressof(storage)
        src, dst = q + 0x100, q + 0x108
        hooks, trace = [], []

        def snapshot():
            return (arena.raw, bytes(mem[GLOBAL:GLOBAL + 0xe8]), bytes(mem[PENDING:PENDING + 4]),
                    bytes(mem[TAGS:TAGS + 8]), storage.raw if lifetime else None)

        def hook(va, fn, result=None, *types):
            def record(*args):
                trace.append((va, args, snapshot()))
                return fn(*args)
            cb = C.CFUNCTYPE(result, *types)(record)
            hooks.append(cb)
            mem[va:va + 14] = b"\xff\x25\0\0\0\0" + struct.pack("<Q", C.cast(cb, ptr).value)

        def allocate(parent, mode, size, kind, label, out):
            u16.from_address(out).value = allocation
            return full if allocation != NONE else None

        hook(0xaf600, allocate, ptr, u16, u32, u64, u32, ptr, ptr)
        hook(0xaf8f0, lambda tag: None, None, u16)
        hook(0x7e090, lambda *args: None, None, u64, u32, u64, u32, u32, u32)
        rng = random.Random(0x7bc20)
        full_image = rng.randbytes(C.sizeof(storage))

        def put(fmt, pos, *values):
            struct.pack_into("<" + fmt, arena, pos, *values)

        def chain(pos, nodes):
            put("HHI", pos, nodes[0] if nodes else NONE, nodes[-1] if nodes else NONE, len(nodes))
            for prev, cur, nxt in zip([NONE] + nodes, nodes, nodes[1:] + [NONE]):
                put("HH", 0x240 + 4 * cur, nxt, prev)

        for case in range(CASES):
            arena.raw = rng.randbytes(C.sizeof(arena))
            arena[0] = rng.choice((0, 1, 255))
            put("H", 2, rng.choice((NONE, rng.randrange(65535))))
            put("Q", 8, q + 0x200)
            # Local and global queues deliberately use different strides and base pointers.
            stride = rng.choice((0xb8, 0xc0, 0xc8))
            put("QQQHH", 0x200, 0x80, 0x38, stride, 12, 0)
            put("QQQHH", 0xd00, 0x50, 0x28, 0xd0, 12, 0)
            ids = list(range(12))
            rng.shuffle(ids)
            rid = rng.choice(ids[:4])
            chain(0x100, ids[:4])
            chain(0x108, ids[4:6])
            chain(0x10, ids[6:8])
            chain(0x18, ids[8:10])
            chain(0x224, ids[10:] if case % 3 else [])
            put("I", 0x280 + rid * stride + 0x5c, rng.choice((4, 5, 6, 7, 0xffffffff)))
            allocation = rng.choice((NONE, 0, rng.randrange(65535)))
            kind, status = rng.getrandbits(32), rng.getrandbits(32)
            code = rng.choice((0, 1, 0xff, rng.randrange(256)))
            pool, element = rng.randrange(8), rng.randrange(8)
            handle = (pool << 13) | element | rng.choice((0, 1 << 23, 0x80000000, 0xf8000000))
            if case % 5 == 0:
                handle = -1
            put("Q", 0x1800, q + 0x1840)
            put("Q", 0x1840 + 0x40 * pool + 0x10, q + 0x1b00)
            put("II", 0x1840 + 0x40 * pool + 0x30, 32, rng.choice((0, 0xff, 0xffffffff)))
            put("Q", 0x1b08 + 32 * element, rng.choice((0, 8, rng.getrandbits(64))))

            local_image = arena.raw
            big_image = bytearray(local_image)
            struct.pack_into("<Q", big_image, 8, full)
            global_image = bytearray(rng.randbytes(0xe8))
            struct.pack_into("<Q", global_image, 8, q + 0xd00)
            pending = rng.randbytes(4)
            selected = rng.choice((rid, NONE))
            wide = rng.choice((rid, NONE, rng.getrandbits(64)))
            args = [(status,), (q,), (q,), (q, wide), (q, src), (q, kind, src),
                    (q, selected, src, dst), (q, selected, src), (q, rid, src),
                    (q, rng.randrange(4), rng.randrange(6)), (q,), (wide,),
                    (wide, q + 0x280 + rid * stride, kind), (handle,), (selected,), (wide, kind, code, status)]

            def run(fn, argv):
                if lifetime:
                    storage.raw = full_image
                    arena.raw = bytes(big_image)
                else:
                    arena.raw = local_image
                mem[GLOBAL:GLOBAL + 0xe8] = global_image
                mem[PENDING:PENDING + 4] = pending
                struct.pack_into("<Q", mem.view, TAGS, q + 0x1800)
                trace.clear()
                value = fn(*argv)
                return value, snapshot(), tuple(trace)

            for index, ((name, original, recon), argv) in enumerate(zip(calls, args, strict=True)):
                lifetime = index in (1, 2)
                a, b = run(original, argv), run(recon, argv)
                assert a == b, (name, case, a[0], b[0], [t[:2] for t in a[2]], [t[:2] for t in b[2]])
        print(f"File request queue: {len(calls)} entries x {CASES} cases identical", flush=True)


if __name__ == "__main__":
    main(sys.argv[1])
