"""engine/gfx/dynamic_texture.cpp (dynamic_texture_lock 00818f80, dynamic_texture_record_lock 0081a600,
dynamic_texture_unlock 00818fa0, dynamic_texture_record_unlock 0081a640) against the original (native replay,
replay.py), and the enhanced lock and unlock (P0089).

Each case fills the render-target table (026f2398, 96 records of 0xE0 bytes) with random bytes and unlocks a
random index (its high 32 bits random too, which the original ignores), or unlocks one record directly. Both
sides must leave the same table. The locks also return the memory, the pitch and whether there is any. Enhanced:
the same table and results, and the unlock hands the memory to the texture's native image exactly when the lock
was a CPU write (a read leaves the image alone).
"""
import ctypes as C
import random
import sys

import replay

FUNCTIONS = [("ps4-0133", "00818f80", "dynamic_texture_lock"), ("ps4-0133", "0081a600", "dynamic_texture_record_lock"),
             ("ps4-0133", "00818fa0", "dynamic_texture_unlock"), ("ps4-0133", "0081a640", "dynamic_texture_record_unlock")]
TABLE, RECORDS = 0x026f2398, 96
CASES = 5000


def main(eboot):
    with replay.tempdir() as tmp:
        lib = replay.build("dynamic_texture_probe.cpp", tmp, ["evil/shared/engine/source/engine/gfx/dynamic_texture.cpp",
                                                               "../enhanced/evil/shared/engine/source/engine/gfx/dynamic_texture.cpp"])
        lib.recon_unlock.argtypes = [C.c_uint64]
        lib.recon_record_unlock.argtypes = [C.c_uint64]
        with replay.map_image(eboot) as mem:
            unlock = C.CFUNCTYPE(None, C.c_uint64)(mem.addr + 0x818fa0)
            record_unlock = C.CFUNCTYPE(None, C.c_uint64)(mem.addr + 0x81a640)
            size = RECORDS * 0xE0 + 0x20
            rng = random.Random(43)
            for case in range(CASES):
                table = bytes(rng.getrandbits(8) for _ in range(size))
                index = rng.randrange(RECORDS) | rng.getrandbits(32) << 32
                direct = case % 4 == 3
                results = []
                for side in ("orig", "recon"):
                    mem[TABLE:TABLE + size] = table
                    record = mem.addr + TABLE + 0x18 + (index & 0xFFFFFFFF) * 0xE0
                    if direct: (record_unlock if side == "orig" else lib.recon_record_unlock)(record)
                    else: (unlock if side == "orig" else lib.recon_unlock)(index)
                    results.append(bytes(mem[TABLE:TABLE + size]))
                if results[0] != results[1]:
                    raise AssertionError((case, hex(index), direct, [hex(i) for i in range(size) if results[0][i] != results[1][i]][:8]))
            sig = [C.c_uint64, C.c_uint32, C.POINTER(C.c_uint64), C.POINTER(C.c_uint32)]
            lock = C.CFUNCTYPE(C.c_uint8, *sig)(mem.addr + 0x818f80)
            record_lock = C.CFUNCTYPE(C.c_uint8, *sig)(mem.addr + 0x81a600)
            for f in (lib.recon_lock, lib.recon_record_lock, lib.enhanced_lock):
                f.argtypes, f.restype = sig, C.c_uint8
            lib.enhanced_unlock.argtypes = [C.c_uint64, C.POINTER(C.c_uint64)]
            written, writes = (C.c_uint64 * 4)(), 0
            for case in range(CASES):
                table = bytearray(rng.getrandbits(8) for _ in range(size))
                rid, write = rng.randrange(RECORDS), rng.randrange(2)
                index = rid | rng.getrandbits(32) << 32
                if rng.randrange(3) == 0: table[0x18 + rid * 0xE0 + 0x40:0x18 + rid * 0xE0 + 0x50] = bytes(16)
                results = []
                for f, arg in ((lock, index), (lib.recon_lock, index), (lib.enhanced_lock, index), (record_lock, None), (lib.recon_record_lock, None)):
                    mem[TABLE:TABLE + size] = bytes(table)
                    memory, pitch = C.c_uint64(7), C.c_uint32(7)
                    ok = f(mem.addr + TABLE + 0x18 + rid * 0xE0 if arg is None else arg, write, C.byref(memory), C.byref(pitch))
                    results.append((ok, memory.value, pitch.value, bytes(mem[TABLE:TABLE + size])))
                    if f is lib.enhanced_lock:
                        unlock(index)
                        expect = bytes(mem[TABLE:TABLE + size])
                        mem[TABLE:TABLE + size] = results[-1][3]
                        lib.enhanced_unlock(index, written)
                        want = [1, rid, memory.value, pitch.value] if ok and write else [0, 0, 0, 0]
                        if bytes(mem[TABLE:TABLE + size]) != expect or list(written) != want:
                            raise AssertionError(("enhanced unlock", case, rid, write, ok, list(written), want))
                        writes += want[0]
                if any(r != results[0] for r in results):
                    raise AssertionError(("lock", case, rid, [r[:3] for r in results]))
            print(f"dynamic_texture_lock, dynamic_texture_record_lock: {CASES} cases identical; enhanced: {writes} writes handed over, no read", flush=True)
            print(f"dynamic_texture_unlock, dynamic_texture_record_unlock: {CASES} cases identical", flush=True)


if __name__ == "__main__":
    main(sys.argv[1])
