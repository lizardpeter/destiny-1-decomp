"""spasaha/investment/investment_rewards.cpp against the original (native replay, replay.py).

reward_apply_progression (0027a080) with every callee stood in for (investment_rewards_probe.cpp): 5,000 cases of
inventories walked by the item-record iterator (none, all 340 rows, or up to 60 rows in any order, repeats
included), records that are skipped (-1), have no rank, or whose rank the stand-in grant list raises, lowers or
keeps; empty inventory rows; threshold tests that pass or fail; random counts and multipliers passed on. The log
(every call with its arguments, in order) and the probe's memory must be identical.
"""
import ctypes as C
import struct
import sys

import replay

FUNCTIONS = [("ps4-0133", "0027a080", "reward_apply_progression")]
HOOKS = [0x2601f0, 0x283780, 0x2836e0, 0x1008190, 0x2837b0, 0x2837e0, 0x2836d0, 0x283640, 0x274e30, 0x2741c0,
         0x283da0, 0x287d50, 0x26df50]
STACK_GUARD = 0x01a1f100
CASES = 5000


def main(eboot):
    with replay.tempdir() as tmp:
        lib = replay.build("investment_rewards_probe.cpp", tmp,
                           ["evil/shared/engine/source/spasaha/investment/investment_rewards.cpp"])
        for name in ("probe_mem", "probe_mem_size", "probe_log", "probe_function", "probe_hook"):
            getattr(lib, name).restype = C.c_uint64
        lib.probe_hook.argtypes = [C.c_int]
        lib.probe_run.restype = C.c_uint32
        lib.probe_run.argtypes = [C.c_uint64, C.c_uint64]
        size = lib.probe_mem_size()
        with replay.map_image(eboot) as mem:
            for i, va in enumerate(HOOKS):
                mem[va:va + 12] = b"\x48\xb8" + struct.pack("<Q", lib.probe_hook(i)) + b"\xff\xe0"
            guard = C.c_uint64(0x5151)
            struct.pack_into("<Q", mem.view, STACK_GUARD, C.addressof(guard))
            raised = flagged = 0
            for seed in range(CASES):
                results = []
                for fn in (mem.addr + 0x27a080, lib.probe_function()):
                    n = lib.probe_run(fn, seed)
                    log = list((C.c_uint64 * n).from_address(lib.probe_log()))
                    results.append((log, C.string_at(lib.probe_mem(), size)))
                if results[0] != results[1]:
                    la, lb = results[0][0], results[1][0]
                    first = next((i for i, (x, y) in enumerate(zip(la, lb)) if x != y), min(len(la), len(lb)))
                    raise AssertionError((seed, len(la), len(lb), first, la[max(0, first - 8):first + 4],
                                          lb[max(0, first - 8):first + 4], results[0][1] == results[1][1]))
                raised += 13 in results[0][0]
                flagged += 15 in results[0][0]
            print(f"reward_apply_progression: {CASES} cases identical ({raised} raised an item's rank, "
                  f"{flagged} flagged a notification)", flush=True)


if __name__ == "__main__":
    main(sys.argv[1])
