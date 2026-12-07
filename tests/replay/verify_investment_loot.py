"""spasaha/investment/investment_loot.cpp and engine/math/curve.cpp against the original (native replay, replay.py).

The count policies of a loot entry and what they read (investment_loot_probe.cpp builds the world from a seed): the
lerp (000915e0) and curve (01017850) on random points (unsorted, repeated, NaN), the definitions-ready test
(0025cc10), the guarded record rank (00284960), the policy's slot (0027bd80), the accumulated family (0027be50:
chance curve, draw, weighted count), the by-rank family (0027bf80), the dispatcher (0027b410) and the reset after a
drop (0027bc30). Each function runs on its own, original and reconstruction from the same seed; the original's
callees are the original's (pure ones) or the probe's stand-ins (type test, definitions manager, record rank). The
log (stand-in calls, then the result) and the probe's memory (the roll state included) must be identical.
"""
import ctypes as C
import struct
import sys

import replay

FUNCTIONS = [("ps4-0133", "000915e0", "lerp"),
             ("ps4-0133", "01017850", "curve_evaluate"),
             ("ps4-0133", "0025cc10", "investment_definitions_ready"),
             ("ps4-0133", "00284960", "item_record_rank"),
             ("ps4-0133", "0027bd80", "loot_count_policy_slot"),
             ("ps4-0133", "0027be50", "loot_count_accumulated"),
             ("ps4-0133", "0027bf80", "loot_count_by_rank"),
             ("ps4-0133", "0027b410", "loot_count"),
             ("ps4-0133", "0027bc30", "loot_count_reset")]
HOOKS = [0xe8020, 0x25a550, 0x274e30]
CASES = 20000


def main(eboot):
    with replay.tempdir() as tmp:
        lib = replay.build("investment_loot_probe.cpp", tmp,
                           ["evil/shared/engine/source/spasaha/investment/investment_loot.cpp",
                            "evil/shared/engine/source/engine/math/curve.cpp"])
        for name in ("probe_mem", "probe_mem_size", "probe_log", "probe_function", "probe_hook"):
            getattr(lib, name).restype = C.c_uint64
        lib.probe_hook.argtypes = [C.c_int]
        lib.probe_function.argtypes = [C.c_int]
        lib.probe_run.restype = C.c_uint32
        lib.probe_run.argtypes = [C.c_int, C.c_uint64, C.c_uint64]
        size = lib.probe_mem_size()
        with replay.map_image(eboot) as mem:
            for i, va in enumerate(HOOKS):
                mem[va:va + 12] = b"\x48\xb8" + struct.pack("<Q", lib.probe_hook(i)) + b"\xff\xe0"
            for which, (_, va, name) in enumerate(FUNCTIONS):
                results_seen = set()
                for seed in range(CASES):
                    results = []
                    for fn in (mem.addr + int(va, 16), lib.probe_function(which)):
                        n = lib.probe_run(which, fn, seed)
                        log = list((C.c_uint64 * n).from_address(lib.probe_log()))
                        results.append((log, C.string_at(lib.probe_mem(), size)))
                    if results[0] != results[1]:
                        la, lb = results[0][0], results[1][0]
                        first = next((i for i, (x, y) in enumerate(zip(la, lb)) if x != y), min(len(la), len(lb)))
                        raise AssertionError((name, seed, len(la), len(lb), first, la[max(0, first - 8):first + 4],
                                              lb[max(0, first - 8):first + 4], results[0][1] == results[1][1]))
                    results_seen.add(results[0][0][-1])
                print(f"{name}: {CASES} cases identical ({len(results_seen)} distinct results)", flush=True)


if __name__ == "__main__":
    main(sys.argv[1])
