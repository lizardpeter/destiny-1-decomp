"""Async device lifetime and active-ring tests. Worker jobs and allocations are stand-ins.

The actual slot initializer and other in-group entries run at their mapped addresses.
Compare every device, request and descriptor byte at each call boundary and on return.
"""
import ctypes as C
import random
import struct
import sys

import replay

FUNCTIONS = [
    ("ps4-0133", "00081140", "file_async_device_init"),
    ("ps4-0133", "00081160", "file_async_device_create"),
    ("ps4-0133", "000812f0", "file_async_device_dispose"),
    ("ps4-0133", "00081300", "file_async_device_destroy"),
    ("ps4-0133", "000813e0", "file_async_slot_init"),
    ("ps4-0133", "00081b80", "file_async_device"),
    ("ps4-0133", "00081ba0", "file_async_reads_complete"),
    ("ps4-0133", "00081c90", "file_async_reserve_request"),
    ("ps4-0133", "000824a0", "file_async_has_decompression"),
    ("ps4-0133", "00082520", "file_async_pause_reads"),
    ("ps4-0133", "00082530", "file_async_resume_reads"),
    ("ps4-0133", "00082540", "file_async_reads_pending"),
]


def entries(lib):
    return [
        (lib.recon_init, None),
        (lib.recon_create, None, C.c_void_p),
        (lib.recon_dispose, None),
        (lib.recon_destroy, None, C.c_void_p),
        (lib.recon_slot, None, C.c_void_p, C.c_void_p),
        (lib.recon_device, C.c_void_p),
        (lib.recon_complete, C.c_bool, C.c_void_p),
        (lib.recon_reserve, C.c_uint16, C.c_void_p),
        (lib.recon_has_decompression, C.c_bool, C.c_void_p),
        (lib.recon_pause, None),
        (lib.recon_resume, None),
        (lib.recon_pending, C.c_bool),
    ]


GLOBAL = 0x1ac4be0
DEVICE_SIZE = 0x328
CASES = 1024


def main(eboot):
    with replay.tempdir() as tmp, replay.map_image(eboot) as mem:
        lib = replay.build("file_async_device_probe.cpp", tmp, ["evil/shared/engine/source/engine/io/file_async_device.cpp"])
        calls = []
        for (_, va, name), (fn, result, *args) in zip(FUNCTIONS, entries(lib), strict=True):
            fn.argtypes, fn.restype = args, result
            calls.append((name, mem.function(int(va, 16), result, *args), fn))
        ptr, u16, u32, u64 = C.c_void_p, C.c_uint16, C.c_uint32, C.c_uint64
        arena = C.create_string_buffer(DEVICE_SIZE + 4 * 0xc0 + 0x100)
        local = C.addressof(arena)
        requests = local + DEVICE_SIZE
        pair = requests + 4 * 0xc0
        data = C.create_string_buffer(0x100000)
        arrays = C.create_string_buffer(4 * 0x4000)
        hooks, trace = [], []

        def snapshot():
            return bytes(mem[GLOBAL:GLOBAL + DEVICE_SIZE]), arena.raw

        def hook(va, fn, result=None, *types):
            def record(*args):
                trace.append((va, args, snapshot()))
                return fn(*args)
            cb = C.CFUNCTYPE(result, *types)(record)
            hooks.append(cb)
            mem[va:va + 14] = b"\xff\x25\0\0\0\0" + struct.pack("<Q", C.cast(cb, ptr).value)

        def allocate(parent, mode, size, kind, label, out):
            nonlocal allocated
            tag = allocated
            allocated += 1
            u16.from_address(out).value = tag + 0x80
            if size == 0x100000:
                return C.addressof(data)
            if size == 0x100:
                return pair
            return C.addressof(arrays) + (tag % 4) * 0x4000

        def init_buffer(buf, callback):
            u64.from_address(buf).value = callback

        def init_list(queue, head):
            u64.from_address(head).value = 0xffffffff

        hook(0x7bed0, init_list, None, ptr, ptr)
        hook(0xaf600, allocate, ptr, u16, u32, u64, u32, ptr, ptr)
        hook(0x6be40, init_buffer, None, ptr, ptr)
        hook(0xfc810, lambda: use_jobs, C.c_bool)
        hook(0xf97b0, lambda cb, label, arg: queue_id ^ cb, u32, ptr, ptr, u32)
        hook(0x82920, lambda: lock, u32)
        hook(0xaf8f0, lambda tag: None, None, u16)
        hook(0x6bfd0, lambda buf: None, None, ptr)
        hook(0x7d7f0, lambda rid: None if rid == 0xffff else requests + 0xc0 * rid, ptr, u16)
        hook(0xfba50, lambda job: job & 1, C.c_bool, u64)
        hook(0x7bf10, lambda queue, kind, head: reserved, u16, ptr, u32, ptr)
        for va in (0x6bb50, 0x6bb60, 0xf6810, 0xf6550):
            hook(va, lambda: None)

        rng = random.Random(0x81160)

        def device():
            d = bytearray(rng.randbytes(DEVICE_SIZE))
            d[0x320] = rng.choice((0, 1, 1, 255))
            capacity = rng.randint(1, 4)
            head = rng.randrange(capacity) if case % 16 else -1
            count = rng.randint(0, capacity)
            pause = rng.choice((0, 1, 2, 0xffffffff, 0x7fffffff, rng.getrandbits(32)))
            struct.pack_into("<I", d, 0x28, pause)
            struct.pack_into("<iii", d, 0x30, capacity, head, count)
            for i in range(4):
                s = 0x40 + i * 0xb0
                struct.pack_into("<Q", d, 8 + 8 * i, rng.choice((0, pair + (i % 2) * 128)))
                struct.pack_into("<H", d, s + 0x54, rng.choice((0xffff, i)))
                struct.pack_into("<H", d, s + 0x92, rng.choice((0xffff, i)))
                struct.pack_into("<i", d, s + 0x88, rng.choice((1, 2, 3, 4, 5, 3)))
            return d

        for case in range(CASES):
            global_image = device()
            local_image = device() + rng.randbytes(C.sizeof(arena) - DEVICE_SIZE)
            for i in range(4):
                struct.pack_into("<I", local_image, DEVICE_SIZE + 0xc0 * i + 0x70,
                                 rng.choice((0, 1, 0x100, 0xffffffff)))
            use_jobs = bool(case & 1)
            queue_id, lock = rng.getrandbits(32), rng.getrandbits(32)
            reserved = rng.choice((0, 0xffff, rng.getrandbits(16)))
            slot = local + 0x40 + 0xb0 * (case % 4)
            args = [(), (local,), (), (local,), (slot, C.addressof(data)), (), (local,),
                    (local,), (local,), (), (), ()]

            def run(fn, argv):
                nonlocal allocated
                mem[GLOBAL:GLOBAL + DEVICE_SIZE] = global_image
                arena.raw = bytes(local_image)
                allocated = 0
                trace.clear()
                result = fn(*argv)
                return result, snapshot(), tuple(trace)

            allocated = 0
            for (name, original, recon), argv in zip(calls, args, strict=True):
                a, b = run(original, argv), run(recon, argv)
                assert a == b, (name, case, a[0], b[0], [t[:2] for t in a[2]], [t[:2] for t in b[2]])
        print(f"Async device: {len(calls)} entries x {CASES} cases identical", flush=True)


if __name__ == "__main__":
    main(sys.argv[1])
