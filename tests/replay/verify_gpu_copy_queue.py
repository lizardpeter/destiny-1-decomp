"""engine/gfx/gpu_copy_queue.cpp (007da960, 007db230) against the original, and the enhanced overrides (P0074)
against the faithful ones (native replay, replay.py).

The copy ring (026df268) is probe memory with random records and a random cursor (sometimes full, sometimes at
the wrap); the GPU allocator (000b49b0) is a recorder. Faithful: both sides must return the same and leave the
same memory. Enhanced: the same, except that the copy has been made (dst holds src's bytes, memmove) and the
record is published issued (+0x3c 1) with the label's current value as its sequence (+0x38); the label is host
memory.
"""
import ctypes as C
import random
import struct
import sys

import replay

FUNCTIONS = [("ps4-0133", "007da960", "gpu_copy_queue_reserve_entry"), ("ps4-0133", "007db230", "gpu_copy_queue_label_init")]
CASES = 20000


def main(eboot):
    with replay.tempdir() as tmp:
        lib = replay.build("gpu_copy_queue_probe.cpp", tmp, ["evil/shared/engine/source/engine/gfx/gpu_copy_queue.cpp",
                                                              "../enhanced/evil/shared/engine/source/engine/gfx/gpu_copy_queue.cpp"])
        for f in ("probe_alloc", "probe_mem", "probe_mem_size", "probe_label", "probe_alloc_args"):
            getattr(lib, f).restype = C.c_uint64
        lib.probe_case.argtypes = [C.c_uint64]
        lib.recon.argtypes = [C.c_uint32, C.c_uint64, C.c_uint64, C.c_uint32, C.c_uint64, C.c_void_p, C.c_void_p, C.c_void_p]
        lib.recon.restype = C.c_bool
        lib.recon_label.argtypes = [C.c_uint32]
        with replay.map_image(eboot) as mem:
            mem[0xb49b0:0xb49b0 + 12] = b"\x48\xb8" + struct.pack("<Q", lib.probe_alloc()) + b"\xff\xe0"
            guard = C.c_uint64(0x5151)
            struct.pack_into("<Q", mem.view, 0x01a1f100, C.addressof(guard))
            pm, size = lib.probe_mem(), lib.probe_mem_size()
            struct.pack_into("<Q", mem.view, 0x026df268, pm)
            struct.pack_into("<Q", mem.view, 0x026df288, lib.probe_label())
            probe = (C.c_uint8 * size).from_address(pm)
            orig = C.CFUNCTYPE(C.c_uint8, C.c_uint64, C.c_uint64, C.c_uint32, C.c_uint64, C.c_void_p, C.c_void_p, C.c_void_p)(
                mem.addr + 0x7da960)
            rng = random.Random(74)
            buffers = pm + 0x28040
            queued = copied = 0
            for case in range(CASES):
                seed = rng.getrandbits(64)
                n = rng.choice((0, 1, rng.randrange(1, 0x1000), 0x80000000 | rng.randrange(0x100)))
                dst, src = buffers + rng.randrange(0x2000), buffers + rng.randrange(0x2000)  # (overlapping often)
                a, b = (C.c_uint64 * 1)(rng.getrandbits(64)), (C.c_uint64 * 1)(rng.getrandbits(64))
                record = 0 if rng.random() < 0.7 else pm + rng.randrange(0xa00) * 0x40
                done = rng.getrandbits(48)
                results = []
                for side in ("orig", "recon"):
                    lib.probe_case(seed)
                    r = (orig(dst, src, n, done, a, b, record or None) & 1) if side == "orig" else \
                        lib.recon(0, dst, src, n, done, a, b, record or None)
                    results.append((bool(r), bytes(probe)))
                if results[0] != results[1]:
                    ma, mb = results[0][1], results[1][1]
                    raise AssertionError(("faithful", case, results[0][0], results[1][0], [hex(k) for k in range(size) if ma[k] != mb[k]][:8]))
                # the enhanced one: the faithful result, then the copy made and the record issued at the label
                lib.probe_case(seed)
                before = bytearray(probe)
                label = C.c_uint32.from_address(lib.probe_label()).value
                re = lib.recon(1, dst, src, n, done, a, b, record or None)
                expect = bytearray(results[0][1])
                if results[0][0]:
                    queued += 1
                    rec = record - pm if record else None
                    if rec is None:  # (the record the faithful one reserved: the one whose ready word it set)
                        tail = struct.unpack_from("<Q", before, 0x28000)[0] >> 32
                        rec = tail * 0x40
                    if n < 0x80000000 and n:
                        o, s = dst - pm, src - pm
                        expect[o:o + n] = before[s:s + n]
                        copied += 1
                    struct.pack_into("<I", expect, rec + 0x38, label)
                    expect[rec + 0x3c] = 1
                if (bool(re), bytes(probe)) != (results[0][0], bytes(expect)):
                    got = bytes(probe)
                    raise AssertionError(("enhanced", case, [hex(k) for k in range(size) if got[k] != expect[k]][:8]))
            print(f"007da960: {CASES} cases identical, the enhanced one as the faithful one with the copy made ({queued} queued, {copied} copied)", flush=True)
            o_label = C.CFUNCTYPE(None)(mem.addr + 0x7db230)
            for case in range(200):
                seq = rng.getrandbits(32)
                outs = []
                for side in ("orig", "recon"):
                    struct.pack_into("<I", mem.view, 0x026df280, seq)
                    struct.pack_into("<Q", mem.view, 0x026df288, 0)
                    C.c_uint32.from_address(lib.probe_label()).value = 0
                    o_label() if side == "orig" else lib.recon_label(0)
                    outs.append((struct.unpack_from("<Q", mem.view, 0x026df288)[0], C.c_uint32.from_address(lib.probe_label()).value,
                                 lib.probe_alloc_args()))
                if outs[0] != outs[1] or outs[0][1] != (seq - 1) & 0xFFFFFFFF or outs[0][2] != (4 << 32 | 0xe):
                    raise AssertionError(("label", case, outs))
                lib.recon_label(1)
                label_at = struct.unpack_from("<Q", mem.view, 0x026df288)[0]
                if label_at == lib.probe_label() or C.c_uint32.from_address(label_at).value != (seq - 1) & 0xFFFFFFFF:
                    raise AssertionError(("enhanced label", case))
            print("007db230: 200 cases identical, the enhanced label in host memory", flush=True)


if __name__ == "__main__":
    main(sys.argv[1])
