"""spasaha/investment/investment_progression.cpp against the original (native replay, replay.py).

progression_walk_steps (00274af0) calls nothing and reads only its definition. Each case builds a step table in
probe memory (random counts including 0, negative and counts whose low 32 bits are not positive; costs including
0 and negative ones; the repeat-last flag) or passes no definition, picks a total (boundaries of the cumulative
costs, extremes, random), and a random subset of the four outputs. Both sides must write the same outputs and
leave the rest of the buffer alone. The level table (definitions index 117, docs/investment.md) is walked at
every threshold and one point either side. Repeating tables whose last step costs 0 or less are not run:
neither side would return (B0200); their last step costs at least 1000 so a lap count stays bounded.
"""
import ctypes as C
import random
import struct
import sys

import replay

FUNCTIONS = [("ps4-0133", "00274af0", "progression_walk_steps")]
CASES = 20000
LEVEL_STEPS = [0, 900, 4100, 5000, 6000, 7000, 8000] + [9000] * 30 + [10000, 15000, 20000]
SIG = [C.c_void_p, C.c_int32, C.c_void_p, C.c_void_p, C.c_void_p, C.c_void_p]


def table(buf, repeat, count, costs):
    """Lay out a ProgressionStepsDefinition at buf+0: header, then the array header at +0x30, steps from +0x40."""
    C.memset(buf, 0xA5, 0x1000)
    struct.pack_into("<5sB2sqq", (C.c_char * 0x18).from_address(buf), 0, b"\x11" * 5, repeat, b"\x22\x22", count, 0x20)
    for i, c in enumerate(costs):
        struct.pack_into("<ihh", (C.c_char * 8).from_address(buf + 0x40 + 8 * i), 0, c, 0x3333, 0x4444)


def run(fn, defn, total, outs, mask):
    for i in range(4):
        outs[i] = 0x5A5A5A5A
    ptrs = [C.addressof(outs) + 4 * i if mask >> i & 1 else None for i in range(4)]
    fn(defn, total, *ptrs)
    return list(outs)


def main(eboot):
    with replay.tempdir() as tmp:
        lib = replay.build("investment_progression_probe.cpp", tmp, ["evil/shared/engine/source/spasaha/investment/investment_progression.cpp"])
        lib.probe_walk_steps.restype = C.c_uint64
        recon = C.CFUNCTYPE(None, *SIG)(lib.probe_walk_steps())
        buf = C.create_string_buffer(0x1000)
        base = C.addressof(buf)
        outs = (C.c_int32 * 4)()
        with replay.map_image(eboot) as mem:
            orig = C.CFUNCTYPE(None, *SIG)(mem.addr + 0x274af0)
            rng = random.Random(117)

            def compare(case, defn, total, mask):
                snap = bytes(buf)
                a = run(orig, defn, total, outs, mask)
                after = bytes(buf)
                C.memmove(base, snap, 0x1000)
                b = run(recon, defn, total, outs, mask)
                if a != b or after != bytes(buf):
                    raise AssertionError((case, "total", total, "mask", mask, "orig", a, "recon", b))
                return a

            # The level table: every threshold and its neighbours.
            table(base, 0, len(LEVEL_STEPS), LEVEL_STEPS)
            cumulative, levels = 0, []
            for c in LEVEL_STEPS:
                cumulative += c
                for t in (cumulative - 1, cumulative, cumulative + 1):
                    levels.append(compare("level", base, t, 0xF)[0])
            if max(levels) != 40:
                raise AssertionError(("level table tops out at", max(levels)))
            for case in range(CASES):
                repeat = rng.random() < 0.4
                n = rng.choice([0, 1, 2, 3, 5, 8, 40, rng.randrange(1, 60)])
                costs = [rng.choice([0, -1, 1, 7, 900, rng.randrange(-50, 5000), rng.randrange(1, 1 << 20)]) for _ in range(n)]
                count = rng.choice([n] * 8 + [-1, -n, (1 << 32), (1 << 32) + n, 0x80000000 + n])
                if repeat and count > 0 and 0 < (count & 0xFFFFFFFF) < (1 << 31):
                    count = n  # the repeated step is a real one,
                    if n and costs[-1] < 1000:  # costs enough to end (B0200) in a bounded number of laps
                        costs[-1] = rng.randrange(1000, 1 << 20)
                table(base, 1 if repeat else 0, count, costs)
                sums = [sum(costs[:k]) for k in range(n + 1)]
                total = rng.choice([0, -1, 1, 0x7FFFFFFF, -0x80000000, rng.randrange(-1000, 1 << 21),
                                    rng.choice(sums) + rng.choice([-1, 0, 1])])
                total = (total + (1 << 31)) % (1 << 32) - (1 << 31)
                defn = None if rng.random() < 0.03 else base
                compare(case, defn, total, rng.randrange(16))
            print(f"progression_walk_steps: level table and {CASES} cases identical", flush=True)


if __name__ == "__main__":
    main(sys.argv[1])
