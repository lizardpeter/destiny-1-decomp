"""engine/gfx/render_target_records.cpp against the original (native replay, replay.py).

Every callee of the record fills (00819f20, 0081a330) and releases (008183e0, 00818620) is hooked to a
recorder (the target and T# builders write to the record as the originals do). Each case fills a record
(random id) with random bytes and chooses its flags (colour, depth, T#, a region allocation, a depth
stencil, slices), the format (code; kind 1 or not) and the table word the releases pass on. Both sides must
make the same calls with the same arguments, return the same value and leave the same record bytes.

The enhanced fills, slice selection, display record and read-back (P0028, P0089, P0090) are checked against what
they promise: the native calls state the record's own fields, the record keeps every byte the original leaves
outside its blocks and T#, and those hold the fill's name alone.
"""
import ctypes as C
import random
import struct
import sys

import replay

FUNCTIONS = [("ps4-0133", "00819f20", "render_target_fill"), ("ps4-0133", "0081a330", "render_target_fill_tsharp"),
             ("ps4-0133", "008183e0", "render_target_release"), ("ps4-0133", "00818620", "render_target_release_b"),
             ("ps4-0133", "00818890", "render_target_release_c"), ("ps4-0133", "008187e0", "render_target_allocate"),
             ("ps4-0133", "00818930", "render_target_allocate_b"),
             ("ps4-0133", "0081c4b0", "render_target_copy_tsharp_in"), ("ps4-0133", "00818db0", "render_target_copy_tsharp"),
             ("ps4-0133", "0081b130", "render_target_set_from_records"),
             ("ps4-0133", "00819d20", "render_target_memory"),
             ("ps4-0133", "0081b500", "render_target_display"), ("ps4-0133", "007dffc0", "render_target_read_back")]
HOOKS = [0x81a0e0, 0x819f80, 0xf7e4b0, 0xf83530, 0x079280, 0xf841b0, 0xf84200, 0x263ef0, 0xf83e80, 0xf839e0,
         0x81a480, 0x81c5a0, 0x81a2b0, 0x7e1510, 0x81a5a0, 0x81b830, 0x81bba0, 0x81be00, 0x81b920, 0x81bfe0]
SET_CLEAR = 0x8199c0  # (hooked for the target-set phase: index len(HOOKS) + len(CALLED))
# Hooked only for the allocations (phase 2): the fills and the release they call.
LATER = [0xf82690, 0x057e60, 0xf826f0, 0xc2e290, 0x7e0040]  # (the display record's and the read-back's callees)
MEMORY = [0x12aa7d0, 0x12aa7e0, 0xf7e540, 0xf7d730, 0xf82b00, 0xf82ad0, 0x81a0e0, 0x819f80]  # (00819d20's callees)
CALLED = [0x819f20, 0x81a330, 0x818890]
TABLE, RECORDS, RECORD = 0x026f2398, 0x026f23b0, 0xE0
CASES = 3000


def hook(mem, va, target):
    mem[va:va + 12] = b"\x48\xb8" + struct.pack("<Q", target) + b"\xff\xe0"


# 00819d20: the target's memory and pitch, the format table made or not yet. Enhanced (P0093): rows of the texels'
# bytes one after another, for every slice of a volume, in 0x100-byte units.
def memory(lib, mem, rng, log):
    for k, va in enumerate(MEMORY):
        hook(mem, va, lib.probe_hook(len(HOOKS) + len(CALLED) + 1 + len(LATER) + k))
    sig = [C.c_uint32] * 5 + [C.POINTER(C.c_uint32)]
    lib.target_memory.argtypes, lib.target_memory.restype = [C.c_int] + sig, C.c_uint64
    orig = C.CFUNCTYPE(C.c_uint64, *sig)(mem.addr + 0x819d20)
    texel = [1, 2, 4, 4, 4, 4, 4, 4, 4, 4, 8, 8, 16]
    codes = 0x02707d10
    for case in range(CASES):
        made, seed = rng.choice((0, 0, 1)), rng.getrandbits(64)
        table = bytes(rng.getrandbits(8) for _ in range(0x38)) + bytes([made])
        w, h, slices, kind, flags = rng.randrange(1, 4096), rng.randrange(1, 4096), rng.choice((0, 1, 1, 2, 32)), rng.randrange(13), rng.getrandbits(16)
        results = []
        for side in (orig, lambda *a: lib.target_memory(0, *a)):
            mem[codes:codes + 0x39] = table
            lib.probe_case(seed, mem.addr)
            pitch = C.c_uint32(9)
            r = side(w, h, slices, kind, flags, C.byref(pitch) if case % 5 else None)
            n = lib.probe_log(log)
            results.append((r, pitch.value, list(log[:n]), bytes(mem[codes:codes + 0x39])))
        if results[0] != results[1]: raise AssertionError(("memory", case, results))
        pitch = C.c_uint32(9)
        r = lib.target_memory(1, w, h, slices, kind, flags, C.byref(pitch) if case % 5 else None)
        size = w * texel[kind] * h * (slices if slices > 1 and kind not in (7, 8) else 1)
        if r != 0x100 << 32 | (size + 255) // 256 * 256 & 0xFFFFFFFF or pitch.value != (w * texel[kind] if case % 5 else 9):
            raise AssertionError(("enhanced memory", case, w, h, slices, kind, hex(r), pitch.value))
    print(f"render_target_memory: {CASES} cases identical; enhanced: {CASES}, by the texels alone", flush=True)


