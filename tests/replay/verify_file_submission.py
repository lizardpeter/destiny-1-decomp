"""Compare file queue submissions, status and completion without issuing any I/O.

Stand-ins record every argument, including the floating-point delay and the stack arguments.
The two lookups can return different records on a second call. Compare all file, request, guard,
counter and result state, including updates already visible at callback time.
"""
import ctypes as C
import random
import struct
import sys

import replay

FUNCTIONS = [
    ("ps4-0133", "00083a80", "file_submit_read"),
    ("ps4-0133", "00083b70", "file_submit_read_unlocked"),
    ("ps4-0133", "00083c40", "file_submit_read_callback"),
    ("ps4-0133", "00083d40", "file_submit_read_mode3"),
    ("ps4-0133", "00083e30", "file_submit_block_read"),
    ("ps4-0133", "00083f70", "file_submit_write"),
    ("ps4-0133", "00084050", "file_submit_write_callback"),
    ("ps4-0133", "00084130", "file_query_platform_size"),
    ("ps4-0133", "00084240", "file_submit_type3"),
    ("ps4-0133", "000842f0", "file_request_increment_counter"),
    ("ps4-0133", "00084750", "file_state_unchecked"),
    ("ps4-0133", "00084760", "file_state_checked"),
    ("ps4-0133", "000847a0", "file_request_take_result"),
    ("ps4-0133", "00084820", "file_request_result_ready"),
    ("ps4-0133", "00084870", "file_request_get_bytes"),
]


def entries(lib):
    return [
        (lib.recon_read, C.c_uint32, C.c_float, C.c_uint32, C.c_uint64, C.c_uint32, C.c_uint32, C.c_int32),
        (lib.recon_unlocked, C.c_uint32, C.c_float, C.c_uint32, C.c_uint64, C.c_uint32, C.c_uint32, C.c_int32, C.c_uint64, C.c_uint64),
        (lib.recon_read_callback, C.c_uint32, C.c_float, C.c_uint32, C.c_uint64, C.c_uint32, C.c_uint32, C.c_int32, C.c_uint64, C.c_uint64),
        (lib.recon_read_mode3, C.c_uint32, C.c_float, C.c_uint32, C.c_uint64, C.c_uint32, C.c_uint32, C.c_int32, C.c_uint64, C.c_uint64),
        (lib.recon_blocks, C.c_uint32, C.c_uint32, C.c_uint64, C.c_uint64, C.c_uint32, C.c_uint32, C.c_int32, C.c_uint64, C.c_uint64),
        (lib.recon_write, C.c_uint32, C.c_uint32, C.c_uint64, C.c_uint32, C.c_uint32, C.c_int32),
        (lib.recon_write_callback, C.c_uint32, C.c_uint32, C.c_uint64, C.c_uint32, C.c_uint32, C.c_int32, C.c_uint64, C.c_uint64),
        (lib.recon_size, C.c_int64, C.c_uint32),
        (lib.recon_type3, C.c_uint32, C.c_uint32),
        (lib.recon_increment, None, C.c_uint64),
        (lib.recon_state, C.c_int32, C.c_uint32),
        (lib.recon_checked, C.c_int32, C.c_uint32),
        (lib.recon_take, C.c_uint32, C.c_uint16, C.c_void_p),
        (lib.recon_ready, C.c_bool, C.c_uint16),
        (lib.recon_bytes, None, C.c_uint64, C.c_void_p),
    ]


CASES = 1024
LOCK = 0x01ac4f18


