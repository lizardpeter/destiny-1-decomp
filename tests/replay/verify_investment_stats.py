"""spasaha/investment/investment_stats.cpp against the original (native replay, replay.py).

equipment_stat_total (002661e0) with every callee stood in for (investment_stats_probe.cpp): 20,000 cases of
overrides (absent, inactive, matching and not), excluded slot lists (negative, empty, up to 4, matching the
iterator's slots and not), iterator walks of 0-12 slots with and without items, unresolved items, missing
definitions, extreme stat values and factors (the 32-bit product and sum wrap), and an adjuster that rewrites
the total in place. The result, every call with its arguments in order, and the probe's memory must be identical.
"""
import ctypes as C
import struct
import sys

import replay

FUNCTIONS = [("ps4-0133", "002661e0", "equipment_stat_total")]
HOOKS = [0x269470, 0x269300, 0x269440, 0x269510, 0x269540, 0x2601c0, 0x25a550, 0x281930, 0x26fa00, 0x281d80]
STACK_GUARD = 0x01a1f100
CASES = 20000


def main(eboot):
    with replay.tempdir() as tmp:
        lib = replay.build("investment_stats_probe.cpp", tmp,
                           ["evil/shared/engine/source/spasaha/investment/investment_stats.cpp"])
        for name in ("probe_mem", "probe_mem_size", "probe_log", "probe_function", "probe_hook"):
            getattr(lib, name).restype = C.c_uint64
        lib.probe_hook.argtypes = [C.c_int]
        lib.probe_run.restype = C.c_uint32
        lib.probe_run.argtypes = [C.c_uint64, C.c_uint64, C.POINTER(C.c_uint32)]
        mem_size = lib.probe_mem_size()
        with replay.map_image(eboot) as mem:
            for i, va in enumerate(HOOKS):
                mem[va:va + 12] = b"\x48\xb8" + struct.pack("<Q", lib.probe_hook(i)) + b"\xff\xe0"
            guard = C.c_uint64(0x5151)
            struct.pack_into("<Q", mem.view, STACK_GUARD, C.addressof(guard))

            def run(fn, seed):
                n = C.c_uint32()
                r = lib.probe_run(fn, seed, C.byref(n))
                log = bytes((C.c_uint8 * (8 * n.value)).from_address(lib.probe_log()))
                return r, log, C.string_at(lib.probe_mem(), mem_size)

            overridden = summed = 0
            for seed in range(CASES):
                a = run(mem.addr + 0x2661e0, seed)
                b = run(lib.probe_function(), seed)
                if a != b:
                    raise AssertionError((seed, a[0], b[0], len(a[1]), len(b[1]), a[1] == b[1], a[2] == b[2]))
                if not a[1]:
                    overridden += 1
                elif a[1].count(struct.pack("<Q", 10)) > 1:
                    summed += 1
            print(f"equipment_stat_total: {CASES} cases identical ({overridden} answered by an override, "
                  f"{summed} summing several items)", flush=True)


if __name__ == "__main__":
    main(sys.argv[1])
