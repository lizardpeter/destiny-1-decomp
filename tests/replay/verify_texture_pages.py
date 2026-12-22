"""engine/gfx/texture_pages.cpp (tag_texture_size 007d3ba0, tag_texture_create 007d3cb0, texture_page_size 007d3350,
texture_page_create 007d32b0) against the original (native replay, replay.py).

The tag table (01a238a0) points at probe data; the console library's format conversion, format check, tile mode,
texture description and base address, and the tag allocator and publish, are hooked to recorders
(tests/replay/texture_pages_probe.cpp) that sometimes fail. Each case picks the dimension, flags (bit 3 sometimes
clear), engine format, mips, size (sometimes 0), memory (sometimes 0) and page kind. Both sides must make the same
calls, return the same value and leave the same memory.
"""
import ctypes as C
import random
import struct
import sys

import replay

FUNCTIONS = [("ps4-0133", "007d3ba0", "tag_texture_size"), ("ps4-0133", "007d3cb0", "tag_texture_create"),
             ("ps4-0133", "007d3350", "texture_page_size"), ("ps4-0133", "007d32b0", "texture_page_create")]
HOOKS = [0x7e3c40, 0xf7dab0, 0xf859b0, 0xf83530, 0xf841b0, 0x0cdf40, 0x0ce4b0]
CASES = 5000


def hook(mem, va, target):
    mem[va:va + 12] = b"\x48\xb8" + struct.pack("<Q", target) + b"\xff\xe0"


def main(eboot):
    with replay.tempdir() as tmp:
        lib = replay.build("texture_pages_probe.cpp", tmp, ["evil/shared/engine/source/engine/gfx/texture_pages.cpp",
                                                           "../enhanced/evil/shared/engine/source/engine/gfx/texture_pages.cpp"])
        for f in ("probe_hook", "probe_mem", "probe_mem_size", "probe_tag_cell", "recon_size", "recon_page_size"):
            getattr(lib, f).restype = C.c_uint64
        lib.probe_hook.argtypes = [C.c_int]
        lib.probe_case.argtypes = [C.c_uint64, C.c_void_p]
        lib.probe_log.restype = C.c_uint32
        for f in ("recon_size", "recon_create", "recon_page_size", "recon_page_create", "recon_create_enhanced"):
            getattr(lib, f).argtypes = [C.c_void_p]
            getattr(lib, f).restype = C.c_uint32 if "create" in f else C.c_uint64
        with replay.map_image(eboot) as mem:
            for i, va in enumerate(HOOKS):
                hook(mem, va, lib.probe_hook(i))
            guard = C.c_uint64(0x5151)
            struct.pack_into("<Q", mem.view, 0x01a1f100, C.addressof(guard))
            struct.pack_into("<Q", mem.view, 0x01a238a0, lib.probe_tag_cell())
            u64, i32, u16, u8 = C.c_uint64, C.c_int32, C.c_uint16, C.c_uint8
            size = C.CFUNCTYPE(u64, i32, u64, u64, C.c_uint32, u64, u8, u16, u16)(mem.addr + 0x7d3ba0)
            create = C.CFUNCTYPE(C.c_uint32, i32, u64, u64, C.c_uint32, u64, u8, u16, u16, u64)(mem.addr + 0x7d3cb0)
            page_size = C.CFUNCTYPE(u64, i32, u16, u16, u8)(mem.addr + 0x7d3350)
            page_create = C.CFUNCTYPE(C.c_uint32, i32, u16, u16, u8, u64)(mem.addr + 0x7d32b0)
            probe = (C.c_uint8 * lib.probe_mem_size()).from_address(lib.probe_mem())
            log = (C.c_uint64 * 4096)()
            args = (C.c_int64 * 8)()
            rng = random.Random(77)
            made = 0
            for case in range(CASES):
                seed, which = rng.getrandbits(64), case % 4
                results = []
                for side in ("orig", "recon"):
                    lib.probe_case(seed, args)
                    a = [int(x) for x in args]
                    if side == "orig":
                        if which == 0: r = size(a[0], a[1] & (2**64 - 1), 3, a[2], 0, a[3], a[4], a[5])
                        elif which == 1: r = create(a[0], a[1] & (2**64 - 1), 3, a[2], 0, a[3], a[4], a[5], a[6] & (2**64 - 1))
                        elif which == 2: r = page_size(a[7], a[4], a[5], a[3])
                        else: r = page_create(a[7], a[4], a[5], a[3], a[6] & (2**64 - 1))
                    else:
                        r = (lib.recon_size, lib.recon_create, lib.recon_page_size, lib.recon_page_create)[which](args)
                    if which in (1, 3): r &= 0xFFFFFFFF
                    n = lib.probe_log(log)
                    results.append((r, list(log[:n]), bytes(probe)))
                if results[0] != results[1]:
                    (ra, la, ma), (rb, lb, mb) = results
                    raise AssertionError((case, which, a, hex(ra), hex(rb), [hex(x) for x in la][:40],
                                          [hex(x) for x in lb][:40], [hex(i) for i in range(len(ma)) if ma[i] != mb[i]][:8]))
                made += which in (1, 3) and results[0][0] != 0xFFFFFFFF
            print(f"tag_texture_size, tag_texture_create, texture_page_size, texture_page_create: {CASES} cases identical "
                  f"({made} textures made)", flush=True)
            # P0086: the enhanced create does what the original does, then describes the texture it made to the native
            # renderer: the tag's object, the tag, the format's data format (converted again) and the given size and mips
            described = 0
            for case in range(CASES):
                seed = rng.getrandbits(64)
                results = []
                for side in ("orig", "enhanced"):
                    lib.probe_case(seed, args)
                    a = [int(x) for x in args]
                    if side == "orig": r = create(a[0], a[1] & (2**64 - 1), 3, a[2], 0, a[3], a[4], a[5], a[6] & (2**64 - 1))
                    else: r = lib.recon_create_enhanced(args)
                    n = lib.probe_log(log)
                    results.append((r, list(log[:n]), bytes(probe)))
                (ra, la, ma), (rb, lb, mb) = results
                native = lb[len(la):]
                if ra != rb or lb[:len(la)] != la or ma != mb or bool(native) != (ra != 0xFFFFFFFF):
                    raise AssertionError(("enhanced", case, a, hex(ra), hex(rb), [hex(x) for x in la], [hex(x) for x in lb]))
                if not native: continue
                # (the object: where the original built the description)
                build = max(i for i in range(len(la) - 10) if la[i] == 4 and la[i + 2:i + 6] == [a[4], a[5], 1, a[3]] and la[i + 1] > 1)
                if native[:2] != [1, a[2]] or native[2] != 8 or native[3] != la[build + 1] or native[4] != ra or \
                        native[6:] != [a[4], a[5], a[3]]:
                    raise AssertionError(("enhanced: description", case, a, [hex(x) for x in native]))
                described += 1
            print(f"tag_texture_create (enhanced): {CASES} cases as the original, {described} textures described natively", flush=True)


if __name__ == "__main__":
    main(sys.argv[1])
