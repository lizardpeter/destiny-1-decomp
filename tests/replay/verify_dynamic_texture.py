"""engine/gfx/dynamic_texture.cpp (dynamic_texture_unlock 00818fa0, dynamic_texture_record_unlock 0081a640)
against the original (native replay, replay.py).

Each case fills the render-target table (026f2398, 96 records of 0xE0 bytes) with random bytes and unlocks a
random index (its high 32 bits random too, which the original ignores), or unlocks one record directly. Both
sides must leave the same table.
"""
import ctypes as C
import random
import sys

import replay

FUNCTIONS = [("ps4-0133", "00818fa0", "dynamic_texture_unlock"), ("ps4-0133", "0081a640", "dynamic_texture_record_unlock")]
TABLE, RECORDS = 0x026f2398, 96
CASES = 5000


def main(eboot):
    with replay.tempdir() as tmp:
        lib = replay.build("dynamic_texture_probe.cpp", tmp, ["evil/shared/engine/source/engine/gfx/dynamic_texture.cpp"])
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
            print(f"dynamic_texture_unlock, dynamic_texture_record_unlock: {CASES} cases identical", flush=True)


if __name__ == "__main__":
    main(sys.argv[1])
