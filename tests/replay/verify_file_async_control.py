"""FILE ASYNC IO control, worker and guards. Stand-in operations record arguments and state.

No OS thread is launched. The worker runs on the replay thread, with a stop predicate that
allows zero or more passes. All calls within this group use the actual original callees.
"""
import ctypes as C
import random
import struct
import sys

import replay

FUNCTIONS = [
    ("ps4-0133", "00082850", "file_async_control_init"),
    ("ps4-0133", "00082900", "file_async_control_notify"),
    ("ps4-0133", "00082920", "file_async_control_lock_id"),
    ("ps4-0133", "00082940", "file_async_control_deactivate"),
    ("ps4-0133", "00082960", "file_async_worker_attach"),
    ("ps4-0133", "00082990", "file_async_worker_detach"),
    ("ps4-0133", "000829c0", "file_async_worker_main"),
    ("ps4-0133", "00082a70", "file_async_worker_signal"),
    ("ps4-0133", "00082c40", "file_async_guard_enter"),
    ("ps4-0133", "00082c70", "file_async_guard_leave"),
    ("ps4-0133", "00082ca0", "file_io_services_init"),
    ("ps4-0133", "00082cc0", "file_io_services_dispose"),
    ("ps4-0133", "00082cf0", "file_io_devices_init"),
    ("ps4-0133", "00082d10", "file_io_devices_dispose"),
    ("ps4-0133", "00083f30", "file_async_lock"),
    ("ps4-0133", "00083f50", "file_async_unlock_and_signal"),
]


def entries(lib):
    return [
        (lib.recon_init, None),
        (lib.recon_notify, None),
        (lib.recon_id, C.c_uint32),
        (lib.recon_deactivate, None),
        (lib.recon_attach, None, C.c_void_p),
        (lib.recon_detach, None),
        (lib.recon_main, C.c_uint64),
        (lib.recon_signal, None),
        (lib.recon_enter, None, C.c_void_p),
        (lib.recon_leave, None, C.c_void_p),
        (lib.recon_services_init, None),
        (lib.recon_services_dispose, None),
        (lib.recon_devices_init, None),
        (lib.recon_devices_dispose, None),
        (lib.recon_lock, None),
        (lib.recon_unlock, None),
    ]


G = 0x01ac4f10
CASES = 1024


def main(eboot):
    with replay.tempdir() as tmp, replay.map_image(eboot) as mem:
        lib = replay.build("file_async_control_probe.cpp", tmp, ["evil/shared/engine/source/engine/io/file_async_control.cpp"])
        calls = []
        for (_, va, name), (fn, result, *args) in zip(FUNCTIONS, entries(lib), strict=True):
            fn.argtypes, fn.restype = args, result
            calls.append((name, mem.function(int(va, 16), result, *args), fn))
        ptr, u32, i32 = C.c_void_p, C.c_uint32, C.c_int32
        hooks, trace = [], []
        arena = C.create_string_buffer(192)
        methods = C.addressof(arena)
        worker, alternate, guard = methods + 64, methods + 96, methods + 128

        def snapshot():
            return bytes(mem[G:G + 0x30]), arena.raw

        def callback(tag, fn, result=None, *types):
            def record(*args):
                trace.append((tag, args, snapshot()))
                return fn(*args)
            cb = C.CFUNCTYPE(result, *types)(record)
            hooks.append(cb)
            return C.cast(cb, ptr).value

        def hook(va, fn, result=None, *types):
            address = callback(va, fn, result, *types)
            mem[va:va + 14] = b"\xff\x25\0\0\0\0" + struct.pack("<Q", address)

        def stopping(obj):
            nonlocal passes
            if passes == 0:
                return True
            passes -= 1
            return False

        def service():
            # A different object can be selected for the subsequent stop test.
            if change_worker:
                struct.pack_into("<Q", mem.view, G + 0x18, alternate)

        def enter(obj, lock):
            struct.pack_into("<IB", arena, obj - methods, lock, int(lock != 0xffffffff))

        def leave(obj):
            arena[obj - methods + 4] = 0

        start_cb = callback("start", lambda obj, fn: None, None, ptr, ptr)
        stop_cb = callback("finish", lambda obj: None, None, ptr)
        done_cb = callback("stopping", stopping, C.c_bool, ptr)
        hook(0xf6830, lambda: registration, u32)
        hook(0xf2bb0, lambda source: primary if source == mem.addr + 0x1904af0 else secondary, u32, ptr)
        hook(0xf5720, lambda source: event, u32, ptr)
        hook(0xf4a60, lambda a, b: None, None, C.c_uint64, u32)
        hook(0xb89f0, lambda: provider, ptr)
        hook(0xb8ee0, lambda: other_lock, u32)
        hook(0xf7c30, lambda: thread, C.c_uint64)
        hook(0x7d580, service)
        hook(0xf2e30, enter, None, ptr, u32)
        hook(0xf2e70, leave, None, ptr)
        hook(0x7c1e0, lambda queue: count, i32, ptr)
        for va in (0x5a970, 0xf7990):
            hook(va, lambda p: None, None, ptr)
        for va in (0xf5900, 0xf58d0, 0xb86c0):
            hook(va, lambda value: None, None, u32)
        for va in (0xf2c60, 0xf2dc0):
            hook(va, lambda key, mode: None, None, u32, i32)
        for va in (0xf6550, 0x80960, 0x7cb10, 0x7cd00, 0xb8a10, 0xb89b0, 0x6bb90, 0x81140, 0x812f0, 0x6be00):
            hook(va, lambda: None)

        rng = random.Random(0x82850)
        for case in range(CASES):
            globals_ = bytearray(rng.randbytes(0x30))
            globals_[0] = rng.choice((0, 1, 255))
            attached = rng.choice((worker, 0))
            image = bytearray(rng.randbytes(len(arena)))
            struct.pack_into("<5Q", image, 0, start_cb, stop_cb, 0, 0, done_cb)
            for obj in (worker, alternate):
                struct.pack_into("<Q", image, obj - methods, methods)
            registration, primary, secondary, event, other_lock = (rng.getrandbits(32) for _ in range(5))
            thread = rng.choice((0, 1, rng.getrandbits(64)))
            count = rng.choice((-0x80000000, -1, 0, 1, 0x7fffffff, rng.randint(-1000, 1000)))
            previous = rng.choice((-0x80000000, count, 0x7fffffff, rng.randint(-1000, 1000)))
            struct.pack_into("<i", image, guard - methods + 8, previous)
            provider = rng.choice((None, worker))
            change_worker = rng.choice((True, False))
            iterations = rng.choice((0, 1, 2, 5))
            inputs = [(), (), (), (), (rng.choice((None, alternate)),), (), (), (), (guard,), (guard,)] + [()] * 6
            for (name, original, recon), args in zip(calls, inputs, strict=True):
                struct.pack_into("<Q", globals_, 0x18, worker if name == "file_async_worker_main" else attached)
                results = []
                for fn in (original, recon):
                    mem[G:G + 0x30] = globals_
                    arena.raw = bytes(image)
                    passes = iterations
                    trace.clear()
                    results.append((fn(*args), snapshot(), trace.copy()))
                if results[0] != results[1]:
                    raise AssertionError((name, case, [[item[:2] for item in r[2]] for r in results]))
        print(f"file_async_control: {len(calls)} functions, {CASES} cases each identical", flush=True)


if __name__ == "__main__":
    main(sys.argv[1])
