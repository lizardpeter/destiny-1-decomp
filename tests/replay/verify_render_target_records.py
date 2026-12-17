"""engine/gfx/render_target_records.cpp against the original (native replay, replay.py).

Every callee of the record fills (00819f20, 0081a330) and releases (008183e0, 00818620) is hooked to a
recorder (the target and T# builders write to the record as the originals do). Each case fills a record
(random id) with random bytes and chooses its flags (colour, depth, T#, a region allocation, a depth
stencil, slices), the format (code; kind 1 or not) and the table word the releases pass on. Both sides must
make the same calls with the same arguments, return the same value and leave the same record bytes.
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
             ("ps4-0133", "0081b130", "render_target_set_from_records")]
HOOKS = [0x81a0e0, 0x819f80, 0xf7e4b0, 0xf83530, 0x079280, 0xf841b0, 0xf84200, 0x263ef0, 0xf83e80, 0xf839e0,
         0x81a480, 0x81c5a0, 0x81a2b0, 0x7e1510, 0x81a5a0, 0x81b830, 0x81bba0, 0x81be00, 0x81b920, 0x81bfe0]
SET_CLEAR = 0x8199c0  # (hooked for the target-set phase: index len(HOOKS) + len(CALLED))
# Hooked only for the allocations (phase 2): the fills and the release they call.
CALLED = [0x819f20, 0x81a330, 0x818890]
TABLE, RECORDS, RECORD = 0x026f2398, 0x026f23b0, 0xE0
CASES = 3000


def hook(mem, va, target):
    mem[va:va + 12] = b"\x48\xb8" + struct.pack("<Q", target) + b"\xff\xe0"


def main(eboot):
    with replay.tempdir() as tmp:
        lib = replay.build("render_target_records_probe.cpp", tmp, ["evil/shared/engine/source/engine/gfx/render_target_records.cpp"])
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
            print("render target records: " + ", ".join(f"{k} {v}" for k, v in counts.items()) + " cases identical", flush=True)


if __name__ == "__main__":
    main(sys.argv[1])