def enhanced(lib, mem, rng, log, name):
    lib.enhanced_fill.argtypes = [C.c_int, C.c_void_p, C.c_void_p]
    lib.enhanced_display.argtypes = [C.c_void_p]
    lib.probe_reference.restype = C.c_uint32
    fmt = (C.c_uint32 * 2)()
    device, globals_ = (C.c_uint8 * 0x3000)(), (C.c_uint8 * 0x400)()
    rec_va, named = RECORDS + RECORD, 0
    for case in range(CASES):
        body = bytearray(rng.getrandbits(8) for _ in range(RECORD))
        flags = rng.getrandbits(16) | rng.choice((0, 0x10000, 0x20000, 0x30000)) | rng.choice((0, 0x100000))
        struct.pack_into("<I", body, 0, flags)
        fmt[0], fmt[1] = rng.getrandbits(32), rng.choice((0, 1, 2))
        w, h, slices = struct.unpack_from("<HHH", body, 4)
        rid, = struct.unpack_from("<I", body, 0x14)
        address, cpu = struct.unpack_from("<QQ", body, 0x40)
        pitch, = struct.unpack_from("<I", body, 0xD8)
        depth = int(bool(flags & 0x100000))
        said = [rid, w, h, slices, depth, fmt[0], address]
        for which in range(4):
            mem[rec_va:rec_va + RECORD] = bytes(body)
            seed = rng.getrandbits(64)
            lib.probe_case(seed, mem.addr)
            ref = lib.probe_reference()
            mark = 0 if ref == 0xFFFFFFFF else 0xD2000000 | ref
            slice_ = rng.getrandbits(8)
            lib.enhanced_fill(which, mem.addr + rec_va, (C.addressof(fmt), C.addressof(fmt), slice_, 0x1234)[which])
            calls = list(log[:lib.probe_log(log)])
            expect = bytearray(body)
            if which == 0:
                want = [100] + said
                expect[2] |= 1
                if depth: expect[0x54:0x86] = struct.pack("<12IH", mark, 0, mark, mark, *([0] * 8), int(mark != 0))
                else: expect[0x88:0xB4] = struct.pack("<11I", mark, *([0] * 10))
            elif which == 1:
                want = [101] + said + [1 if fmt[1] == 1 else 0 if flags & 0x10000 else 2]
                expect[2] |= 2
                expect[0xB4:0xD4] = struct.pack("<8I", 0, 0, 0, 0x80000000 if mark else 0, 0, 0, 0, mark)
            elif which == 2: want = [103, rid, slice_]
            else:
                block, = struct.unpack_from("<I", body, 0x88)
                want = [104, 0x1234, block & 0xFFFFF if block >> 24 == 0xD2 else 0xFFFFFFFF, cpu, pitch]
            if calls != want or bytes(mem[rec_va:rec_va + RECORD]) != bytes(expect):
                raise AssertionError(("enhanced", which, case, calls, want))
            named += mark != 0
        # (the display record: the display's size, the engine's own descriptor and flags)
        head = bytes(rng.getrandbits(8) for _ in range(0x18 + 2 * RECORD))
        mem[TABLE:TABLE + len(head)] = head
        size, index = (rng.randrange(1, 8000), rng.randrange(1, 5000)), rng.randrange(3)
        lib.probe_display_device(device, globals_, size[0], size[1], index)
        struct.pack_into("<Q", mem.view, 0x026f77b8, C.addressof(device))
        lib.probe_case(rng.getrandbits(64), mem.addr)
        ref = lib.probe_reference()
        mark = 0 if ref == 0xFFFFFFFF else 0xD2000000 | ref
        lib.enhanced_display(mem.addr + TABLE)
        expect = bytearray(head)
        struct.pack_into("<I2H", expect, 0xF8, 0x38000, *size)
        struct.pack_into("<I", expect, 0x104, 2)
        expect[0x110:0x128] = bytes(name)
        struct.pack_into("<Q", expect, 0x138, 0)
        expect[0x180:0x1CC] = struct.pack("<11I8I", mark, *([0] * 10), 0, 0, 0, 0x80000000 if mark else 0, 0, 0, 0, mark)
        got = bytes(mem[TABLE:TABLE + len(head)])
        if list(log[:lib.probe_log(log)]) != [102, index, *size] or got != bytes(expect):
            raise AssertionError(("enhanced display", case, [hex(i) for i in range(len(got)) if got[i] != expect[i]][:8]))
    print(f"render target records (enhanced): {CASES} records filled, sampled, sliced, read back and made the display's", flush=True)


