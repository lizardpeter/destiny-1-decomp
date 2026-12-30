"""The enhanced main_loop (P0021, enhanced/.../main_loop.cpp) against the original (native replay, replay.py),
with the faithful test's recorders and cases.

- With the frame period equal to the time control's tick period, the loop must be the original exactly: the
  enhanced loop changes nothing but where the next frame's time comes from.
- A frame's further passes (the frame-info datum's +0x40: one for each tick beyond the first) wait for nothing, and are
  not counted as frames started.
- With a frame period of its own (0, 5 ms, 100 ms), every frame started in a fixed-period case (mode 1, the
  frame-info datum not asking for at once) starts no earlier than 13 us before the last start plus that period,
  and with period 0 a frame is started at every iteration where the stage graphs and job allow it.
"""
import ctypes as C
import random
import struct
import sys

import replay
import verify_main_loop as faithful

FUNCTIONS = []  # P0021: tested here, recorded in records/patches.tsv
CASES = 1500


# the arguments each of the probe's recorders logs after its tag (none: 0)
ARGUMENTS = {8: 4, 10: 1, 11: 1, 12: 1, 15: 1, 17: 1, 19: 1, 20: 1, 22: 12, 23: 2, 24: 1, 38: 2}


def run(lib, mem, side, seed, iterations, shared, state, out):
    lib.probe_case(seed, iterations)
    for va, v in zip(faithful.SHARED, shared):
        struct.pack_into("<I", mem.view, va, v)
    struct.pack_into("<q", mem.view, 0x026bcd28, state["vblank"])
    mem.view[0x026bcce0] = state["e0"]
    mem.view[0x026bcce1] = state["e1"]
    mem.view[0x018dcaad] = state["aad"]
    struct.pack_into("<I", mem.view, 0x026bcdd0, state["dd0"])
    mem.view[0x025d12ad] = state["d12ad"]
    struct.pack_into("<QQ", mem.view, 0x025d11c0, state["c0"], state["c8"])
    for va, g in zip((0x026c6fd0, 0x026ec3a0, 0x026ec43c), state["graphs"]):
        struct.pack_into("<I", mem.view, va, g)
    side()
    n = lib.probe_log(out)
    return list(out[:n])


def main(eboot):
    with replay.tempdir() as tmp:
        lib = replay.build("main_loop_enhanced_probe.cpp", tmp,
                           ["evil/shared/engine/source/engine/frame/main_loop.cpp",
                            "../enhanced/evil/shared/engine/source/engine/frame/main_loop.cpp"])
        for name in ("probe_hook", "probe_mem", "probe_mem_size", "probe_tc", "probe_sched", "probe_handle",
                     "probe_table_ptr"):
            getattr(lib, name).restype = C.c_uint64
        lib.probe_tls_offset.restype = C.c_int64
        lib.probe_case.argtypes = [C.c_uint64, C.c_uint32]
        lib.probe_log.restype = C.c_uint32
        lib.probe_period.argtypes = [C.c_int64]
        lib.probe_pace.argtypes = [C.c_int64]
        with replay.map_image(eboot) as mem:
            orig = C.CFUNCTYPE(None)(mem.addr + 0x594460)
            for i, va in enumerate(faithful.HOOKS):
                faithful.hook(mem, va, lib.probe_hook(i))
            guard = C.c_uint64(0x5151)
            struct.pack_into("<Q", mem.view, 0x01a1f100, C.addressof(guard))
            struct.pack_into("<Q", mem.view, 0x026bcd08, lib.probe_tc())
            struct.pack_into("<Q", mem.view, 0x026bcd18, lib.probe_sched())
            struct.pack_into("<Q", mem.view, 0x026bcd10, lib.probe_handle())
            struct.pack_into("<Q", mem.view, 0x01a238a0, lib.probe_table_ptr())
            struct.pack_into("<q", mem.view, 0x01a1f418, lib.probe_tls_offset())
            sched = lib.probe_sched()
            tc = lib.probe_tc()
            out = (C.c_uint64 * (1 << 16))()
            rng = random.Random(10)
            checked = paced = passes = asked = 0
            for case in range(CASES):
                seed = rng.getrandbits(64)
                iterations = rng.randrange(1, 40)
                shared = [rng.choice((0, 0, 1)) for _ in faithful.SHARED]
                shared[0] = shared[2] = 0
                state = dict(vblank=rng.getrandbits(36), e0=rng.choice((0, 1)), e1=rng.choice((0, 1)),
                             aad=rng.choice((0, 1)), dd0=rng.getrandbits(32), d12ad=rng.getrandbits(8),
                             c0=rng.getrandbits(64), c8=rng.getrandbits(64), graphs=[rng.getrandbits(32) for _ in range(3)])
                lib.probe_period(-1)
                lib.probe_pace(-(1 << 40))
                a = run(lib, mem, orig, seed, iterations, shared, state, out)
                b = run(lib, mem, lib.recon_enhanced, seed, iterations, shared, state, out)
                assert a == b, (case, "with the tick period the loop must be the original")
                # a period of its own: frame starts (recorder 12 logs the start time) keep their distance
                period = rng.choice((0, 5000, 100000))
                pace = rng.choice((0, 3000, 40000))  # P0087: the GPU's; the later of the two holds
                lib.probe_period(period)
                lib.probe_pace(pace)
                lib.probe_case(seed, iterations)
                mode, = struct.unpack_from("<i", (C.c_char * 4).from_address(tc), 0)
                start0, = struct.unpack_from("<q", (C.c_char * 0x18).from_address(sched), 0x10)
                lib.probe_started(), lib.probe_unasked()
                log = run(lib, mem, lib.recon_enhanced, seed, iterations, shared, state, out)
                # (the probe's datum always or never has passes left: the last case's may have ended in a first one)
                started = lib.probe_started()
                asked += started
                assert lib.probe_unasked() == 0, (case, "a frame started without asking when it may")
                assert not lib.probe_passes_left() or started <= 1, (case, "a further pass counted as a frame", started)
                if mode != 1:
                    continue
                # walk the log: tag 12 = 00593970(now); clock reads (tag 8) carry the scheduler's frame start
                i, last, tags = 0, start0, []
                while i < len(log):
                    tag = log[i]
                    tags.append(tag)
                    if tag == 8:
                        frame_start = C.c_int64(log[i + 4]).value  # as the loop sees it
                    if tag == 12:
                        now = C.c_int64(log[i + 1]).value
                        # (a frame's further passes start at once: nothing of theirs is for the GPU)
                        if lib.probe_passes_left():
                            passes += 1
                        else:
                            assert now - frame_start >= pace - 13, (case, "frame started before the GPU's pace", now - frame_start, pace)
                            paced += pace > period
                        if now - last < period - 13:
                            prev = tags[-6:]
                            assert 9 in prev, (case, "frame started early", now - last, period)
                        last = now
                        checked += 1
                    i += 1 + ARGUMENTS.get(tag, 0)
            print(f"enhanced main_loop: {CASES} cases identical to the original at the tick period; {checked} frame "
                  f"starts at periods 0 / 5 ms / 100 ms kept their pacing, {paced} of them the GPU's; {passes} further "
                  f"passes at once; {asked} frames asked first when they may start", flush=True)


if __name__ == "__main__":
    main(sys.argv[1])
