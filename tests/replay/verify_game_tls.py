"""The game's thread_locals as the PC program's (P0122, native/src/game_tls.cpp) on the executable itself: all 2,542 accesses
are the compiler's 16 bytes and the segment register FS is used for nothing else; binding changes the 45 slots and no
other byte; and original functions that set and give a thread_local (000f7940, 000f7960; 000fc460) then use this
thread's own.
"""
import ctypes as C
import re
import struct
import sys

import replay

FUNCTIONS = []
TEXT_END = 0x012ac400
DATA_END = 0x01a20800


def main(eboot):
    with replay.tempdir() as tmp:
        lib = replay.build("game_tls_probe.cpp", tmp, ["../native/src/game_tls.cpp"])
        lib.probe_bind.argtypes, lib.probe_bind.restype = [C.c_void_p, C.c_uint32], C.c_char_p
        lib.probe_thread_pointer.restype = C.c_uint64
        slots = []
        while at := lib.probe_slot(len(slots)): slots.append(at)
        with replay.map_image(eboot) as mem:
            before = bytes(mem[0:DATA_END])
            loads = [m.start() for m in re.finditer(rb"\x64\x48\x8b\x04\x25\0\0\0\0\x48\x03\x05", before[:TEXT_END])]
            assert len(loads) == 2542
            # any other load from FS: the prefix, REX.W, mov/add/lea.. with an absolute or register operand
            others = [m.start() for m in re.finditer(rb"\x64[\x48\x4c]\x8b[\x04\x0c\x14\x1c\x24\x2c\x34\x3c]\x25", before[:TEXT_END])]
            assert others == loads, "FS is read in another way"

            mem[slots[3]:slots[3] + 1] = bytes([before[slots[3]] ^ 1])
            assert lib.probe_bind(mem.addr, TEXT_END)
            mem[slots[3]:slots[3] + 1] = before[slots[3]:slots[3] + 1]
            assert bytes(mem[0:DATA_END]) == before, "a refusal changed something"

            assert lib.probe_bind(mem.addr, TEXT_END) == b""
            after, at = bytes(mem[0:DATA_END]), 0
            for s in sorted(slots):
                assert after[at:s] == before[at:s], "another byte changed"
                at = s + 8
            assert after[at:] == before[at:]
            moved = {struct.unpack_from("<q", after, s)[0] - struct.unpack_from("<q", before, s)[0] for s in slots}
            assert len(moved) == 1
            print("2542 accesses, 45 slots, nothing else", flush=True)

            put, get, put_job = (C.CFUNCTYPE(C.c_int32, C.c_int32)(mem.addr + va) for va in (0x000f7940, 0x000f7960, 0x000fc460))
            tp = lib.probe_thread_pointer()
            place = lambda slot, more=0: C.c_int32.from_address(tp + struct.unpack_from("<q", after, slot)[0] + more)
            assert get(0) == 0 and place(0x01a1f258, 0x60).value == 0
            for v in (1, -5, 0x7fffffff):
                put(v), put_job(v ^ 3)
                assert get(0) == v == place(0x01a1f230).value and place(0x01a1f258, 0x60).value == v ^ 3
            print("original functions use this thread's own", flush=True)


if __name__ == "__main__":
    main(sys.argv[1])
