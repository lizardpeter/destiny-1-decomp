"""SHA-1 of package blocks, the faithful code and both ways of the override. Add --bench for paired timings."""
import ctypes as C
import hashlib
from statistics import median
import struct
import sys

import replay

FUNCTIONS = [("ps4-0133", "00085180", "hash_block"), ("ps4-0133", "00084fb0", "hash_data")]
FILE = "evil/shared/engine/source/engine/io/block_hash.cpp"
CASES = 20_000


def main(eboot, bench=False):
    with replay.tempdir() as tmp, replay.map_image(eboot) as image:
        lib = replay.build("block_hash_probe.cpp", tmp, [FILE, "../enhanced/" + FILE])
        guard = C.c_uint64(0x85180)
        struct.pack_into("<Q", image.view, 0x1a1f100, C.addressof(guard))
        # its call to memset, an import: a jump to the host's
        struct.pack_into("<HIQ", image.view, 0x12aa980, 0x25ff, 0, C.cast(C.CDLL(None).memset, C.c_void_p).value)
        block, data = (C.c_void_p(image.addr + int(va, 16)) for _, va, _ in FUNCTIONS)
        lib.check_hash.restype = C.c_uint
        if bad := lib.check_hash(block, data, C.c_uint(CASES)):
            raise AssertionError(f"block hash case {bad - 1} differs")

        # and the executable's own is SHA-1
        text = C.create_string_buffer(b"The quick brown fox jumps over the lazy dog")
        slot = C.create_string_buffer(struct.pack("<Q24x", C.addressof(text)), 32)
        image.function(0x84fb0, None, C.c_void_p, C.c_uint)(slot, 43)
        if slot.raw[8:28] != hashlib.sha1(text.value).digest():
            raise AssertionError("not SHA-1")
        sha = lib.sha_available()
        print(f"{CASES:,} block hashes identical in both builds, SHA instructions {'too' if sha else 'NOT TESTED'}",
              flush=True)
        if bench:
            samples = 31
            times = (C.c_double * (3 * samples))()
            for size, repeats in ((64, 20000), (4096, 1000), (256 * 1024, 15)):
                sides = lib.time_hash(block, size, samples, repeats, times)
                if sides < 0:
                    raise AssertionError("timed digest differs")
                old = times[:samples]
                for side in range(1, sides):
                    new = times[side * samples:(side + 1) * samples]
                    ratio = median(a / b for a, b in zip(old, new))
                    print(f"{size:7} bytes {('', 'AVX2', 'SHA')[side]:5} {median(old):.0f} -> {median(new):.0f} ns, "
                          f"{median(old) / size:.2f} -> {median(new) / size:.2f} ns a byte, {ratio:.2f}x", flush=True)


if __name__ == "__main__":
    main(sys.argv[1], "--bench" in sys.argv[2:])
