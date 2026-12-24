"""external_libraries/wwise/frame_size.h (P0144): Wwise's audio frame of 256 samples and not 1024, on the original's machine code
(native replay, replay.py). The table is put into the mapped image as d1-native does, and the arithmetic it changes runs
there, before and after:

- a time in ms becomes the frames that hold it, never a whole one more, for every ms up to 100 s and for long ones;
- a delay is split into whole frames and the samples in the next, and comes back whole;
- a piece of music goes to the nearest frame, a fade's start to the frame it is in, the look ahead up to whole frames;
- a sequence's least gap and the look ahead stay as long as they were (in samples);
- a level that falls falls as far in the same time; an event is in the frame its samples say;
- nothing outside the table's bytes changes.
"""
import ctypes as C
import random
import struct
import sys

import replay

FUNCTIONS = []
AX, CX, DX, BX, SI, DI, R8, R9, R10, R11, R12, R13, R14, R15, FLAGS = range(15)
S32 = lambda v: (v & 0xffffffff) - ((v & 0x80000000) << 1)


def main(eboot):
    rng = random.Random(144)
    with replay.tempdir() as tmp:
        lib = replay.build("wwise_frame_size_probe.cpp", tmp, ["../enhanced/external_libraries/wwise/frame_size.cpp"])
        lib.probe_run.argtypes = [C.c_void_p, C.c_void_p, C.c_void_p, C.c_int]
        lib.probe_install.restype = C.c_bool
        lib.probe_va.restype = C.c_uint32
        with replay.map_image(eboot) as mem:
            def run(start, end, sets):
                """The registers after the code from start to end, for each set of registers before it."""
                regs = (C.c_uint64 * (15 * len(sets)))()
                for i, s in enumerate(sets):
                    for r, v in s.items():
                        regs[15 * i + r] = v & 0xffffffffffffffff
                lib.probe_run(mem.addr + start, mem.addr + end, regs, len(sets))
                return [regs[15 * i:15 * i + 15] for i in range(len(sets))]

            data = (C.c_uint32 * 256)()  # what the pieces write to
            here = C.addressof(data)
            queue = (C.c_uint8 * 256)()
            struct.pack_into("<Q", mem.view, 0x294cf78, C.addressof(queue))
            times = list(range(100001)) + [rng.randrange(100001, 40000000) for _ in range(20000)]
            clean = bytes(mem[0:0x18fb8c8])

            def check(frame):
                def expect(ok, what):
                    if not ok:
                        raise AssertionError(f"frames of {frame}: {what}")

                # ms to frames
                kinds = {
                    "a fade that is changed": [r[CX] for r in run(0xef3c26, 0xef3c52, [{CX: t, SI: here} for t in times])],
                    "a fade": [r[AX] for r in run(0xf12496, 0xf124b1, [{AX: t} for t in times])],
                }
                path = []
                for t in times:  # (its time is read from memory)
                    path.append({R11: here, DI: here + 256, R9: 1})
                block = (C.c_uint32 * 4)()
                for name, start, end, regs, out in (
                        ("a sound's path", 0xf11038, 0xf1106f, {R11: C.addressof(block), DI: here + 256}, DX),
                        ("a sound's path goes on", 0xf11452, 0xf11473, {SI: C.addressof(block), DX: 0}, SI)):
                    magic = struct.unpack_from("<I", mem.view, 0xf113d1)[0]
                    got = []
                    for t in times[:3000] + times[-3000:]:
                        block[3] = t
                        got.append(run(start, end, [{**regs, **({R8: 1, DI: magic} if start == 0xf11452 else {})}])[0][out])
                    kinds[name] = got
                for name, got in kinds.items():
                    for t, n in zip(times if len(got) == len(times) else times[:3000] + times[-3000:], got):
                        least = (t + 20) // 21 if frame == 1024 else -(-t * 48 // 256)
                        if "path" in name:
                            least = max(least, 1)
                        expect(n == least, f"{name} of {t} ms is {n} frames, not {least}")

                # samples in frames
                delays = [rng.randrange(0, 1 << rng.randrange(1, 31)) for _ in range(5000)] + [0, frame - 1, frame, frame + 1]
                for d, r in zip(delays, run(0xebe07d, 0xebe08d, [{BX: d, AX: d, R13: here} for d in delays])):
                    expect((r[BX], r[DX]) == divmod(d, frame), f"a delay of {d}: {r[BX]} frames and {r[DX]}")
                delays = [d for d in delays if d >= frame]
                ahead = 1024 // frame * 2 - 1
                early = [min(d // frame, ahead) for d in delays]
                for d, e, r in zip(delays, early, run(0xebe0ac, 0xebe0b5, [{BX: d // frame, DX: e, AX: d} for d, e in zip(delays, early)])):
                    expect(r[AX] == e * frame + d % frame, f"a delay of {d}, {e} frames early: {r[AX]} left")
                for r, d in zip(run(0xe9d297, 0xe9d2a4, [{DX: d} for d in delays]), delays):
                    expect(S32(r[CX]) == d // frame, f"a music fade's start {d}")
                for d in (-1, 1 - frame, -frame, -frame - 1, -9 * frame, 5, 5 * frame):
                    r = run(0xe9d297, 0xe9d2ad, [{DX: d, AX: here}])[0]
                    late = not (r[FLAGS] >> 6 & 1) and (r[FLAGS] >> 7 & 1) == (r[FLAGS] >> 11 & 1)
                    expect(late == (d > -frame) and S32(r[CX]) == int(d / frame), f"a music fade's start {d}")

                nearest = mem.function(0xe9e950, None, C.c_void_p)
                music = (C.c_int32 * 0x80)()
                for at in [rng.randrange(-20 * frame, 1 << 24) for _ in range(5000)] + [0, frame // 2, frame // 2 + 1, frame - 1, frame]:
                    music[0x1b0 // 4], music[0x18c // 4] = at, frame
                    nearest(C.addressof(music))
                    now, part = music[0x1b0 // 4], at % frame if at > 0 else 0  # (one that is late stays)
                    want = at + frame - part if part > frame // 2 else at - part
                    expect(now == want and music[0x18c // 4] == frame + now - at, f"music at {at} goes to {now}, not {want}")

                for d, r in zip(delays, run(0xea9ffb, 0xeaa005, [{AX: d, R12: here} for d in delays])):
                    expect(r[AX] == -(-d // frame) * frame, f"a look ahead of {d}")
                expect(run(0xea9ff2, 0xea9ff7, [{AX: 7}])[0][AX] == 7 + frame, "a frame more look ahead")
                expect(run(0xf0d758, 0xf0d761, [{DX: ahead}])[0][DX] == 11264, "the least gap in a sequence")
                for start, end, reg in ((0xe983fe, 0xe98405, BX), (0xe99579, 0xe99580, R15)):
                    expect(run(start, end, [{reg: 5000}])[0][reg] == 5000 - frame, "an event in this frame")
                for start, end, reg in ((0xe98329, 0xe9832e, SI), (0xf030a7, 0xf030ac, CX)):
                    expect(run(start, end, [{}])[0][reg] == frame, f"{start:08x}")
                for start, end, reg, flag in ((0xefb73a, 0xefb749, SI, CX), (0xefc4f7, 0xefc506, AX, CX)):
                    for motion in (0, 1):
                        expect(run(start, end, [{flag: motion}])[0][reg] == (frame // 128 if motion else frame), f"{start:08x}")
                for start, end in ((0xf1bc98, 0xf1bc9e), (0xf1bcdc, 0xf1bce2)):
                    for n in (0, frame - 1, frame, 5 * frame):
                        expect((run(start, end, [{CX: n}])[0][FLAGS] & 1) == (n < frame), "a source skipped in frames")
                length = mem.function(0x121e440, C.c_uint16, C.c_void_p)(None)
                expect(length == frame, "the most an effect is given")
                share = struct.unpack_from("<f", mem.view, 0xef90bc)[0]
                expect(share * frame == 1, "the share a sample")
                for va in (0x16b1b4c, 0x16b1b74):
                    expect(abs(struct.unpack_from("<f", mem.view, va)[0] * 48000 / frame + 1) < 1e-5, "a level's fall in a second")
                for va, size in ((0xed070b, 3), (0xef7415, 2), (0xef84b0, 2), (0xef90ad, 7), (0xef9236, 7), (0xf1bcb0, 3), (0xf0e02b, 2)):
                    expect(struct.unpack_from("<H", mem.view, va + size)[0] == frame, f"the samples at {va:08x}")
                expect(struct.unpack_from("<H", mem.view, 0xef84bd)[0] == frame // 128, "a motion voice's samples")
                gap = struct.unpack_from("<I", mem.view, 0xf0df60)[0], struct.unpack_from("<I", mem.view, 0xf0df65)[0]
                expect(gap == (frame // 128, frame), "the least gap in a sequence")

            check(1024)
            mem[0x18fb8ec:0x18fb8f0] = struct.pack("<I", 1)
            if bytes(mem[0:0x18fb8c8]) != clean or not lib.probe_install():
                raise AssertionError("not installed")
            lib.probe_look_ahead()
            if struct.unpack_from("<I", mem.view, 0x18fb8ec)[0] != 7:
                raise AssertionError("the look ahead isn't as long as it was")
            table = {lib.probe_va(i) + b for i in range(lib.probe_patches()) for b in range(lib.probe_size(i))}
            now = bytes(mem[0:0x18fb8c8])
            other = [i for i in range(len(now)) if now[i] != clean[i] and i not in table] if now != clean else []
            if other or now == clean:
                raise AssertionError(f"something else changed: {[hex(i) for i in other[:5]]}")
            if lib.probe_install():
                raise AssertionError("installed over itself")
            check(256)
        print(f"wwise frame size: {lib.probe_patches()} places, {len(times)} times and 5,000 of each length keep theirs in "
              "frames of 256", flush=True)


if __name__ == "__main__":
    main(sys.argv[1])