def main(eboot):
    with replay.tempdir() as tmp:
        lib = replay.build("render_target_records_probe.cpp", tmp, ["evil/shared/engine/source/engine/gfx/render_target_records.cpp",
                                                                     "../enhanced/evil/shared/engine/source/engine/gfx/render_target_records.cpp"])
        lib.probe_hook.restype = C.c_uint64
        lib.probe_case.argtypes = [C.c_uint64, C.c_uint64]
        lib.probe_log.restype = C.c_uint32
        lib.recon_fill.argtypes = lib.recon_fill_tsharp.argtypes = [C.c_void_p, C.c_void_p]
        lib.recon_release.argtypes = lib.recon_release_b.argtypes = [C.c_uint32]
        lib.recon_release.restype = lib.recon_release_b.restype = C.c_uint64
        lib.recon_release_c.argtypes = [C.c_uint32]
        lib.recon_copy_in.argtypes = [C.c_void_p, C.c_uint32]
        lib.recon_copy_in.restype = C.c_uint64
        lib.recon_copy.argtypes = [C.c_uint32]
        lib.recon_copy.restype = C.c_uint64
        lib.recon_set.argtypes = [C.c_void_p, C.c_void_p] + [C.c_uint32] * 5
        lib.recon_allocate.argtypes = [C.c_uint32, C.c_void_p]
        lib.recon_allocate_b.argtypes = [C.c_uint32, C.c_uint32, C.c_void_p]
        lib.recon_allocate.restype = lib.recon_allocate_b.restype = C.c_uint32
        with replay.map_image(eboot) as mem:
            for i, va in enumerate(HOOKS):
                hook(mem, va, lib.probe_hook(i))
            fill = C.CFUNCTYPE(None, C.c_void_p, C.c_void_p)
            rel = C.CFUNCTYPE(C.c_uint64, C.c_uint32)
            sides = {
                "fill": (fill(mem.addr + 0x819f20), lib.recon_fill),
                "fill_tsharp": (fill(mem.addr + 0x81a330), lib.recon_fill_tsharp),
                "release": (rel(mem.addr + 0x8183e0), lib.recon_release),
                "release_b": (rel(mem.addr + 0x818620), lib.recon_release_b),
            }
            fmt = (C.c_uint32 * 2)()
            log = (C.c_uint64 * 1024)()
            rng = random.Random(11)
            counts = {k: 0 for k in sides}
            for case in range(CASES):
                kind = rng.choice(list(sides))
                rid = rng.randrange(390)
                rec_va = RECORDS + rid * RECORD
                body = bytearray(rng.getrandbits(8) for _ in range(RECORD))
                flags = rng.getrandbits(16) | rng.choice((0, 0x10000, 0x20000, 0x30000)) | rng.choice((0, 0x100000))
                struct.pack_into("<I", body, 0, flags)
                struct.pack_into("<i", body, 0x10, rng.choice((-1, -1, rng.getrandbits(31))))
                struct.pack_into("<H", body, 0x08, rng.choice((0, 1, 2, 3, rng.getrandbits(16))))
                struct.pack_into("<H", body, 0x84, rng.choice((0, 0, 1, rng.getrandbits(16))))
                word = rng.getrandbits(64)
                fcode, fkind = rng.getrandbits(32), rng.choice((1, 1, 0, 2, rng.getrandbits(32)))
                seed = rng.getrandbits(64)
                results = []
                for side in sides[kind]:
                    mem[rec_va:rec_va + RECORD] = bytes(body)
                    struct.pack_into("<Q", mem.view, TABLE + 0x5420, word)
                    fmt[0], fmt[1] = fcode, fkind
                    lib.probe_case(seed, mem.addr)
                    if kind.startswith("fill"):
                        side(mem.addr + rec_va, C.addressof(fmt))
                        r = 0
                    else:
                        r = side(rid)
                    n = lib.probe_log(log)
                    results.append((r, list(log[:n]), bytes(mem[rec_va:rec_va + RECORD])))
                if results[0] != results[1]:
                    (ra, la, ma), (rb, lb, mb) = results
                    raise AssertionError((case, kind, hex(flags), "result", ra, rb, "log", [hex(x) for x in la], [hex(x) for x in lb],
                                          "record", [hex(i) for i in range(RECORD) if ma[i] != mb[i]][:8]))
                counts[kind] += 1
            # release_c (its callees hooked above), then the allocations with the fills and the
            # release they call hooked too.
            rel_v = C.CFUNCTYPE(None, C.c_uint32)
            alloc = C.CFUNCTYPE(C.c_uint32, C.c_uint32, C.c_void_p)
            alloc_b = C.CFUNCTYPE(C.c_uint32, C.c_uint32, C.c_uint32, C.c_void_p)
            desc = (C.c_uint8 * 0x40)()
            for phase in ("release_c", "allocate"):
                if phase == "allocate":
                    for k, va in enumerate(CALLED):
                        hook(mem, va, lib.probe_hook(len(HOOKS) + k))
                    kinds = {"allocate": (alloc(mem.addr + 0x8187e0), lib.recon_allocate),
                             "allocate_b": (alloc_b(mem.addr + 0x818930), lib.recon_allocate_b)}
                else:
                    kinds = {"release_c": (rel_v(mem.addr + 0x818890), lib.recon_release_c)}
                for case in range(CASES // 2):
                    kind = rng.choice(list(kinds))
                    rid = rng.randrange(390)
                    body = bytearray(rng.getrandbits(8) for _ in range(RECORD))
                    struct.pack_into("<I", body, 0, rng.getrandbits(16) | rng.choice((0, 0x10000, 0x20000, 0x30000)))
                    struct.pack_into("<i", body, 0x10, rng.choice((-1, rng.getrandbits(31))))
                    dbytes = bytes(rng.getrandbits(8) for _ in range(0x40))
                    args = (rng.getrandbits(32), rng.getrandbits(32))
                    seed = rng.getrandbits(64)
                    results = []
                    for side in kinds[kind]:
                        mem[RECORDS + rid * RECORD:RECORDS + (rid + 1) * RECORD] = bytes(body)
                        C.memmove(desc, dbytes, 0x40)
                        lib.probe_case(seed, mem.addr)
                        if kind == "release_c":
                            side(rid); r = 0
                        elif kind == "allocate":
                            r = side(args[0], C.addressof(desc))
                        else:
                            r = side(args[0], args[1], C.addressof(desc))
                        n = lib.probe_log(log)
                        entries = [x - C.addressof(desc) if C.addressof(desc) <= x < C.addressof(desc) + 0x40 else x for x in log[:n]]
                        results.append((r, entries, bytes(mem[RECORDS + rid * RECORD:RECORDS + (rid + 1) * RECORD])))
                    if results[0] != results[1]:
                        raise AssertionError((phase, case, kind, results[0][:2], results[1][:2]))
                    counts[kind] = counts.get(kind, 0) + 1
            # The T# copy: any count, any record; the copy, the count and the returned pointer.
            copy = C.CFUNCTYPE(C.c_uint64, C.c_void_p, C.c_uint32)(mem.addr + 0x81c4b0)
            copy_w = C.CFUNCTYPE(C.c_uint64, C.c_uint32)(mem.addr + 0x818db0)
            for case in range(CASES // 2):
                wrapper = case % 2 == 1
                rid = rng.randrange(96)
                body = bytes(rng.getrandbits(8) for _ in range(RECORD))
                n = rng.randrange(1900)
                results = []
                sides_c = (lambda r: copy_w(r), lambda r: lib.recon_copy(r)) if wrapper else (lambda r: copy(mem.addr + TABLE, r), lambda r: lib.recon_copy_in(mem.addr + TABLE, r))
                for side in sides_c:
                    mem[RECORDS + rid * RECORD:RECORDS + (rid + 1) * RECORD] = body
                    struct.pack_into("<i", mem.view, TABLE + 0x5418, n)
                    dst = TABLE + 0x65CC + n * 0x20
                    mem[dst:dst + 0x20] = b"\xAA" * 0x20
                    r = side(rid) - mem.addr
                    results.append((r, struct.unpack_from("<i", mem.view, TABLE + 0x5418)[0], bytes(mem[dst:dst + 0x20])))
                if results[0] != results[1]:
                    raise AssertionError(("copy", case, results))
                counts["copy"] = counts.get("copy", 0) + 1
            # The target set: any of the five record ids given (0: none), the set's prior bytes random,
            # the records random; the set's bytes and the calls must match.
            hook(mem, SET_CLEAR, lib.probe_hook(len(HOOKS) + len(CALLED)))
            setf = C.CFUNCTYPE(None, C.c_void_p, C.c_void_p, *([C.c_uint32] * 5))(mem.addr + 0x81b130)
            SET_BYTES = 0x1C0
            setbuf = (C.c_uint8 * SET_BYTES)()
            for case in range(CASES):
                ids = [rng.choice((0, 0, rng.randrange(1, 96))) for _ in range(5)]
                bodies = {i: bytes(rng.getrandbits(8) for _ in range(RECORD)) for i in set(ids) if i}
                prior = bytes(rng.getrandbits(8) for _ in range(SET_BYTES))
                seed = rng.getrandbits(64)
                results = []
                for side in (setf, lib.recon_set):
                    for i, b in bodies.items():
                        mem[RECORDS + i * RECORD:RECORDS + (i + 1) * RECORD] = b
                    C.memmove(setbuf, prior, SET_BYTES)
                    lib.probe_case(seed, mem.addr)
                    side(mem.addr + TABLE, C.addressof(setbuf), *ids)
                    n = lib.probe_log(log)
                    entries = [x - (C.addressof(setbuf) - mem.addr) if 0 <= x - (C.addressof(setbuf) - mem.addr) < SET_BYTES else x for x in log[:n]]
                    results.append((entries, bytes(setbuf)))
                if results[0] != results[1]:
                    a, b = results[0][1], results[1][1]
                    raise AssertionError(("set", case, ids, results[0][0], results[1][0], [hex(i) for i in range(SET_BYTES) if a[i] != b[i]][:8]))
                counts["set"] = counts.get("set", 0) + 1
            # The display record (0081b500) and the read-back (007dffc0).
            for k, va in enumerate(LATER):
                hook(mem, va, lib.probe_hook(len(HOOKS) + len(CALLED) + 1 + k))
            two = C.CFUNCTYPE(None, C.c_void_p, C.c_void_p)
            for f in (lib.recon_display, lib.recon_read_back):
                f.argtypes = [C.c_void_p, C.c_void_p]
            target, name, guard = (C.c_uint32 * 12)(), (C.c_uint8 * 0x18)(), C.c_uint64(0x5AFE)
            struct.pack_into("<Q", mem.view, 0x01a1f100, C.addressof(guard))  # (the stack guard)
            struct.pack_into("<Q", mem.view, 0x02707c38, C.addressof(name))
            display = (two(mem.addr + 0x81b500), lib.recon_display)
            read_back = (two(mem.addr + 0x7dffc0), lib.recon_read_back)
            HEAD = 0x18 + 2 * RECORD
            for case in range(CASES):
                body = bytes(rng.getrandbits(8) for _ in range(HEAD))
                C.memmove(target, bytes(rng.getrandbits(8) for _ in range(48)), 48)
                C.memmove(name, bytes(rng.getrandbits(8) for _ in range(0x18)), 0x18)
                seed = rng.getrandbits(64)
                for kind, pair in (("display", display), ("read_back", read_back)):
                    results = []
                    for side in pair:
                        mem[TABLE:TABLE + HEAD] = body
                        lib.probe_case(seed, mem.addr)
                        if kind == "display": side(mem.addr + TABLE, C.addressof(target))
                        else: side(0x1234, mem.addr + RECORDS + RECORD)
                        n = lib.probe_log(log)
                        results.append((list(log[:n]), bytes(mem[TABLE:TABLE + HEAD])))
                    if results[0] != results[1]:
                        raise AssertionError((kind, case, results[0][0], results[1][0],
                                              [hex(i) for i in range(HEAD) if results[0][1][i] != results[1][1][i]][:8]))
                    counts[kind] = counts.get(kind, 0) + 1
            memory(lib, mem, rng, log)
            enhanced(lib, mem, rng, log, name)
            print("render target records: " + ", ".join(f"{k} {v}" for k, v in counts.items()) + " cases identical", flush=True)


if __name__ == "__main__":
    main(sys.argv[1])
