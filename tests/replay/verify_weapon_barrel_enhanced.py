"""The enhanced weapon_barrel_can_fire and weapon_barrel_recovery_ticks (P0132) against the original.

At 30 ticks a second (slow motion included, which changes the game time's rate and not the options') both must do
exactly what the original does. Then the property itself: weapons of many rates fire for 20 seconds at 30, 60 and
120 ticks a second; the enhanced shots fall at the same times at every rate as the original's at 30, and the
original's own rate at 60 is shown to differ. The recovery after a burst lasts as long at every rate.
"""
import math
import random
import sys

import replay
from verify_weapon_barrel import OUT, Case, Rig, random_case

FUNCTIONS = []  # P0132: tested here, recorded in records/patches.tsv
CASES = 40000


def shots(rig, side, rate, ticks_per_second, seconds=20):
    """The times (in seconds) a barrel that never stops fires at."""
    rig.mem[:0x1448] = bytes(0x1448)
    times = []
    for tick in range(ticks_per_second * seconds):
        if rig.run(0, side, Case(rate, ticks_per_second, tick, -1, 0, ticks_per_second))[0]:
            times.append(tick / ticks_per_second)
            rig.set(0x1434, "i", tick)
            rig.set(0x1440, "i", len(times))
    return times


def main(eboot):
    import struct
    with replay.tempdir() as tmp, replay.map_image(eboot) as mem:
        rig, rng = Rig(tmp, mem), random.Random(18)
        for n in range(CASES):
            case = random_case(rng, rig)
            for which in (0, 1):
                a, b = rig.run(which, "original", case), rig.run(which, 1, case)
                assert a == b, (which, n, case.rate, a[:2], b[:2])
        table = []
        for rate in (1.5, 2.5, 4.0, 5.0, 6.67, 7.5, 8.0, 10.0, 11.0, 12.0, 13.0, 15.0, 20.0, 30.0):
            console = shots(rig, "original", rate, 30)
            for tps in (30, 60, 120):
                assert shots(rig, 1, rate, tps) == console, ("rate", rate, tps)
            table.append((rate, len(console) / 20, len(shots(rig, "original", rate, 60)) / 20))
        assert any(at60 > at30 * 1.15 for _, at30, at60 in table), "the original must fire faster at 60"
        for _ in range(2000):
            seconds, part = rng.uniform(0, 4), rng.random()
            rig.mem[:0x1448] = bytes(0x1448)
            rig.set(0x1dc, "f", seconds), rig.set(0x65c, "f", part)
            console = struct.unpack_from("<ii", rig.run(1, "original", Case(0, 30, 0, -1, 0, 30))[2], OUT)
            for tps in (30, 60, 120):
                got = struct.unpack_from("<ii", rig.run(1, 1, Case(0, tps, 0, -1, 0, tps))[2], OUT)
                # (t * 30 may round to the next whole tick where t * 120 / 4 doesn't: allow those)
                exact = [math.isclose(x, round(x), abs_tol=1e-4) for x in (seconds * 30, seconds * (1 - part) * 30)]
                for i in range(2):
                    assert got[i] * 30 == console[i] * tps or exact[i], (seconds, part, tps, got, console)
        print(f"enhanced weapon_barrel: {CASES} cases of each function as the original at 30; shots a second "
              "(tuned: the original at 30, at 60): " + ", ".join(f"{r:g}: {a:g}, {b:g}" for r, a, b in table), flush=True)


if __name__ == "__main__":
    main(sys.argv[1])
