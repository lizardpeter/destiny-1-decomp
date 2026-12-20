"""engine/gfx/resource_callbacks.cpp (the resource bind and re-point callbacks and their leaves) against the
original (native replay, replay.py).

The tag table (01a238a0) points at probe data: four pools of resource objects with random contents, two of them
resolving an element less its header (one element to a null object). What the leaves call is hooked to recorders
(tests/replay/resource_callbacks_probe.cpp). Each leaf case binds a random address (sometimes 0) through a
random handle (sometimes -1, sometimes a null object's); both sides must return the same, make the same calls
and leave the same memory. Then the leaves themselves are hooked, and the two dispatchers are run for every type
from 0 to 19: both sides must call the same leaf with the same arguments and return what it returned.
"""
import ctypes as C
import random
import struct
import sys

import replay

FUNCTIONS = [("ps4-0133", "007d2fe0", "gfx_resource_release"), ("ps4-0133", "007d43e0", "texture_release"),
             ("ps4-0133", "007d4480", "gfx_texture_set_resident_mips"), ("ps4-0133", "007d5520", "texture_resident"),
             ("ps4-0133", "007d55c0", "resource_flags"),
             ("ps4-0133", "007d2e80", "gfx_resource_bind"), ("ps4-0133", "007d3160", "gfx_resource_rebind"),
             ("ps4-0133", "007d4d40", "texture_bind"), ("ps4-0133", "007d4840", "texture_rebind"),
             ("ps4-0133", "007d4c30", "vertex_buffer_bind"), ("ps4-0133", "007d4720", "vertex_buffer_rebind"),
             ("ps4-0133", "007d4cb0", "index_buffer_bind"), ("ps4-0133", "007d47b0", "index_buffer_rebind"),
             ("ps4-0133", "007d4da0", "buffer_bind"), ("ps4-0133", "007d4b90", "pixel_shader_bind"),
             ("ps4-0133", "007d48c0", "vertex_shader_bind"), ("ps4-0133", "007d4ab0", "geometry_shader_bind"),
             ("ps4-0133", "007d4aa0", "geometry_shader_rebind"), ("ps4-0133", "007d4970", "shader_bind_11"),
             ("ps4-0133", "007d49f0", "shader_bind_12")]
CALLEES = [0x7d59f0, 0x7d61a0, 0x7d64a0, 0x162b80, 0x7d27d0, 0x0781e0, 0xf7d050]
# (va, the type its cases use)
LEAVES = [(0x7d4d40, 1), (0x7d4840, 2), (0x7d4c30, 4), (0x7d4720, 4), (0x7d4cb0, 6), (0x7d47b0, 6), (0x7d4da0, 7),
          (0x7d4b90, 8), (0x7d48c0, 9), (0x7d4ab0, 10), (0x7d4aa0, 10), (0x7d4970, 11), (0x7d49f0, 12)]
DISPATCH_HOOKS = [va for va, _ in LEAVES] + [0x001f70, 0x073d50]  # (probe hooks 7.. in this order)
MIP_CALLEES = [0xf82e30, 0xf841f0, 0xf841d0, 0xf846b0, 0xf84620, 0xf84690, 0xf83530, 0xf83ab0, 0xf841b0, 0xf84640, 0x057e60]
CASES = 4000


def hook(mem, va, target):
    mem[va:va + 12] = b"\x48\xb8" + struct.pack("<Q", target) + b"\xff\xe0"


