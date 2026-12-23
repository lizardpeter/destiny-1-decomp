"""engine/gfx/command_memory.cpp (ordering_init 007ef7d0, ordering_list_memory 007ef9c0, ordering_end_label 007ef3a0,
worker_device_init 007e5d50) against the original (native replay, replay.py), and the enhanced overrides (P0091).

Every callee is hooked to a recorder. Each case fills the ordering system, a label table, a list record, a context
and a device with random bytes; both sides must make the same calls and leave the same memory. The enhanced ones
take no command memory and write no console packet: the pool is made without memory, a list gets no blocks, its
label ends with the faithful value and no block, and a worker device's contexts are empty.
"""
import ctypes as C
import random
import struct
import sys

import replay

FUNCTIONS = [("ps4-0133", "007ef7d0", "ordering_init"), ("ps4-0133", "007ef9c0", "ordering_list_memory"),
             ("ps4-0133", "007ef3a0", "ordering_end_label"), ("ps4-0133", "007e5d50", "worker_device_init"),
             ("ps4-0133", "007ef180", "ordering_retire_oldest")]
HOOKS = [0x12aacb0, 0x6b100, 0x6b150, 0x7ef560, 0xb49b0, 0x6b190, 0x7ef8b0, 0xf7d2f0, 0x6b0c0, 0xf80c90, 0xf8a990, 0xb48f0, 0xf8eba0]
RETIRE_HOOKS = [0x57e60, 0x57fb0, 0x12ab3b0, 0x6aef0]  # (atomic load and swap, sceKernelUsleep, the pool's blocks back)
CASES = 4000
SYSTEM, LABELS, RECORD, CONTEXT = 0x0, 0x40, 0x1040, 0x1980  # (in the probe's memory)
SIZE = CONTEXT + 0xE60 + 0x20


