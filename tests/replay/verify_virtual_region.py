"""engine/memory/virtual_region.cpp (region_commit 000b4630, region_clear 000b4750, region_reserve 000b4780,
page_alloc 01279200, page_free 01279290) against the original (native replay, replay.py).

The console kernel's import stubs are patched to the probe's stand-in, whose answers come from the case's
seed: the original and the reconstruction must make the same kernel calls (logged), return the same and
leave the region the same, byte for byte. The enhanced overrides (P0063) are checked against the original
when every kernel call succeeds: the same region and result, with the PC's memory calls in place of the
kernel's; a commit into a region with no reservation is refused (B0211).
"""
import ctypes as C
import random
import struct
import sys

import replay

FUNCTIONS = [("ps4-0133", "000b4630", "region_commit"), ("ps4-0133", "000b4750", "region_clear"),
             ("ps4-0133", "000b4780", "region_reserve"), ("ps4-0133", "01279200", "page_alloc"),
             ("ps4-0133", "01279290", "page_free")]
CASES = 4000
GUARD = 0x01a1f100
# sceKernelGetDirectMemorySize, AllocateDirectMemory, MapDirectMemory, SetVirtualRangeName,
# ReserveVirtualRange, VirtualQuery, ReleaseDirectMemory (their stubs)
STUBS = [0x012aa880, 0x012aa890, 0x012aa8a0, 0x012ab140, 0x012ab150, 0x012aab60, 0x012aa8d0]
ADDR = {0: 0x0b4630, 1: 0x0b4750, 2: 0x0b4780, 3: 0x1279200, 4: 0x1279290}


def main(eboot):
    with replay.tempdir() as tmp:
        lib = replay.build("virtual_region_probe.cpp", tmp, ["evil/shared/engine/source/engine/memory/virtual_region.cpp",
                                                             "../enhanced/evil/shared/engine/source/engine/memory/virtual_region.cpp"])
        for f in ("probe_fn", "probe_region", "probe_log", "recon"):
            getattr(lib, f).restype = C.c_uint64
        lib.probe_fn.argtypes = [C.c_int]
        lib.probe_case.argtypes = [C.c_uint64, C.c_bool]
        lib.recon.argtypes = [C.c_int, C.c_uint64, C.c_uint64, C.c_uint64]
        with replay.map_image(eboot) as mem:
            for i, stub in enumerate(STUBS):
                mem[stub:stub + 12] = b"\x48\xb8" + struct.pack("<Q", lib.probe_fn(i)) + b"\xff\xe0"
            guard = C.c_uint64(0x5151)
            struct.pack_into("<Q", mem.view, GUARD, C.addressof(guard))
            ft = C.CFUNCTYPE(C.c_uint64, C.c_uint64, C.c_uint64, C.c_uint64, C.c_uint64)
            region = (C.c_uint8 * 0x30).from_address(lib.probe_region())
            region_ptr = lib.probe_region()

            def call_orig(which, a, b, c):
                f = ft(mem.addr + ADDR[which])
                if which == 0: return f(region_ptr, a, b, 0)
                if which == 1: return f(region_ptr, 0, 0, 0) and 0
                if which == 2: return f(a, b, c, region_ptr)
                if which == 3: return f(0, a, 0, 0)
                return f(0, a, 0, 0) and 0

            rng = random.Random(63)
            checked, checked_e = [0] * 5, [0] * 5
            for case in range(CASES):
                which = case % 5
                seed = rng.getrandbits(64)
                a = (rng.randrange(80) << 14) + rng.choice([0, 0, 1, 0x3fff]) if which in (0, 3) else rng.getrandbits(32) % 3
                if which == 2: a, b, c = rng.randrange(3), rng.randrange(1, 1 << 30), 0x1000 + rng.randrange(0x1000)
                elif which == 4: a, b, c = 0x500000000 + rng.randrange(1 << 30), 0, 0
                else: b, c = rng.randrange(2), 0
                for succeed in (False, True):
                    if succeed and which == 1: continue
                    results = []
                    for side in ("orig", "recon", "enhanced"):
                        if side == "enhanced" and not succeed: continue
                        lib.probe_case(seed, succeed)
                        if side == "orig": r = call_orig(which, a, b, c) or 0
                        elif side == "recon": r = lib.recon(which, a, b, c)
                        else: r = lib.recon(which + 4, a, b, c) if which else lib.recon(5, a, b, c)
                        results.append((r & 0xffffffffffffffff, bytes(region), lib.probe_log()))
                    if results[0] != results[1]:
                        raise AssertionError(("faithful", case, which, succeed, results[0][:2], results[1][:2]))
                    checked[which] += 1
                    if len(results) == 3:
                        o, e = results[0], results[2]
                        # (the PC's memory in place of the kernel: the same result and region; page_free has none)
                        # (a region whose reservation failed, base 0: the original commits at the bare offset as an
                        # address, the enhanced one refuses; B0211)
                        no_base = which == 0 and struct.unpack_from("<Q", o[1], 0x18)[0] == 0
                        if no_base:
                            if e[0] != 0: raise AssertionError(("enhanced commit without a reservation", case))
                        elif which != 4 and (o[0], o[1]) != (e[0], e[1]) and not (which == 3 and e[0] and o[0]):
                            raise AssertionError(("enhanced", case, which, o[:2], e[:2]))
                        checked_e[which] += 1
            print(f"virtual regions and pages: {CASES} cases, faithful identical {checked}, enhanced checked {checked_e}", flush=True)


if __name__ == "__main__":
    main(sys.argv[1])
