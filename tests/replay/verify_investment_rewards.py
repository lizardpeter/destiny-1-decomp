"""spasaha/investment/investment_rewards.cpp against the original (native replay, replay.py).

reward_apply_progression (0027a080) with every callee stood in for (investment_rewards_probe.cpp): 5,000 cases of
inventories walked by the item-record iterator (none, all 340 rows, or up to 60 rows in any order, repeats
included), records that are skipped (-1), have no rank, or whose rank the stand-in grant list raises, lowers or
keeps; empty inventory rows; threshold tests that pass or fail; random counts and multipliers passed on. The log
(every call with its arguments, in order) and the probe's memory must be identical.

reward_bundle_execute (002788c0), every callee stood in for: 20,000 bundles with nested bundles two levels deep
(the recursion runs the side under test), modifiers that scale progression and loot or suppress items, enabled or
not, explicit items through the engine type's size / base / constructor paths (the global at 0197e230 and the
memset import slot point at the probe), consumed items with quantity 0 (all owned), loot tables present or not,
null grant arrays, an index stack already in use.
"""
import ctypes as C
import struct
import sys

import replay

FUNCTIONS = [("ps4-0133", "0027a080", "reward_apply_progression"),
             ("ps4-0133", "002788c0", "reward_bundle_execute")]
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
            bundles(lib, mem, size)


BUNDLE_HOOKS = {13: 0x27d430, 14: 0x27a080, 15: 0x26d6e0, 16: 0x26be50, 17: 0x26d360, 19: 0xe8680, 20: 0xe8a90,
                21: 0xe6730, 22: 0x2710a0, 23: 0x2710b0, 24: 0x27ab00, 25: 0x27a330, 26: 0x278230, 27: 0x280870,
                28: 0x25a550}
MEMSET_SLOT = 0x01a20200   # memset (012aa980) jumps through it
ITEM_GRANT_TYPE = 0x0197e230
BUNDLE_CASES = 20000


def bundles(lib, mem, size):
    for i, va in BUNDLE_HOOKS.items():
        mem[va:va + 12] = b"\x48\xb8" + struct.pack("<Q", lib.probe_hook(i)) + b"\xff\xe0"
    struct.pack_into("<Q", mem.view, MEMSET_SLOT, lib.probe_hook(18))
    struct.pack_into("<Q", mem.view, ITEM_GRANT_TYPE, lib.probe_hook(29))
    lib.probe_bundle_function.restype = C.c_uint64
    lib.probe_bundle_run.restype = C.c_uint32
    lib.probe_bundle_run.argtypes = [C.c_uint64, C.c_uint64]
    looted = queued = nested = suppressed = 0
    for seed in range(BUNDLE_CASES):
        results = []
        for fn in (mem.addr + 0x2788c0, lib.probe_bundle_function()):
            n = lib.probe_bundle_run(fn, seed)
            log = list((C.c_uint64 * n).from_address(lib.probe_log()))
            results.append((log, C.string_at(lib.probe_mem(), size)))
        if results[0] != results[1]:
            la, lb = results[0][0], results[1][0]
            first = next((i for i, (x, y) in enumerate(zip(la, lb)) if x != y), min(len(la), len(lb)))
            raise AssertionError((seed, len(la), len(lb), first, la[max(0, first - 8):first + 4],
                                  lb[max(0, first - 8):first + 4], results[0][1] == results[1][1]))
        log = results[0][0]
        looted += 34 in log
        queued += 31 in log
        nested += log.count(33) > 0
        suppressed += 22 in log and 31 not in log and 34 not in log
    print(f"reward_bundle_execute: {BUNDLE_CASES} bundles identical ({nested} with nested bundles, {queued} queued "
          f"items, {looted} evaluated loot)", flush=True)


if __name__ == "__main__":
    main(sys.argv[1])