def main(eboot):
    with replay.tempdir() as tmp, replay.map_image(eboot) as mem:
        lib = replay.build("file_submission_probe.cpp", tmp, ["evil/shared/engine/source/engine/io/file_submission.cpp"])
        calls = []
        for (_, va, name), (fn, result, *args) in zip(FUNCTIONS, entries(lib), strict=True):
            fn.argtypes, fn.restype = args, result
            calls.append((name, mem.function(int(va, 16), result, *args), fn))
        arena = C.create_string_buffer(0x500)
        base = C.addressof(arena)
        file_ptrs = (base, base + 0x140)
        requests = (base + 0x280, base + 0x380)
        result_ptr = base + 0x4a0
        cookie = C.c_uint64(0x1714)
        struct.pack_into("<Q", mem.view, 0x01a1f100, C.addressof(cookie))
        callbacks, trace = [], []
        ptr, u16, u32, i32, u64 = C.c_void_p, C.c_uint16, C.c_uint32, C.c_int32, C.c_uint64

        def hook(va, fn, result, *types):
            cb = C.CFUNCTYPE(result, *types)(fn)
            callbacks.append(cb)
            mem[va:va + 14] = b"\xff\x25\0\0\0\0" + struct.pack("<Q", C.cast(cb, ptr).value)

        def record(va, *args):
            trace.append((va, args, arena.raw, bytes(mem[LOCK:LOCK + 8])))

        def save(p):
            record(0x5a960)
            C.c_uint64.from_address(p).value = saved

        def restore(p):
            record(0x5a970, C.c_uint64.from_address(p).value)

        def enter(p, lock):
            record(0xf2e30, lock)
            C.c_uint64.from_address(p).value = lock | (0xab << 32)

        def leave(p):
            record(0xf2e70, C.c_uint64.from_address(p).value)

        def lookup_file(index):
            nonlocal files_seen
            record(0x7d7a0, index)
            files_seen += 1
            if name == "file_state_checked" and missing:
                return None
            return file_ptrs[min(files_seen - 1, 1)]

        def lookup_request(index):
            nonlocal requests_seen
            record(0x7c280, index)
            requests_seen += 1
            if name in ("file_request_result_ready", "file_request_take_result") and missing:
                return None
            return requests[min(requests_seen - 1, 1)]

        def submit(delay, *args):
            record(0x7f970, struct.pack("<f", delay), *args)
            return issued

        def reserve(device):
            record(0x81c90, device)
            return reserved

        def platform_size(handle, status):
            record(0x809f0, handle, status[0])
            status[0] = -1
            return size_bytes

        hook(0x5a960, save, None, ptr)
        hook(0x5a970, restore, None, ptr)
        hook(0xf2e30, enter, None, ptr, u32)
        hook(0xf2e70, leave, None, ptr)
        hook(0x7d7a0, lookup_file, ptr, u32)
        hook(0x7c280, lookup_request, ptr, u64)
        hook(0x7f970, submit, u16, C.c_float, i32, i32, u32, u32, u64, u32, u32, u64, i32, u64, u64)
        hook(0x82a70, lambda: record(0x82a70), None)
        hook(0x81c90, reserve, u16, ptr)
        hook(0x7fd30, lambda *args: record(0x7fd30, *args), None, C.c_float, ptr, i32, i32,
             u32, u32, u64, u32, u32, u64, i32, i32, u64, u64)
        hook(0x809f0, platform_size, C.c_int64, u32, C.POINTER(i32))

        rng = random.Random(0x83a80)
        for case in range(CASES):
            state = bytearray(rng.randbytes(len(arena)))
            lock = rng.randbytes(8)
            saved = rng.getrandbits(64)
            size_bytes = rng.choice((-1, 0, (1 << 63) - 1, rng.getrandbits(59)))
            issued = rng.choice((0, 1, 0xfffe, 0xffff, rng.getrandbits(16)))
            reserved = rng.randrange(0xffff)
            missing = case % 7 == 0
            file, data = rng.getrandbits(32), rng.getrandbits(64)
            offset, size = rng.getrandbits(32), rng.getrandbits(32)
            priority = rng.choice((-1, 0, 1, 2, 3, 4, 5))
            delay = rng.choice((0.0, -0.0, 1.0, float("inf"), rng.uniform(-1e6, 1e6)))
            callback = (rng.getrandbits(64), rng.getrandbits(64))
            for req in requests:
                choice = lambda: rng.choice((-1, 0, 55))
                struct.pack_into("<ii", state, req - base + 4, choice(), choice())
                struct.pack_into("<I", state, req - base + 0x58, rng.choice((0, 1, 2, 0xffffffff, 0x80000000, 9)))
                struct.pack_into("<I", state, req - base + 0x6c, rng.choice((0, 0xffffffff, 8)))
            struct.pack_into("<I", state, 0x10, rng.choice((0, 0xffffffff, 8)))
            write = (file, data, offset, size, priority)
            read = (delay, *write)
            block = (file, data, rng.getrandbits(64), offset, size, priority, *callback)
            inputs = [read, read + callback, read + callback, read + callback, block, write, write + callback,
                      (file,), (file,), (reserved,), (file,), (rng.choice((file, 0xffffffff)),),
                      (issued, rng.choice((result_ptr, None))), (issued,), (reserved, result_ptr)]
            for (name, original, recon), args in zip(calls, inputs, strict=True):
                results = []
                for fn in (original, recon):
                    files_seen = requests_seen = 0
                    mem[LOCK:LOCK + 8] = lock
                    arena.raw = bytes(state)
                    trace.clear()
                    results.append((fn(*args), arena.raw, bytes(mem[LOCK:LOCK + 8]), trace.copy()))
                if results[0] != results[1]:
                    raise AssertionError((name, case, [(r[0], [evt[:2] for evt in r[3]]) for r in results]))
        print(f"file_submission: {len(calls)} functions, {CASES} cases each identical", flush=True)


if __name__ == "__main__":
    main(sys.argv[1])
