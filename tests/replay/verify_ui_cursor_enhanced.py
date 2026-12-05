"""The enhanced ui_cursor_update (P0022, enhanced/.../ui/ui_cursor.cpp) against the original (native replay,
replay.py), with the faithful test's recorders and cases.

- The mouse still (menu_pointer reports no move): every call, argument and byte is the original's, apart from one
  extra call to 008b6c60 (the screen size, a getter) at the start; the game's cursor position is reported to the
  pointer as a fraction of the screen.
- The mouse moved: the cursor's position is the pointer's (a fraction of the window x the screen size) kept in the
  cursor's area, the normalized position follows from it as the original computes it, the velocity is left at 0,
  and the moving state advances as for a move (still -> started, started -> moving; a pointer that didn't change
  the position counts as still).
"""
import ctypes as C
import random
import struct
import sys

import replay
import verify_ui_cursor as faithful

FUNCTIONS = []  # P0022: tested here, recorded in records/patches.tsv
CASES = 20000


def f32(v):
    return struct.unpack("<f", struct.pack("<f", v))[0]


def main(eboot):
    with replay.tempdir() as tmp:
        lib = replay.build("ui_cursor_enhanced_probe.cpp", tmp,
                           ["evil/shared/engine/source/ui/ui_cursor.cpp", "../enhanced/evil/shared/engine/source/ui/ui_cursor.cpp"])
        for name in ("probe_hook", "probe_mem", "probe_mem_size", "probe_cursor", "probe_tuning", "probe_table_ptr"):
            getattr(lib, name).restype = C.c_uint64
        lib.probe_case.argtypes = [C.c_uint64]
        lib.probe_log.restype = C.c_uint32
        lib.probe_pointer.argtypes = [C.c_int, C.c_float, C.c_float]
        sig = [C.c_float, C.c_void_p, C.c_void_p]
        lib.recon_enhanced.argtypes = sig
        with replay.map_image(eboot) as mem:
            orig = C.CFUNCTYPE(None, *sig)(mem.addr + 0xa7e060)
            for i, va in enumerate(faithful.HOOKS):
                faithful.hook(mem, va, lib.probe_hook(i))
            guard = C.c_uint64(0x5151)
            struct.pack_into("<Q", mem.view, 0x01a1f100, C.addressof(guard))
            struct.pack_into("<Q", mem.view, 0x01a238a0, lib.probe_table_ptr())
            pm, size = lib.probe_mem(), lib.probe_mem_size()
            probe = (C.c_uint8 * size).from_address(pm)
            cur = lib.probe_cursor() - pm
            out = (C.c_uint64 * 256)()
            rng = random.Random(12)
            moved_cases = 0
            for case in range(CASES):
                seed = rng.getrandbits(64)
                dt = rng.choice((1 / 30, 1 / 144, 0.05, rng.uniform(0, 0.1)))
                tuning = lib.probe_tuning() if rng.random() < 0.85 else None
                struct.pack_into("<4f", mem.view, 0x01ac63d0, 2.0, 2.0, 2.0, 2.0)
                moved = rng.random() < 0.5
                px, py = rng.choice(((rng.random(), rng.random()), (0.0, 0.0), (1.0, 1.0), (-0.2, 1.3)))
                lib.probe_pointer(int(moved), px, py)
                lib.probe_case(seed)
                orig(dt, lib.probe_cursor(), tuning)
                la = list(out[:lib.probe_log(out)])
                ma = bytes(probe)
                lib.probe_case(seed)
                before = bytes(probe)
                lib.recon_enhanced(dt, lib.probe_cursor(), tuning)
                lb = list(out[:lib.probe_log(out)])
                mb = bytes(probe)
                where = (case, "moved", moved, "pointer", px, py)
                assert lb[:3] and lb[0] == 2, where + ("the screen size first",)
                if not moved:
                    assert lb[3:] == la and mb == ma, where + ("a still mouse must be the original",)
                    continue
                moved_cases += 1
                assert len(lb) == 3, where + ("only the screen size is asked for",)
                # the area and the old state, and the screen size the recorder gives (it depends only on the seed)
                minx, miny = struct.unpack_from("<2f", before, cur + 0x10)
                sx, sy = struct.unpack_from("<2f", before, cur + 0x20)
                ox, oy = struct.unpack_from("<2f", before, cur + 0x40)
                state0 = struct.unpack_from("<b", before, cur + 0x68)[0]
                pos = struct.unpack_from("<4f", mb, cur + 0x40)
                vel = struct.unpack_from("<4f", mb, cur + 0x30)
                lib.probe_case(seed)
                ww = C.c_float(0)
                hh = C.c_float(0)
                C.CFUNCTYPE(None, C.c_void_p, C.c_void_p)(lib.probe_hook(1))(C.addressof(ww), C.addressof(hh))
                tx, ty = f32(f32(px) * ww.value), f32(f32(py) * hh.value)
                ex = min(max(tx, minx), f32(minx + sx))
                ey = min(max(ty, miny), f32(miny + sy))
                assert (pos[0], pos[1], pos[3]) == (f32(ex), f32(ey), 1.0), where + ("position", pos, ex, ey)
                assert vel == (0.0, 0.0, 0.0, 0.0), where + ("velocity", vel)
                moving = abs(f32((tx - ox) / ww.value)) >= 0.0001 or abs(f32((ty - oy) / hh.value)) >= 0.0001
                s = 0 if state0 == 3 else 2 if state0 == 1 else state0
                want = (1 if s == 0 else s) if moving else (3 if s == 2 else s)
                state = struct.unpack_from("<b", mb, cur + 0x68)[0]
                assert state == want, where + ("state", state0, state, want)
            print(f"enhanced ui_cursor_update: {CASES} cases ({CASES - moved_cases} with the mouse still identical to the "
                  f"original; {moved_cases} with the cursor exactly at the pointer)", flush=True)


if __name__ == "__main__":
    main(sys.argv[1])
