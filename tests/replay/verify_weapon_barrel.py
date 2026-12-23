"""omaha/weapons/weapon_barrel.cpp against the original (native replay, replay.py): 006feef0, whether a weapon may
fire its next shot, and 007007c0, the ticks of the recovery after a burst.

Every callee is hooked to a recorder and the tag table (01a238a0) points at probe data. Each case randomises the
barrel's fields, the rate of fire, the tick rate (slow motion's too), the time and the mode. Both sides must make
the same calls with the same arguments, return the same and leave the same memory.
"""
import ctypes as C
import random
import struct
import sys

import replay

FUNCTIONS = [("ps4-0133", "006feef0", "weapon_barrel_can_fire"),
             ("ps4-0133", "007007c0", "weapon_barrel_recovery_ticks")]
HOOKS = [0x700480, 0x591bf0, 0x5916f0, 0x7068d0, 0x6f8400, 0x6f7a70, 0x591c60, 0x9067e0]
CASES = 40000
RATES = (0.0, 0.00009, 0.0001, 1.0, 2.5, 5.0, 7.5, 9.999999, 10.0, 12.0, 15.0, 20.0, 30.0, 40.0, -1.0, float("nan"))
OUT = 0x1800  # where the outputs go in the probe's memory


class Case(C.Structure):
    _fields_ = [("rate", C.c_float), ("ticks_per_second", C.c_int32), ("now", C.c_int32), ("user", C.c_int32),
                ("no_wait", C.c_int32), ("tick_rate", C.c_int32)]


class Rig:
    """The probe, the image with its callees hooked, and both sides of the two functions."""

    def __init__(self, tmp, mem):
        self.lib = lib = replay.build("weapon_barrel_probe.cpp", tmp,
                                      ["evil/shared/engine/source/omaha/weapons/weapon_barrel.cpp",
                                       "../enhanced/evil/shared/engine/source/omaha/weapons/weapon_barrel.cpp"])
        lib.probe_hook.restype = lib.probe_mem.restype = lib.probe_table_ptr.restype = C.c_uint64
        lib.can_fire.argtypes = lib.recovery.argtypes = [C.c_int, C.c_void_p, C.c_void_p, C.c_void_p]
        for i, va in enumerate(HOOKS):
            mem[va:va + 12] = b"\x48\xb8" + struct.pack("<Q", lib.probe_hook(i)) + b"\xff\xe0"
        struct.pack_into("<Q", mem.view, 0x01a238a0, lib.probe_table_ptr())
        self.base = lib.probe_mem()
        self.mem = (C.c_uint8 * 0x3000).from_address(self.base)
        # the tag table: one pool, stride 0x100, no header mask
        struct.pack_into("<Q", self.mem, 0x2010, self.base + 0x2400)
        struct.pack_into("<ii", self.mem, 0x2030, 0x100, 0)
        self.orig = (C.CFUNCTYPE(C.c_uint32, C.c_void_p, C.c_void_p, C.c_void_p)(mem.addr + 0x6feef0),
                     C.CFUNCTYPE(None, C.c_void_p, C.c_void_p, C.c_void_p)(mem.addr + 0x7007c0))
        self.log = (C.c_uint64 * 64)()

    def set(self, off, fmt, v):
        struct.pack_into("<" + fmt, self.mem, off, v)

    def run(self, which, side, case):
        """which: 0 can_fire, 1 recovery; side: "original", 0 (faithful) or 1 (enhanced) -> result, calls, memory"""
        self.set(OUT, "q", 0x5555555555555555)
        self.lib.probe_case(C.byref(case))
        args = (self.base, self.base + OUT, self.base + OUT + 4)
        r = self.orig[which](*args) if side == "original" else (self.lib.recovery if which else self.lib.can_fire)(side, *args)
        n = self.lib.probe_log(self.log)
        return (0 if which else r & 0xff), list(self.log[:n]), bytes(self.mem)


def random_case(rng, rig):
    """Random barrel fields; returns the callees' values. The original's rate and its nominal rate, 30."""
    rig.mem[:0x1448] = rng.randbytes(0x1448)
    for mode in (0, 0x30):
        rig.set(0x1dc + mode, "f", rng.choice((0.0, 0.1, 0.2, 1 / 3, rng.uniform(0, 3))))
        rig.set(0x53c + mode, "f", rng.choice((0.0, 1.0, 3.0, 3.9, 5.0)))
        rig.set(0x59c + mode, "f", rng.choice((0.0, 1.0, 3.0, 5.5, 8.0)))
        rig.set(0x65c + mode, "f", rng.choice((0.0, 0.5, 1.0, rng.random())))
    now = rng.randrange(0, 1 << 20)
    rig.set(0x1434, "i", rng.choice((-1, now - rng.randrange(0, 40), now - rng.randrange(0, 5))))
    rig.set(0x1440, "i", rng.randrange(0, 9))
    rig.set(0xcd8, "B", rng.choice((0, 1, 4, 0xfb, 0xff)))
    for i in range(3):
        rig.set(0x2400 + i * 0x100 + 0x88, "f", rng.choice((0.0, 0.5, 0.50001, 1.0)))
    return Case(rng.choice(RATES + (rng.uniform(0.1, 45),)), rng.choice((30, 30, 30, 60, 100, 300)), now,
                rng.choice((-1, 0, 1, 2)), rng.randrange(8) == 0, 30)


def main(eboot):
    with replay.tempdir() as tmp, replay.map_image(eboot) as mem:
        rig, rng, fired = Rig(tmp, mem), random.Random(17), 0
        for n in range(CASES):
            case = random_case(rng, rig)
            for which in (0, 1):
                a, b = rig.run(which, "original", case), rig.run(which, 0, case)
                assert a == b, (FUNCTIONS[which][2], n, case.rate, a[:2], b[:2])
                fired += a[0] if which == 0 else 0
        print(f"weapon_barrel: {CASES} cases of each function identical ({fired} may fire)", flush=True)


if __name__ == "__main__":
    main(sys.argv[1])
