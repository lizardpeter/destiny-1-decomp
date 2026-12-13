"""The enhanced file_async_service_slots (P0037, enhanced/.../io/file_async.cpp) against the original (native
replay), with the faithful test's recorders and devices.

- When the enhanced loop makes no extra sweep (no slot was waiting for a read buffer while one was free after
  a fill, B0208), it must be the original exactly.
- It must never end with such a slot, unless the sweep is paused (it then makes no progress, and the loop
  must still end).
- The original must leave such a slot in some cases (the test can tell the two apart).
"""
import ctypes as C
import random
import struct
import sys

import replay
import verify_file_async as faithful

FUNCTIONS = []  # P0037: tested here, recorded in records/patches.tsv
CASES = 5000


def waiting_with_free(dev):
    head, count = struct.unpack_from("<ii", dev, 0x34)
    free = any(struct.unpack_from("<QQQQ", dev, 0x08))
    waiting = any(struct.unpack_from("<i", dev, 0x40 + ((head + i) % 4) * 0xb0 + 0x88)[0] == 3 and
                  struct.unpack_from("<Q", dev, 0x40 + ((head + i) % 4) * 0xb0 + 0x10)[0] == 0 for i in range(count))
    return free and waiting


def main(eboot):
    with replay.tempdir() as tmp:
        lib = replay.build("file_async_enhanced_probe.cpp", tmp, ["evil/shared/engine/source/engine/io/file_async.cpp",
                                                          "../enhanced/evil/shared/engine/source/engine/io/file_async.cpp"])
        faithful.load(lib)
        with replay.map_image(eboot) as mem:
            orig = C.CFUNCTYPE(C.c_uint8, C.c_uint64)(mem.addr + 0x081cd0)
            for i, va in enumerate(faithful.HOOKS):
                faithful.hook(mem, va, lib.probe_hook(i))
            out = (C.c_uint64 * (1 << 14))()
            rng = random.Random(82)
            same = stuck = fixed = paused_cases = 0
            for case in range(CASES):
                dev, paused = faithful.device(lib, rng)
                seed = rng.getrandbits(64)
                a = faithful.run(lib, orig, dev, seed, paused, out)
                b = faithful.run(lib, lib.recon_enhanced, dev, seed, paused, out)
                if not dev[0x320]:
                    assert a == b, (case, "a disabled device: the original")
                    continue
                tags = b[1][::3]
                extra = any(tags[i] == 1 and (i + 1 >= len(tags) or tags[i + 1] != 2) for i in range(len(tags)))
                if waiting_with_free(a[2]):
                    stuck += 1
                if not extra:
                    assert a == b, (case, "without an extra sweep the loop must be the original")
                    same += 1
                else:
                    fixed += 1
                if paused:
                    paused_cases += 1  # (it ended: no progress, no endless retry)
                    continue
                assert not waiting_with_free(b[2]), (case, "a slot still waits for a free read buffer")
            assert stuck > 50, ("the original must leave slots waiting in some cases", stuck)
            print(f"enhanced file_async_service_slots: {same} cases identical to the original; the original left a "
                  f"slot waiting with a buffer free in {stuck}, the enhanced loop in none ({fixed} with extra sweeps, "
                  f"{paused_cases} paused sweeps ended)", flush=True)


if __name__ == "__main__":
    main(sys.argv[1])
