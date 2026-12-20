"""engine/tag/tag_resource_event.cpp (tag_resource_event, 000cb940) against the original (native replay, replay.py).

The tag table (01a238a0) points at probe data; the mip-handle functions it calls (000de510, 000e0290, 000de3b0,
000e01e0, 000de2a0, 000de470, 000de960) are recorders, and the graphics bind callback (0254ee38) one more. Each
case reports a random tag with a random kind (0 to 10) while the tag system is or isn't shutting down
(018dac11); both sides must make the same calls with the same arguments and return the same.
"""
import ctypes as C
import random
import struct
import sys

import replay

FUNCTIONS = [("ps4-0133", "000cb940", "tag_resource_event")]
# (and its enhanced override, P0071: the same calls, the high mips' bind and the mip handles' apply inside a native pair)
HOOKS = [0x0de510, 0x0e0290, 0x0de3b0, 0x0e01e0, 0x0de2a0, 0x0de470, 0x0de960]
CASES = 20000


def main(eboot):
    with replay.tempdir() as tmp:
        lib = replay.build("tag_resource_event_probe.cpp", tmp, ["evil/shared/engine/source/engine/tag/tag_resource_event.cpp",
                                                                  "../enhanced/evil/shared/engine/source/engine/tag/tag_resource_event.cpp"])
        for f in ("probe_hook", "probe_mem", "probe_mem_size", "probe_tag_cell", "recon", "recon_enhanced"):
            getattr(lib, f).restype = C.c_uint64
        lib.probe_hook.argtypes = [C.c_int]
        lib.probe_case.argtypes = [C.c_uint64]
        lib.probe_case.restype = C.c_uint32
        lib.probe_log.restype = C.c_uint32
        lib.recon.argtypes = lib.recon_enhanced.argtypes = [C.c_int32, C.c_uint32]
        with replay.map_image(eboot) as mem:
            for i, va in enumerate(HOOKS):
                mem[va:va + 12] = b"\x48\xb8" + struct.pack("<Q", lib.probe_hook(i)) + b"\xff\xe0"
            struct.pack_into("<Q", mem.view, 0x0254ee38, lib.probe_hook(7))
            struct.pack_into("<Q", mem.view, 0x01a238a0, lib.probe_tag_cell())
            orig = C.CFUNCTYPE(C.c_uint64, C.c_int32, C.c_uint32)(mem.addr + 0xcb940)
            probe = (C.c_uint8 * lib.probe_mem_size()).from_address(lib.probe_mem())
            log = (C.c_uint64 * 1024)()
            rng = random.Random(71)
            binds = paired = 0
            for case in range(CASES):
                seed, kind = rng.getrandbits(64), rng.randrange(0, 11)
                mem.view[0x018dac11] = 1 if rng.random() < 0.1 else 0
                results = []
                for side in ("orig", "recon"):
                    tag = lib.probe_case(seed)
                    r = orig(kind, tag) if side == "orig" else lib.recon(kind, tag)
                    n = lib.probe_log(log)
                    results.append((r, list(log[:n]), bytes(probe)))
                if results[0] != results[1]:
                    (ra, la, ma), (rb, lb, mb) = results
                    raise AssertionError((case, kind, hex(ra), hex(rb), [hex(x) for x in la], [hex(x) for x in lb],
                                          [hex(i) for i in range(len(ma)) if ma[i] != mb[i]][:8]))
                # P0071: the enhanced function makes the same calls, with the high-mip bind and the mip handles'
                # apply (000e01e0, logged 4) between the native pair markers, and nothing else between them
                tag = lib.probe_case(seed)
                r = lib.recon_enhanced(kind, tag)
                n = lib.probe_log(log)
                enhanced = list(log[:n])
                plain = [x for x in enhanced if x not in (0x90000, 0xA0000)]
                faithful = results[0][1]
                if (r, plain, bytes(probe)) != results[0] or enhanced.count(0x90000) != enhanced.count(0xA0000):
                    raise AssertionError(("enhanced", case, kind, [hex(x) for x in faithful], [hex(x) for x in enhanced]))
                if 0x90000 in enhanced:
                    inner = enhanced[enhanced.index(0x90000) + 1:enhanced.index(0xA0000)]
                    if inner[0] != 8 or inner[4] != 4 or len(inner) != 8:
                        raise AssertionError(("enhanced pair", case, [hex(x) for x in enhanced]))
                    paired += 1
                binds += 8 in faithful
            print(f"tag_resource_event: {CASES} cases identical, the enhanced one too (mip handles applied in a native pair: {paired})", flush=True)


if __name__ == "__main__":
    main(sys.argv[1])
