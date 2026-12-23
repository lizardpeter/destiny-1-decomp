"""The locks middleware takes inline (P0123, native/src/lock_sites.cpp) on the executable itself: the table names every call
and jump to the console's mutexes and condition variables that its bytes hold, and nothing holds the address of one; the
loader changes those five bytes and no others, or nothing at all if one isn't as the table says; and original functions
around such calls (DemonWare's 0123eb90, 0123ebf0 and 0123ec50) then lock, unlock and end a real mutex of the PC's.
"""
import ctypes as C
import struct
import sys

import replay

FUNCTIONS = []
TEXT_END = 0x012ac400


def main(eboot):
    raw = open(eboot, "rb").read()
    with replay.tempdir() as tmp:
        lib = replay.build("lock_sites_probe.cpp", tmp, ["../native/src/lock_sites.cpp", "../native/src/host_sync.cpp",
                                                         "../native/src/host_condition.cpp"])
        lib.probe_apply.argtypes = [C.c_void_p, C.c_void_p]
        lib.probe_apply.restype = lib.probe_site.restype = C.c_uint32
        lib.probe_mutex.restype = C.c_void_p
        lib.probe_taken.argtypes = [C.c_void_p]
        sites = {lib.probe_site(i, 0): (lib.probe_site(i, 1), lib.probe_site(i, 2)) for i in range(lib.probe_count())}
        stubs = {t for _, t in sites.values()}
        with replay.map_image(eboot) as mem:
            text = bytes(mem[0:TEXT_END])
            found = {}
            for op in (0xE8, 0xE9):
                at = text.find(op)
                while at >= 0 and at + 5 <= TEXT_END:
                    t = at + 5 + struct.unpack_from("<i", text, at + 1)[0]
                    if t in stubs: found[at] = (int(op == 0xE9), t)
                    at = text.find(op, at + 1)
            assert found == sites, (sorted(set(found) ^ set(sites))[:5], "calls the table hasn't, or too many")
            for t in stubs:  # (a relocation's addend, or a pointer)
                assert struct.pack("<Q", t) not in raw, "%08x is named by a pointer" % t
            print(f"{len(sites)} calls: all there are", flush=True)

            entries = mem.addr + 0x01f00000
            victim = sorted(sites)[700]
            mem[victim + 1:victim + 2] = bytes([text[victim + 1] ^ 1])
            assert lib.probe_apply(mem.addr, entries) == victim
            mem[victim + 1:victim + 2] = text[victim + 1:victim + 2]
            assert bytes(mem[0:TEXT_END]) == text, "a refusal changed something"
            assert lib.probe_apply(mem.addr, entries) == 0
            now, at = bytes(mem[0:TEXT_END]), 0
            for s in sorted(sites):
                assert now[at:s] == text[at:s] and now[s:s + 5] != text[s:s + 5], "%08x" % s
                at = s + 5
            assert now[at:] == text[at:]
            print("nothing else changed", flush=True)

            mem[0x0123f1b0:0x0123f1b1] = b"\xc3"  # (DemonWare's log)
            enter, leave, end = (C.CFUNCTYPE(C.c_uint8, C.POINTER(C.c_void_p))(mem.addr + va) for va in (0x0123eb90, 0x0123ebf0, 0x0123ec50))
            slot = C.c_void_p(lib.probe_mutex())
            for _ in range(1000):
                assert enter(C.byref(slot)) == 1 and lib.probe_taken(slot)
                assert enter(C.byref(slot)) == 0, "a second lock of a checked mutex isn't refused"
                assert leave(C.byref(slot)) == 1 and not lib.probe_taken(slot)
                assert leave(C.byref(slot)) == 0
            assert end(C.byref(slot)) == 1 and not slot.value
            print("original functions lock and unlock the PC's mutex", flush=True)


if __name__ == "__main__":
    main(sys.argv[1])