def main(eboot):
    with replay.tempdir() as tmp:
        lib = replay.build("command_memory_probe.cpp", tmp, ["evil/shared/engine/source/engine/gfx/command_memory.cpp",
                                                              "../enhanced/evil/shared/engine/source/engine/gfx/command_memory.cpp"])
        for f in (lib.probe_hook, lib.probe_pool, lib.call): f.restype = C.c_uint64
        lib.probe_case.argtypes = [C.c_uint64]
        lib.call.argtypes = [C.c_int, C.c_int, C.c_void_p, C.c_uint64, C.c_uint32, C.c_void_p, C.c_void_p]
        with replay.map_image(eboot) as mem:
            for i, va in enumerate(HOOKS):
                mem[va:va + 12] = b"\x48\xb8" + struct.pack("<Q", lib.probe_hook(i)) + b"\xff\xe0"
            struct.pack_into("<Q", mem.view, 0x01a231f0, lib.probe_hook(len(HOOKS)))
            for i, va in enumerate(RETIRE_HOOKS):
                mem[va:va + 12] = b"\x48\xb8" + struct.pack("<Q", lib.probe_hook(len(HOOKS) + 1 + i)) + b"\xff\xe0"
            v = C.c_void_p
            orig = [C.CFUNCTYPE(None, v, C.c_uint32)(mem.addr + 0x7ef7d0), C.CFUNCTYPE(None, v, v)(mem.addr + 0x7ef9c0),
                    C.CFUNCTYPE(None, v, C.c_uint32, C.c_uint32, v, v)(mem.addr + 0x7ef3a0), C.CFUNCTYPE(C.c_uint8, v, v)(mem.addr + 0x7e5d50)]
            DEVICE = lib.device_bytes()
            m = (C.c_uint8 * (SIZE + DEVICE + 0x40))()
            at = lambda off: C.addressof(m) + off
            rng, out = random.Random(91), (C.c_uint64 * 512)()
            for case in range(CASES):
                which, slot, flush = case % 4, rng.randrange(0x200), rng.choice((0, 1, 2))
                body = bytearray(rng.randbytes(len(m)))
                struct.pack_into("<Q", body, SYSTEM, at(LABELS))
                struct.pack_into("<2Q", body, SIZE - 0x20, at(CONTEXT), rng.getrandbits(48))  # (the device's context, record)
                args = [(at(SYSTEM), rng.getrandbits(32)), (at(SYSTEM), at(SIZE - 0x20)), (at(SYSTEM), flush), (at(SIZE), at(RECORD))][which]
                seed, results = rng.getrandbits(64), []
                for side in ("orig", "recon", "enhanced"):
                    C.memmove(m, bytes(body), len(m))
                    lib.probe_case(seed)
                    if side == "orig": r = orig[which](*args, *((slot, at(RECORD), at(CONTEXT)) if which == 2 else ()))
                    else: r = lib.call(int(side == "enhanced"), which, args[0], args[1], slot, at(RECORD), at(CONTEXT))
                    n = lib.probe_log(out)
                    results.append((list(out[:n]), bytes(m), (r or 0) & 0xFF))
                if results[0] != results[1]:
                    a, b = results[:2]
                    raise AssertionError((which, case, [hex(x) for x in a[0]], [hex(x) for x in b[0]], a[2], b[2],
                                          [hex(i) for i in range(len(m)) if a[1][i] != b[1][i]][:8]))
                calls, after, r = results[2]
                expect, pool = bytearray(body), lib.probe_pool()
                want = []
                if which == 0:
                    struct.pack_into("<Q", expect, 0x30, pool)
                    want = [1, 0x50, 2, pool, 3, pool, 0x80000, args[1], 4, at(SYSTEM), pool, 0]
                if which == 2:
                    value, = struct.unpack_from("<I", body, LABELS + slot * 8)
                    struct.pack_into("<Ii", expect, LABELS + slot * 8, (value - 0x80000) & 0xFFFFFFFF, -1)
                    if after[LABELS + slot * 8:LABELS + slot * 8 + 4] != results[0][1][LABELS + slot * 8:LABELS + slot * 8 + 4]:
                        raise AssertionError(("label value", case))
                if which == 3:
                    struct.pack_into("<Q", expect, SIZE, at(RECORD))
                    struct.pack_into("<I", expect, SIZE + 0x28, 1)
                    struct.pack_into("<I", expect, SIZE + 0x10, 1)
                    expect[SIZE + 0x60:SIZE + 0x60 + 2 * 0xE60] = bytes(2 * 0xE60)
                if calls != want or after != bytes(expect) or r != int(which == 3):
                    raise AssertionError(("enhanced", which, case, [hex(x) for x in calls], [hex(i) for i in range(len(m)) if after[i] != expect[i]][:8]))
            lib.probe_retire.argtypes = [C.c_uint64, C.c_int, C.c_uint64, C.c_void_p]
            for case in range(CASES):
                seed, got = rng.getrandbits(64), []
                for side in range(3):
                    n = lib.probe_retire(mem.addr + 0x7ef180, side, seed, out)
                    got.append((list(out[:n]), out[n], out[n + 1]))
                if got[0] != got[1]: raise AssertionError(("ordering_retire_oldest", case, got[:2]))
                if not got[0][2]:  # (no other thread)
                    sleeps = lambda c: sum(c[i:i + 2] == [20, 30] for i in range(len(c)))
                    if got[2][1] != got[0][1] or len(got[2][0]) != 2 * sleeps(got[0][0]) or sleeps(got[2][0]) != sleeps(got[0][0]):
                        raise AssertionError(("ordering_retire_oldest enhanced", case, got))
            print(f"ordering_retire_oldest: {CASES} cases identical, enhanced checked")
            print(f"ordering_init, ordering_list_memory, ordering_end_label, worker_device_init: {CASES} cases identical; "
                  "enhanced: no command memory, no packet, the same labels", flush=True)


if __name__ == "__main__":
    main(sys.argv[1])
