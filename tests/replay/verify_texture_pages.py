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

FUNCTIONS = [("ps4-0133", "007e5990", "strip_texture_build"),
             ("ps4-0133", "007d3ba0", "tag_texture_size"), ("ps4-0133", "007d3cb0", "tag_texture_create"),
             ("ps4-0133", "007d3350", "texture_page_size"), ("ps4-0133", "007d32b0", "texture_page_create")]
HOOKS = [0x7e3c40, 0xf7dab0, 0xf859b0, 0xf83530, 0xf841b0, 0x0cdf40, 0x0ce4b0, 0x0b4a60, 0x12aa7c0, 0xf839a0]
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
            # 007e5990, and the enhanced functions (P0086, P0093): what the native renderer is told, and nothing else done.
            orig_strip = C.CFUNCTYPE(C.c_uint8, C.c_void_p, C.c_int32, C.c_void_p)(mem.addr + 0x7e5990)
            lib.strip.argtypes = [C.c_int, C.c_int32, C.c_void_p]
            lib.enhanced_size.restype = lib.probe_object.restype = C.c_uint64
            P = lambda a: 0x100000000 + a
            described = 0
            for case in range(CASES):
                seed, tag = rng.getrandbits(64), C.c_uint32(rng.randrange(4) << 13 | rng.randrange(0x30))
                bytes_ = rng.choice((0x18080, 0x80, 0x5000, rng.randrange(0x81, 0x30000)))
                results = []
                for side in range(3):
                    lib.probe_case(seed, args)
                    r = orig_strip(lib.probe_mem() + 0xA000, bytes_, C.byref(tag)) if side == 0 else lib.strip(side - 1, bytes_, C.byref(tag))
                    n = lib.probe_log(log)
                    results.append((r & 0xFF, list(log[:n]), bytes(probe)))
                if results[0] != results[1]: raise AssertionError(("strip", case, results[0][:2], results[1][:2]))
                lib.probe_case(seed, args)
                before, at = bytearray(probe), lib.probe_object(tag.value)
                before[at:at + 32] = bytes(32)
                told = [8, P(at), tag.value, 0x800001, 0xC00, 0x20, 1]
                rows = [13, P(at), P(0xA080), 0xC00, 0xC00, min((bytes_ - 0x80) // 0xC00, 0x20)]
                if results[2][1] not in (told, told + rows) or results[2][2] != bytes(before):
                    raise AssertionError(("strip enhanced", case, [hex(x) for x in results[2][1]]))
                # the size and the texture made
                lib.probe_case(seed, args)
                a = [int(x) for x in args]
                valid = a[4] and a[5] and a[1] & 8
                size = lib.enhanced_size(args)
                asked = list(log[:lib.probe_log(log)])
                if (not valid and (size or asked)) or (valid and (asked[:2] != [1, a[2]] or asked[2] != 9 or asked[4:] != [a[4], a[5], a[3]])):
                    raise AssertionError(("size enhanced", case, a, asked, size))
                lib.probe_case(seed, args)
                before = bytearray(probe)
                tag_ = lib.recon_create_enhanced(args) & 0xFFFFFFFF
                told = list(log[:lib.probe_log(log)])
                want = [] if not valid else asked if not size else asked + ([6, 1, 0, 0, 0, 1, 1] if a[6] else [6, 1, size, 1, 0, 1, 1])
                if tag_ != 0xFFFFFFFF:
                    at = lib.probe_object(tag_)
                    before[at:at + 32] = bytes(32)
                    want = want + [8, P(at), tag_, asked[3], a[4], a[5], a[3], 7, tag_]
                    described += 1
                if told != want or bytes(probe) != bytes(before) or (tag_ != 0xFFFFFFFF and not size):
                    raise AssertionError(("create enhanced", case, a, [hex(x) for x in told], [hex(x) for x in want]))
            print(f"strip_texture_build: {CASES} cases identical", flush=True)
            print(f"tag_texture_size, tag_texture_create, strip_texture_build (enhanced): {CASES} cases each, {described} textures "
                  "made natively, no description built", flush=True)


if __name__ == "__main__":
    main(sys.argv[1])