def main(eboot):
    with replay.tempdir() as tmp:
        lib = replay.build("resource_callbacks_probe.cpp", tmp, ["evil/shared/engine/source/engine/gfx/resource_callbacks.cpp",
                                                                  "../enhanced/evil/shared/engine/source/engine/gfx/resource_callbacks.cpp"],
                           trap_native=True)
        for f in ("probe_hook", "probe_mem", "probe_mem_size", "probe_tag_cell"):
            getattr(lib, f).restype = C.c_uint64
        lib.probe_hook.argtypes = [C.c_int]
        lib.probe_case.argtypes = [C.c_uint64, C.c_uint32]
        lib.probe_case.restype = C.c_uint32
        lib.probe_log.restype = C.c_uint32
        lib.recon_leaf.argtypes = [C.c_uint32, C.c_uint32, C.c_uint64]
        lib.recon_leaf.restype = C.c_bool
        lib.recon_dispatch.argtypes = [C.c_uint32, C.c_uint32, C.c_uint32, C.c_uint64]
        lib.recon_enhanced.argtypes = [C.c_uint32, C.c_uint32, C.c_uint32, C.c_uint64]
        lib.recon_enhanced.restype = C.c_bool
        lib.recon_mips.argtypes = [C.c_uint32, C.c_uint32, C.c_uint32, C.c_uint64, C.c_uint64]
        lib.recon_mips.restype = C.c_uint64
        lib.recon_mips_enhanced.argtypes = [C.c_uint32, C.c_uint32, C.c_uint64, C.c_uint64]
        lib.recon_mips_enhanced.restype = C.c_uint64
        lib.recon_dispatch.restype = C.c_bool
        with replay.map_image(eboot) as mem:
            for i, va in enumerate(CALLEES):
                hook(mem, va, lib.probe_hook(i))
            struct.pack_into("<Q", mem.view, 0x01a238a0, lib.probe_tag_cell())
            probe = (C.c_uint8 * lib.probe_mem_size()).from_address(lib.probe_mem())
            log = (C.c_uint64 * 4096)()
            rng = random.Random(70)

            def compare(what, case, run, seed, typ):
                results = []
                for side in ("orig", "recon"):
                    h = lib.probe_case(seed, typ)
                    r = run(side, h)
                    n = lib.probe_log(log)
                    results.append((bool(r), list(log[:n]), bytes(probe)))
                if results[0] != results[1]:
                    (ra, la, ma), (rb, lb, mb) = results
                    raise AssertionError((what, case, ra, rb, [hex(x) for x in la][:24], [hex(x) for x in lb][:24],
                                          [hex(i) for i in range(len(ma)) if ma[i] != mb[i]][:8]))
                return results[0][0]

            for i, (va, typ) in enumerate(LEAVES):
                orig = C.CFUNCTYPE(C.c_uint8, C.c_uint32, C.c_uint64)(mem.addr + va)
                bound = 0
                for case in range(CASES):
                    seed = rng.getrandbits(64)
                    address = 0 if rng.random() < 0.1 else rng.getrandbits(48)
                    bound += compare(hex(va), case, lambda side, h: orig(h, address) & 1 if side == "orig"
                                     else lib.recon_leaf(i, h, address), seed, typ)
                print(f"{va:08x}: {CASES} cases identical ({bound} bound)", flush=True)
            # the mip and release callbacks: gfx_texture_set_resident_mips first, then (it recorded) the three that call or sit beside
            # it, then (texture_release recorded) the release callback
            for i, va in enumerate(MIP_CALLEES):
                hook(mem, va, lib.probe_hook(23 + i))
            U, Q = C.c_uint32, C.c_uint64
            for stage, (i, va, argt, ret) in enumerate([(0, 0x7d4480, [U, Q, Q], None), (1, 0x7d43e0, [U], None),
                                                        (2, 0x7d5520, [U], C.c_uint8), (3, 0x7d55c0, [U, C.c_void_p, C.c_void_p], None),
                                                        (4, 0x7d2fe0, [U, U], None)]):
                if va == 0x7d43e0: hook(mem, 0x7d4480, lib.probe_hook(34))
                if va == 0x7d2fe0: hook(mem, 0x7d43e0, lib.probe_hook(35))
                orig = C.CFUNCTYPE(ret, *argt)(mem.addr + va)
                for case in range(CASES):
                    seed, typ = rng.getrandbits(64), rng.randrange(0, 20)
                    low, high = rng.getrandbits(48), (0 if rng.random() < 0.5 else rng.getrandbits(48))
                    results = []
                    for side in ("orig", "recon"):
                        h = lib.probe_case(seed, 1)
                        if i == 3: h = rng.getrandbits(32) if side == "orig" else h_flags
                        if i == 4 and rng.random() < 0.05 and side == "orig": h = 0xFFFFFFFF
                        if side == "orig":
                            h_flags = h
                            if i == 0: r = orig(h, low, high) or 0
                            elif i in (1, 4): r = (orig(h) if i == 1 else orig(typ, h_flags := h)) or 0
                            elif i == 2: r = orig(h) & 1
                            else:
                                a, b = C.c_uint32(0x5A5A5A5A), C.c_uint32(0xA5A5A5A5)
                                orig(h, C.byref(a), C.byref(b))
                                r = a.value << 32 | b.value
                        else:
                            r = lib.recon_mips(i, typ, h_flags if i in (3, 4) else h, low, high)
                            if i == 2: r &= 1
                        n = lib.probe_log(log)
                        results.append((r, list(log[:n]), bytes(probe)))
                    if results[0] != results[1]:
                        (ra, la, ma), (rb, lb, mb) = results
                        raise AssertionError((hex(va), case, ra, rb, [hex(x) for x in la][:30], [hex(x) for x in lb][:30],
                                              [hex(i) for i in range(len(ma)) if ma[i] != mb[i]][:8]))
                print(f"{va:08x}: {CASES} cases identical", flush=True)
            # P0073: the enhanced mip callback, release and residency test go to the native texture, no T# built
            for i in range(3):
                for case in range(CASES):
                    seed = rng.getrandbits(64)
                    low, high = rng.getrandbits(48), (0 if rng.random() < 0.5 else rng.getrandbits(48))
                    h = lib.probe_case(seed, 1)
                    before = bytes(probe)
                    r = lib.recon_mips_enhanced(i, h, low, high)
                    got = list(log[:lib.probe_log(log)])
                    if bytes(probe) != before:
                        raise AssertionError(("enhanced mips: T# touched", i, case, got))
                    if i == 0 and (len(got) != 5 or got[0] != 55 or got[2:] != [h, low, high]): raise AssertionError(("enhanced mips", case, got))
                    if i == 1:
                        if got[3:4] == [1] and got[4:] != [55, got[1], h, 0, 0] or got[3:4] == [0] and len(got) != 3:
                            raise AssertionError(("enhanced release", case, got))
                    if i == 2 and (len(got) != 3 or got[0] != 56 or r != got[2]): raise AssertionError(("enhanced resident", case, got))
                print(f"{('007d4480', '007d43e0', '007d5520')[i]} (enhanced): {CASES} cases to the native texture", flush=True)
            # P0073, the enhanced leaves against the faithful ones (which are compared with the original above)
            def entries(log):  # (the probe log's records, by their first value's length)
                sizes = {1: 2, 2: 3, 3: 3, 4: 4, 5: 5, 6: 3, 7: 3, 50: 5, 51: 5, 52: 6, 53: 1, 54: 1}
                out, k = [], 0
                while k < len(log):
                    n = sizes[log[k]]
                    out.append(tuple(log[k:k + n]))
                    k += n
                return out
            for i in (0, 1, 2, 3, 4, 5, 7, 8):
                va, typ = LEAVES[i]
                for case in range(CASES):
                    seed = rng.getrandbits(64)
                    address = 0 if rng.random() < 0.1 else rng.getrandbits(48)
                    h = lib.probe_case(seed, typ)
                    before = bytes(probe)
                    rf = lib.recon_leaf(i, h, address)
                    faithful, mf = entries(list(log[:lib.probe_log(log)])), bytes(probe)
                    lib.probe_case(seed, typ)
                    re = lib.recon_enhanced(i, 0, h, address)
                    enhanced, me = entries(list(log[:lib.probe_log(log)])), bytes(probe)
                    natives = [e for e in enhanced if e[0] >= 50]
                    if rf != re:
                        raise AssertionError(("enhanced", hex(va), case, rf, re))
                    if i <= 1:  # textures: the native texture in place of the T# base, the same checks
                        want = [e for e in faithful if e[0] != 2] + [(50, f[1], h, address, i) for f in faithful if f[0] == 2]
                        if sorted(enhanced) != sorted(want) or me != mf:
                            raise AssertionError(("enhanced texture", case, faithful, enhanced))
                    elif i <= 5:  # buffers: the faithful calls and writes, then the native buffer, published together
                        if [e for e in enhanced if e[0] < 50] != faithful or me != mf:
                            raise AssertionError(("enhanced buffer", case, faithful, enhanced))
                        want = [] if not rf else [(53,), (51, natives[1][1] if len(natives) > 1 else 0, h, int(i >= 4), i & 1), (54,)]
                        if natives != want or (rf and enhanced[-1] != (54,)):
                            raise AssertionError(("enhanced buffer native", case, enhanced))
                    else:  # shaders: the faithful checks, no address words written, the native shader
                        if me != before or [e for e in enhanced if e[0] < 50] != [e for e in faithful]:
                            raise AssertionError(("enhanced shader", case, faithful, enhanced))
                        if natives != ([(52, natives[0][1], h, address, int(i == 8), 0)] if rf else []):
                            raise AssertionError(("enhanced shader native", case, enhanced))
                print(f"{va:08x} (enhanced): {CASES} cases as the faithful leaf", flush=True)
            for i, va in enumerate(DISPATCH_HOOKS):
                hook(mem, va, lib.probe_hook(7 + i))
            for rebind, va in ((0, 0x7d2e80), (1, 0x7d3160)):
                orig = C.CFUNCTYPE(C.c_uint8, C.c_uint32, C.c_uint32, C.c_uint64)(mem.addr + va)
                for case in range(CASES):
                    seed, typ, address = rng.getrandbits(64), rng.randrange(0, 20), rng.getrandbits(48)
                    compare(hex(va), case, lambda side, h: orig(typ, h, address) & 1 if side == "orig"
                            else lib.recon_dispatch(rebind, typ, h, address), seed, 1)
                print(f"{va:08x}: {CASES} cases identical (types 0-19)", flush=True)
            # the enhanced re-point callback: the faithful one's leaf calls, but a shader's re-point to the native shader
            for case in range(CASES):
                seed, typ, address = rng.getrandbits(64), rng.randrange(0, 20), rng.getrandbits(48)
                h = lib.probe_case(seed, 9)
                rf = lib.recon_dispatch(1, typ, h, address)
                faithful, mf = list(log[:lib.probe_log(log)]), bytes(probe)
                lib.probe_case(seed, 9)
                re = lib.recon_enhanced(100, typ, h, address)
                enhanced = list(log[:lib.probe_log(log)])
                if typ in (8, 9):
                    if re and enhanced[-6:] != [52, enhanced[-5], h, address, typ == 9, 1] or not re and 52 in enhanced:
                        raise AssertionError(("enhanced rebind shader", case, typ, enhanced))
                elif (rf, faithful, mf) != (re, enhanced, bytes(probe)):
                    raise AssertionError(("enhanced rebind", case, typ, faithful, enhanced))
            print(f"007d3160 (enhanced): {CASES} cases as the faithful one, shaders' re-points native", flush=True)


if __name__ == "__main__":
    main(sys.argv[1])
