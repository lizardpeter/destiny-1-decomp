"""engine/gfx/device_context.cpp (cmdlist_begin, 007dcce0) against the original (native replay, replay.py).

The record lock (0006ac60), the ordering system's two registrations (007ef890, 007ef9c0) and the cached-state
reset (007dc270) are hooked to recorders. Each case fills the device and its globals with random bytes, then
picks the next record (0-31) and the context index (0 or 1). Both sides must make the same calls with the same
arguments, return the same record and leave the same bytes in the probe memory.
"""
import ctypes as C
import random
import struct
import sys

import replay

FUNCTIONS = [("ps4-0133", "007dcce0", "cmdlist_begin"), ("ps4-0133", "007dcec0", "cmdlist_end"),
             ("ps4-0133", "007dd060", "device_submit_queued"), ("ps4-0133", "007dd6a0", "cmdlist_begin_inherit"),
             ("ps4-0133", "007de950", "cmdlist_end_worker"), ("ps4-0133", "007dea90", "cmdlist_reserve"),
             ("ps4-0133", "007dfd10", "set_render_targets"), ("ps4-0133", "007e0240", "bind_single_rt"),
             ("ps4-0133", "007e0430", "restore_viewport_and_targets"), ("ps4-0133", "007e15d0", "draw_indexed"),
             ("ps4-0133", "007e16a0", "draw_indexed_instanced"), ("ps4-0133", "007e1710", "draw_instanced"),
             ("ps4-0133", "007e17c0", "draw"), ("ps4-0133", "007e1840", "draw_quads"), ("ps4-0133", "007e1960", "draw_inline"),
             ("ps4-0133", "007de7b0", "set_ps"), ("ps4-0133", "007de800", "set_vs"),
             ("ps4-0133", "007deb70", "set_vertex_layout"), ("ps4-0133", "007dec20", "set_vertex_stream"),
             ("ps4-0133", "007dee30", "set_index_buffer"), ("ps4-0133", "007def20", "set_texture"),
             ("ps4-0133", "007de8c0", "set_texture_gnm_stage"), ("ps4-0133", "007df250", "set_ps_texture_from_tag"),
             ("ps4-0133", "007df310", "set_ps_texture"), ("ps4-0133", "007e1110", "set_ps_texture_null"),
             ("ps4-0133", "007df420", "set_samplers_ps"), ("ps4-0133", "007df4b0", "set_samplers_vs"),
             ("ps4-0133", "007df540", "set_samplers_es"), ("ps4-0133", "007df5c0", "set_samplers_gs"),
             ("ps4-0133", "007df630", "alloc_constant_buffer"),
             ("ps4-0133", "007de4a0", "set_blend_preset"), ("ps4-0133", "007de590", "set_depth_preset"),
             ("ps4-0133", "007de640", "set_poly_offset_preset"), ("ps4-0133", "007de710", "set_depth_bounds"),
             ("ps4-0133", "007de860", "set_primitive_setup"), ("ps4-0133", "007e0de0", "set_stencil_preset"),
             ("ps4-0133", "007e0f70", "set_stencil"), ("ps4-0133", "007e0f90", "set_stencil_ref"),
             ("ps4-0133", "007e2a80", "set_index_reset"), ("ps4-0133", "007e0780", "dispatch"), ("ps4-0133", "007dc270", "reset_device_state"),
             ("ps4-0133", "007dfac0", "set_viewport_scissor"), ("ps4-0133", "007de370", "set_viewport"), ("ps4-0133", "007e2cb0", "draw_fullscreen"),
             ("ps4-0133", "007e2b50", "bind_vs_constant_block"),
             ("ps4-0133", "007e2480", "clear_color_targets"), ("ps4-0133", "007e2760", "clear_depth_stencil"),
             ("ps4-0133", "007e2a00", "clear"), ("ps4-0133", "007df850", "clear_depth_by_draw"),
             ("ps4-0133", "007e2000", "decompress_target"), ("ps4-0133", "007e0040", "copy_texture"),
             ("ps4-0133", "007e08a0", "resolve_depth"), ("ps4-0133", "007e0ae0", "copy_depth"),
             ("ps4-0133", "007e03a0", "gpu_flush_wait"), ("ps4-0133", "007e1510", "unbind_texture_everywhere"),
             ("ps4-0133", "007e12c0", "occlusion_begin"), ("ps4-0133", "007e1390", "occlusion_end"),
             ("ps4-0133", "007e14b0", "predicate_begin"), ("ps4-0133", "007e14d0", "predicate_end"),
             ("ps4-0133", "007dce80", "cmdlist_end_and_submit"),
             ("ps4-0133", "007e5450", "wait_for_flip"), ("ps4-0133", "007e56c0", "frame_submit_done"),
             ("ps4-0133", "007e5330", "gfx_shutdown"),
             ("ps4-0133", "007e05c0", "compute_copy"), ("ps4-0133", "007df6e0", "flush_render_targets"),
             ("ps4-0133", "007dcaf0", "device_frame_reset"), ("ps4-0133", "007e1b60", "set_fast_clear_color"),
             ("ps4-0133", "007e1d10", "clear_by_compute"), ("ps4-0133", "007e1ea0", "fast_clear_target"),
             ("ps4-0133", "007dcb50", "device_frame_begin"), ("ps4-0133", "007e5590", "present_prepare")]
TARGET_HOOKS = [0xf82b00, 0xf7d980, 0xf7d780, 0xf7e440, 0x7dfac0,  # (after SUBMIT_HOOK in the probe's table)
                0x992780, 0xf81d60, 0xf81ec0, 0xf81b40, 0xf81b30, 0xf7e950, 0xf819f0, 0xf7e7c0, 0xf7e740, 0x263ef0,
                0xf82690, 0xf8f4b0,
                0xf7f1e0, 0xf8df60, 0xf7f320, 0xf8e880, 0xf7f890, 0xf7f260, 0xf7cf90, 0xf8b600, 0xf7d010, 0x057f80, 0xf7d180,
                0xf81a10, 0xf81a30, 0xf7e410, 0xf81a90, 0xf7e100, 0xf81c50, 0xf80790, 0xf80640, 0xf81ad0, 0xf808a0,
                0xf80910, 0xf80830, 0xf81b80, 0xf81d90, 0xf81e50, 0xf81e70, 0xf7e840, 0xf7e9b0, 0xf806d0,
                0xf8b980, 0xf8e680, 0xf7f4a0, 0xf81090, 0xf80e00, 0xf80f10, 0xf81a70, 0x7e2200, 0x079280, 0xf7eb50, 0xf80550, 0xf7eaf0,
                0xf7e4c0, 0xf7fcd0, 0xf7ea20, 0xf81b70, 0xf81b60, 0xf7e8d0,
                0xf82b70, 0x057e60, 0xf7d730, 0xf82ae0, 0xf826c0, 0xf7fd40, 0xf83e80,
                0xf7e540, 0xf7e2e0, 0xf83530, 0xf841b0, 0xf81f80, 0xc2e290, 0xf7e550, 0x066dc0, 0xf80ae0, 0xf805c0, 0xf839a0, 0xf8b1f0, 0xf7ed40, 0xf7d0a0, 0xf8b2e0, 0xf8b0c0,
                0x2836d0, 0xf82ba0, 0xf7d710,
                0xf811c0, 0xf81c70, 0xf81c80, 0xf804f0, 0x818ec0, 0x818240, 0x818250, 0x818300, 0x818e20,
                0xf809f0, 0xf80a80, 0xf80d70]
LATE_HOOKS = [0x7dcec0]  # (after TARGET_HOOKS in the probe's table; hooked only for cmdlist_end_and_submit)
FLIP_HOOKS = [0x12abaf0, 0x12abb10, 0xf84810, 0x92bae0,  # (after LATE_HOOKS; wait_for_flip, frame_submit_done,
              0x12abae0, 0x12abb00, 0x0b0850]             #  gfx_shutdown)
HOOKS = [0x06ac60, 0x7ef890, 0x7dc270, 0x7ef9c0, 0x12aa980, 0xf7feb0, 0x7ef3a0, 0xf81220, 0x7db810,
         0x0f2c60, 0x0f2dc0, 0x12aba50, 0x0fb860, 0x12ab3b0, 0xf84740, 0xf84750, 0x068e80, 0x068ea0, 0x12aba60,
         0x7efc00, 0xf7d2f0, 0xf8ede0, 0xf84db0, 0xf7e5e0, 0xf80c90,
         0xf8f0e0, 0xf7eec0, 0xf80340, 0xf80440, 0xf7ebb0, 0xf7ec30, 0x7e0de0, 0x7de4a0, 0x7de590, 0x7de640,
         0xf81dd0, 0xf7ea80, 0xf7f790, 0xf7f840, 0xf80730, 0xf7f7e0, 0xf8b500, 0xf8b8c0, 0xf8b790, 0xf7fe20,
         0xf7fa90, 0xf8b410, 0xf8afd0, 0xf84710, 0x12aa7c0]
SUBMIT_HOOK = 0x7dd060  # (hooked only after device_submit_queued's own cases: cmdlist_end_worker ends in it)
# (import thunks: 0x12aa980 memset, 0x12aba50 sceVideoOutGetFlipStatus, 0x12ab3b0 sceKernelUsleep,
#  0x12aba60 sceVideoOutSetFlipRate, 0x12aa7c0 memcpy; 0x12aa7f0 __stack_chk_fail is never reached)
CASES = int(__import__("os").environ.get("CASES", 5000))


ORIGINAL = {}  # va -> the bytes a hook replaced


def hook(mem, va, target):
    ORIGINAL.setdefault(va, bytes(mem[va:va + 12]))
    mem[va:va + 12] = b"\x48\xb8" + struct.pack("<Q", target) + b"\xff\xe0"


def unhook(mem, va):
    mem[va:va + 12] = ORIGINAL[va]


def main(eboot):
    with replay.tempdir() as tmp:
        lib = replay.build("device_context_probe.cpp", tmp, ["evil/shared/engine/source/engine/gfx/device_context.cpp",
                                                             "../enhanced/evil/shared/engine/source/engine/gfx/device_context.cpp"],
                           trap_native=True)
        lib.probe_case_worker.argtypes = [C.c_uint64]
        lib.probe_case_targets.argtypes = [C.c_uint64]
        lib.probe_case_targets.restype = C.c_uint64
        lib.recon_targets.argtypes = [C.c_void_p, C.c_void_p]
        lib.probe_case_restore.argtypes = [C.c_uint64]
        lib.recon_single.argtypes = [C.c_void_p, C.c_void_p]
        lib.recon_restore.argtypes = [C.c_void_p]
        lib.probe_case_draw.argtypes = [C.c_uint64]
        lib.probe_case_shader.argtypes = [C.c_uint64, C.c_uint32]
        lib.probe_case_buffers.argtypes = [C.c_uint64]
        lib.probe_case_texture.argtypes = [C.c_uint64, C.c_uint32, C.c_uint32]
        lib.probe_case_more.argtypes = [C.c_uint64]
        lib.probe_case_state.argtypes = [C.c_uint64, C.c_uint32]
        lib.recon_reset.argtypes = [C.c_void_p, C.c_uint32]
        lib.probe_case_fullscreen.argtypes = [C.c_uint64]
        lib.probe_case_clear.argtypes = [C.c_uint64]
        lib.probe_set_clear_entry.argtypes = [C.c_uint64]
        lib.recon_cds.argtypes = [C.c_float, C.c_void_p, C.c_uint32, C.c_uint32]
        lib.recon_cleardev.argtypes = [C.c_void_p, C.c_uint32]
        lib.probe_clear_values.argtypes = [C.c_uint64]
        lib.recon_cdbd.argtypes = [C.c_void_p, C.c_void_p]
        lib.recon_decompress.argtypes = [C.c_void_p, C.c_void_p, C.c_uint32]
        lib.recon_decompress.restype = C.c_uint32
        lib.recon_copy.argtypes = [C.c_void_p, C.c_void_p, C.c_void_p]
        lib.recon_resolve.argtypes = [C.c_void_p, C.c_void_p, C.c_void_p]
        lib.recon_copy_depth.argtypes = [C.c_void_p, C.c_void_p, C.c_void_p]
        lib.recon_flush.argtypes = [C.c_void_p]
        lib.recon_flush_targets.argtypes = [C.c_void_p, C.c_void_p]
        F = C.c_float
        lib.recon_misc.argtypes = [C.c_uint32, C.c_void_p, F, F, F, F, C.c_uint32, C.c_uint32, C.c_void_p, C.c_void_p]
        lib.orig_fast_clear.argtypes = [C.c_void_p, F, F, F, F, C.c_uint32, C.c_uint32]
        lib.probe_set_misc_entry.argtypes = [C.c_uint64]
        lib.probe_ring.argtypes = [C.c_uint64]
        for fn in (lib.recon_fast_clear, lib.orig_fast_clear_target):
            fn.argtypes = [C.c_void_p, F, F, F, F, C.c_void_p, C.c_uint32]
            fn.restype = C.c_uint32
        lib.probe_set_fast_entry.argtypes = [C.c_uint64]
        lib.recon_frame_begin.argtypes = [C.c_void_p]
        lib.recon_frame_begin.restype = C.c_uint32
        lib.probe_frame.argtypes = [C.c_uint64]
        lib.recon_present.argtypes = [C.c_void_p, C.c_void_p]
        lib.recon_present.restype = C.c_uint32
        lib.probe_resolution.argtypes = [C.c_uint64]
        lib.probe_resolution.restype = C.c_uint64
        lib.probe_query.argtypes = [C.c_uint64]
        lib.probe_query.restype = C.c_uint64
        lib.recon_occlusion.argtypes = [C.c_void_p, C.c_uint32, C.c_void_p]
        I = C.c_int32
        lib.recon_ccopy.argtypes = [C.c_void_p, C.c_void_p, I, I, I, I, C.c_void_p, I, I]
        lib.recon_unbind.argtypes = [C.c_void_p, C.c_void_p]
        lib.probe_bound_textures.argtypes = [C.c_uint64]
        for fn in (lib.recon_clear, lib.orig_clear):
            fn.argtypes = [C.c_float] * 4 + [C.c_void_p, C.c_uint32]
        lib.recon_fullscreen.argtypes = [C.c_float, C.c_float, C.c_void_p, C.c_int32, C.c_int32]
        lib.recon_vs_constant_block.argtypes = [C.c_void_p]
        lib.recon_predicate.argtypes = [C.c_void_p, C.c_uint32, C.c_void_p]
        lib.recon_end_and_submit.argtypes = [C.c_void_p]
        lib.recon_wait_for_flip.argtypes = [C.c_void_p]
        lib.recon_wait_for_flip.restype = None
        lib.recon_frame_submit_done.argtypes = [C.c_void_p]
        lib.recon_frame_submit_done.restype = C.c_bool
        lib.recon_gfx_shutdown.argtypes = [C.c_void_p]
        lib.recon_gfx_shutdown.restype = C.c_bool
        lib.recon_viewport.argtypes = [C.c_void_p] + [C.c_uint32] * 4 + [C.c_float] * 2
        lib.recon_viewport_only.argtypes = [C.c_void_p] + [C.c_uint32] * 4 + [C.c_float] * 2
        lib.recon_dispatch.argtypes = [C.c_void_p, C.c_void_p, C.c_uint32, C.c_uint32, C.c_uint32, C.c_int32]
        lib.probe_stencil_table.restype = C.c_uint64
        lib.recon_state.argtypes = [C.c_void_p, C.c_uint32, C.c_uint32, C.c_uint32, C.c_float, C.c_float]
        lib.probe_case_more.restype = C.c_uint64
        lib.recon_more.argtypes = [C.c_void_p, C.c_uint32, C.c_uint32, C.c_uint32, C.c_uint32, C.c_uint64]
        lib.probe_case_texture.restype = C.c_uint64
        lib.recon_texture.argtypes = [C.c_void_p, C.c_int32, C.c_uint32, C.c_void_p]
        lib.probe_tag_cell.restype = C.c_uint64
        lib.probe_handle.restype = C.c_uint32
        lib.recon_buffers.argtypes = [C.c_void_p, C.c_uint32, C.c_uint64, C.c_uint32, C.c_uint32, C.c_uint32, C.c_int32]
        lib.probe_case_shader.restype = C.c_uint64
        lib.recon_shader.argtypes = [C.c_void_p, C.c_uint32, C.c_void_p]
        lib.recon_draw.argtypes = [C.c_void_p, C.c_uint32, C.c_uint32, C.c_uint32, C.c_int32, C.c_uint32, C.c_void_p, C.c_int32]
        lib.probe_case_reserve.argtypes = [C.c_uint64]
        lib.recon_worker.argtypes = [C.c_void_p]
        lib.recon_reserve.argtypes = [C.c_void_p, C.c_void_p]
        for name in ("probe_case_reserve", "probe_case_inherit", "probe_record", "probe_hook", "probe_mem", "probe_mem_size", "probe_device", "recon", "probe_labels", "probe_completed"):
            getattr(lib, name).restype = C.c_uint64
        lib.probe_case.argtypes = [C.c_uint64]
        lib.probe_log.restype = C.c_uint32
        lib.recon.argtypes = [C.c_void_p]
        lib.probe_case_end.argtypes = [C.c_uint64]
        lib.recon_end.argtypes = [C.c_void_p, C.c_uint64, C.c_int32]
        lib.probe_case_submit.argtypes = [C.c_uint64]
        lib.recon_submit.argtypes = [C.c_void_p]
        lib.recon_submit.restype = C.c_bool
        lib.probe_case_inherit.argtypes = [C.c_uint64]
        lib.recon_inherit.argtypes = [C.c_void_p, C.c_void_p, C.c_uint64, C.c_void_p]
        with replay.map_image(eboot) as mem:
            orig = C.CFUNCTYPE(C.c_uint64, C.c_void_p)(mem.addr + 0x7dcce0)
            for i, va in enumerate(HOOKS):
                hook(mem, va, lib.probe_hook(i))
            guard = C.c_uint64(0x5151)
            struct.pack_into("<Q", mem.view, 0x01a1f100, C.addressof(guard))
            pm, size = lib.probe_mem(), lib.probe_mem_size()
            probe = (C.c_uint8 * size).from_address(pm)
            out = (C.c_uint64 * 4096)()
            rng = random.Random(23)
            for case in range(CASES):
                seed = rng.getrandbits(64)
                results = []
                for side in (orig, lib.recon):
                    lib.probe_case(seed)
                    ret = side(lib.probe_device())
                    n = lib.probe_log(out)
                    results.append((ret, list(out[:n]), bytes(probe)))
                if results[0] != results[1]:
                    (ra, la, ma), (rb, lb, mb) = results
                    raise AssertionError((case, "return", hex(ra), hex(rb), "log", [hex(x) for x in la], [hex(x) for x in lb],
                                          "memory", [hex(i) for i in range(size) if ma[i] != mb[i]][:8]))
            print(f"cmdlist_begin: {CASES} cases identical", flush=True)
            orig_end = C.CFUNCTYPE(None, C.c_void_p, C.c_uint64, C.c_int32)(mem.addr + 0x7dcec0)
            struct.pack_into("<Q", mem.view, 0x026e4840, lib.probe_labels())
            for case in range(CASES):
                seed, kind = rng.getrandbits(64), rng.choice((0, 1, 2, 1))
                mem.view[0x026df291] = rng.choice((0, 1))
                results = []
                for side in (orig_end, lib.recon_end):
                    lib.probe_case_end(seed)
                    side(lib.probe_device(), 7, kind)
                    n = lib.probe_log(out)
                    results.append((list(out[:n]), bytes(probe)))
                if results[0] != results[1]:
                    (la, ma), (lb, mb) = results
                    raise AssertionError(("end", case, kind, "log", [hex(x) for x in la], [hex(x) for x in lb],
                                          "memory", [hex(i) for i in range(size) if ma[i] != mb[i]][:8]))
            print(f"cmdlist_end: {CASES} cases identical", flush=True)
            orig_submit = C.CFUNCTYPE(C.c_bool, C.c_void_p)(mem.addr + 0x7dd060)
            struct.pack_into("<Q", mem.view, 0x026e4860, lib.probe_completed())
            seen = {}  # (which paths the cases took: 13 wait, 15 submit, 16 flip, 21 refused flip resubmitted)
            for case in range(CASES):
                seed = rng.getrandbits(64)
                results = []
                for side in (orig_submit, lib.recon_submit):
                    lib.probe_case_submit(seed)
                    ret = side(lib.probe_device())
                    n = lib.probe_log(out)
                    results.append((ret, list(out[:n]), bytes(probe)))
                for code in (13, 15, 16, 21):
                    if code in results[0][1]:
                        seen[code] = seen.get(code, 0) + 1
                if results[0] != results[1]:
                    (ra, la, ma), (rb, lb, mb) = results
                    k = next((i for i in range(min(len(la), len(lb))) if la[i] != lb[i]), min(len(la), len(lb)))
                    raise AssertionError(("submit", case, ra, rb, "log", len(la), len(lb), k, [hex(x) for x in la[max(0, k - 6):k + 6]],
                                          [hex(x) for x in lb[max(0, k - 6):k + 6]], "memory", [hex(i) for i in range(size) if ma[i] != mb[i]][:8]))
            print(f"device_submit_queued: {CASES} cases identical (paths: {dict(sorted(seen.items()))})", flush=True)
            orig_inherit = C.CFUNCTYPE(None, C.c_void_p, C.c_void_p, C.c_uint64, C.c_void_p)(mem.addr + 0x7dd6a0)
            seen = {}  # (cases whose original made the call: 36 never; 40 depth bounds, 47/48 constant engine, 50 mode, 51/52 textures, samplers)
            lib.probe_calls.restype = C.c_uint32
            lib.probe_calls.argtypes = [C.c_uint32]
            for case in range(CASES):
                seed = rng.getrandbits(64)
                results = []
                for side in (orig_inherit, lib.recon_inherit):
                    saved = lib.probe_case_inherit(seed)
                    side(lib.probe_device(), lib.probe_record(), 9, saved or None)
                    n = lib.probe_log(out)
                    results.append((list(out[:n]), bytes(probe)))
                    if side is orig_inherit:
                        for code in (36, 40, 47, 48, 50, 51, 52):
                            if lib.probe_calls(code):
                                seen[code] = seen.get(code, 0) + 1
                seen.setdefault(36, 0)
                if results[0] != results[1]:
                    (la, ma), (lb, mb) = results
                    k = next((i for i in range(min(len(la), len(lb))) if la[i] != lb[i]), min(len(la), len(lb)))
                    raise AssertionError(("inherit", case, "log", len(la), len(lb), k, [hex(x) for x in la[max(0, k - 6):k + 6]],
                                          [hex(x) for x in lb[max(0, k - 6):k + 6]], "memory", [hex(i) for i in range(size) if ma[i] != mb[i]][:8]))
            print(f"cmdlist_begin_inherit: {CASES} cases identical (calls: {dict(sorted(seen.items()))})", flush=True)
            hook(mem, SUBMIT_HOOK, lib.probe_hook(len(HOOKS)))
            orig_worker = C.CFUNCTYPE(None, C.c_void_p)(mem.addr + 0x7de950)
            seen = {}  # (cases: 7 end label written, 54 ring submitted)
            for case in range(CASES):
                seed = rng.getrandbits(64)
                mem.view[0x018dcc30] = rng.choice((0, 1))
                mem.view[0x026df291] = rng.choice((0, 1))
                results = []
                for side in (orig_worker, lib.recon_worker):
                    lib.probe_case_worker(seed)
                    side(lib.probe_device())
                    n = lib.probe_log(out)
                    results.append((list(out[:n]), bytes(probe)))
                    if side is orig_worker:
                        for code in (7, 54):
                            if lib.probe_calls(code):
                                seen[code] = seen.get(code, 0) + 1
                if results[0] != results[1]:
                    (la, ma), (lb, mb) = results
                    raise AssertionError(("worker", case, "log", [hex(x) for x in la], [hex(x) for x in lb],
                                          "memory", [hex(i) for i in range(size) if ma[i] != mb[i]][:8]))
            print(f"cmdlist_end_worker: {CASES} cases identical (calls: {dict(sorted(seen.items()))})", flush=True)
            orig_reserve = C.CFUNCTYPE(None, C.c_void_p, C.c_void_p)(mem.addr + 0x7dea90)
            for case in range(CASES):
                seed = rng.getrandbits(64)
                mem.view[0x018dcc30] = rng.choice((0, 1))
                results = []
                for side in (orig_reserve, lib.recon_reserve):
                    rec = lib.probe_case_reserve(seed)
                    side(lib.probe_device(), rec)
                    n = lib.probe_log(out)
                    results.append((list(out[:n]), bytes(probe)))
                if results[0] != results[1]:
                    (la, ma), (lb, mb) = results
                    raise AssertionError(("reserve", case, "log", [hex(x) for x in la], [hex(x) for x in lb],
                                          "memory", [hex(i) for i in range(size) if ma[i] != mb[i]][:8]))
            print(f"cmdlist_reserve: {CASES} cases identical", flush=True)
            for k, va in enumerate(TARGET_HOOKS):
                hook(mem, va, lib.probe_hook(len(HOOKS) + 1 + k))
            orig_targets = C.CFUNCTYPE(None, C.c_void_p, C.c_void_p)(mem.addr + 0x7dfd10)
            seen = {}  # (cases whose original made the call: 30 target set, 31 depth set, 59 viewport)
            for case in range(CASES):
                seed = rng.getrandbits(64)
                results = []
                for side in (orig_targets, lib.recon_targets):
                    st = lib.probe_case_targets(seed)
                    side(lib.probe_device(), st)
                    n = lib.probe_log(out)
                    results.append((list(out[:n]), bytes(probe)))
                    if side is orig_targets:
                        for code in (30, 31, 59):
                            if lib.probe_calls(code):
                                seen[code] = seen.get(code, 0) + 1
                if results[0] != results[1]:
                    (la, ma), (lb, mb) = results
                    raise AssertionError(("targets", case, "log", [hex(x) for x in la], [hex(x) for x in lb],
                                          "memory", [hex(i) for i in range(size) if ma[i] != mb[i]][:8]))
            print(f"set_render_targets: {CASES} cases identical (calls: {dict(sorted(seen.items()))})", flush=True)
            orig_single = C.CFUNCTYPE(None, C.c_void_p, C.c_void_p)(mem.addr + 0x7e0240)
            orig_restore = C.CFUNCTYPE(None, C.c_void_p)(mem.addr + 0x7e0430)
            for case in range(CASES):
                seed = rng.getrandbits(64)
                for name, o, r, case_fn, args in (
                        ("single", orig_single, lib.recon_single, lib.probe_case_restore, lambda: (lib.probe_device(), lib.probe_mem() + 0x17000)),
                        ("restore", orig_restore, lib.recon_restore, lib.probe_case_restore, lambda: (lib.probe_device(),))):
                    results = []
                    for side in (o, r):
                        case_fn(seed)
                        side(*args())
                        n = lib.probe_log(out)
                        results.append((list(out[:n]), bytes(probe)))
                    if results[0] != results[1]:
                        (la, ma), (lb, mb) = results
                        raise AssertionError((name, case, "log", [hex(x) for x in la], [hex(x) for x in lb],
                                              "memory", [hex(i) for i in range(size) if ma[i] != mb[i]][:8]))
            print(f"bind_single_rt, restore_viewport_and_targets: {CASES} cases identical", flush=True)
            # the draws: (address, how the original is called)
            I, U = C.c_int32, C.c_uint32
            sigs = [(0x7e15d0, [C.c_void_p, U, C.c_uint64, I, U], lambda p, n, f, k: (p, 0, f, n)),
                    (0x7e16a0, [C.c_void_p, U, U, C.c_uint64, U, C.c_uint64, I], lambda p, n, f, k: (p, n, 0, k, 0, f)),
                    (0x7e1710, [C.c_void_p, U, U, C.c_uint64, U], lambda p, n, f, k: (p, n, 0, k)),
                    (0x7e17c0, [C.c_void_p, U, U], lambda p, n, f, k: (p, n)),
                    (0x7e1840, [C.c_void_p, U, U, I], lambda p, n, f, k: (p, f, n)),
                    (0x7e1960, [C.c_void_p, U, I, C.c_void_p, I], None)]
            # draw_inline copies up to 240 vertices of 32 bytes (0x1e00): the source covers all of it, so neither
            # side reads past it into memory that can change between the two calls.
            first_half = [rng.getrandbits(8) for _ in range(0x1000)]
            data = (C.c_uint8 * 0x2000)(*(first_half + [b ^ 0xA5 for b in first_half]))
            for case in range(CASES):
                seed = rng.getrandbits(64)
                which = case % 6
                prim = rng.choice((0, 1, 2, 3, 4, 5, 6, 7, 8, 17))
                count, first, inst = rng.randrange(0, 60), rng.randrange(0, 5000), rng.randrange(1, 9)
                stride = rng.choice((4, 8, 12, 16, 32))
                va, argt, mk = sigs[which]
                results = []
                for side in ("orig", "recon"):
                    lib.probe_case_draw(seed)
                    if side == "orig":
                        fn = C.CFUNCTYPE(None, *argt)(mem.addr + va)
                        fn(lib.probe_device(), *(mk(prim, count, first, inst) if mk else (prim, count, data, stride)))
                    else:
                        lib.recon_draw(lib.probe_device(), which, prim, count, first, inst, data, stride)
                    n = lib.probe_log(out)
                    results.append((list(out[:n]), bytes(probe)))
                if results[0] != results[1]:
                    (la, ma), (lb, mb) = results
                    raise AssertionError(("draw", which, case, "log", [hex(x) for x in la], [hex(x) for x in lb],
                                          "memory", [hex(i) for i in range(size) if ma[i] != mb[i]][:8]))
            print(f"draws (six entry points): {CASES} cases identical", flush=True)
            for case in range(CASES):
                seed, vs = rng.getrandbits(64), case & 1
                fn = C.CFUNCTYPE(None, C.c_void_p, C.c_void_p)(mem.addr + (0x7de800 if vs else 0x7de7b0))
                results = []
                for side in ("orig", "recon"):
                    sh = lib.probe_case_shader(seed, vs)
                    if side == "orig": fn(lib.probe_device(), sh or None)
                    else: lib.recon_shader(lib.probe_device(), vs, sh or None)
                    n = lib.probe_log(out)
                    results.append((list(out[:n]), bytes(probe)))
                if results[0] != results[1]:
                    (la, ma), (lb, mb) = results
                    raise AssertionError(("shader", vs, case, "log", [hex(x) for x in la], [hex(x) for x in lb],
                                          "memory", [hex(i) for i in range(size) if ma[i] != mb[i]][:8]))
            print(f"set_ps, set_vs: {CASES} cases identical", flush=True)
            mem.view[0x01a238a0:0x01a238a8] = lib.probe_tag_cell().to_bytes(8, "little")
            o_layout = C.CFUNCTYPE(None, C.c_void_p, C.c_void_p)(mem.addr + 0x7deb70)
            o_stream = C.CFUNCTYPE(None, C.c_void_p, C.c_uint32, C.c_uint16, C.c_uint32, C.c_int32)(mem.addr + 0x7dec20)
            o_index = C.CFUNCTYPE(None, C.c_void_p, C.c_uint32)(mem.addr + 0x7dee30)
            seen = {}
            for case in range(CASES):
                seed, which = rng.getrandbits(64), case % 3
                lay = rng.choice((0, lib.probe_mem() + 0x18500, lib.probe_mem() + 0x18100))
                stream, n = rng.randrange(0, 4), rng.choice((0, rng.randrange(1, 500)))
                off = rng.choice((0, rng.randrange(0, 4096)))
                results = []
                for side in ("orig", "recon"):
                    lib.probe_case_buffers(seed)
                    h = lib.probe_handle() if rng.random() < 2 else 0
                    if case % 7 == 0: h = 0xFFFFFFFF if which == 1 else h
                    if side == "orig":
                        if which == 0: o_layout(lib.probe_device(), lay or None)
                        elif which == 1: o_stream(lib.probe_device(), h, stream, off, n)
                        else: o_index(lib.probe_device(), h)
                    else:
                        lib.recon_buffers(lib.probe_device(), which, lay, h, stream, off, n)
                    k = lib.probe_log(out)
                    results.append((list(out[:k]), bytes(probe)))
                    if side == "orig" and k: seen[which] = seen.get(which, 0) + 1
                if results[0] != results[1]:
                    (la, ma), (lb, mb) = results
                    raise AssertionError(("buffers", which, case, "log", [hex(x) for x in la][:40], [hex(x) for x in lb][:40],
                                          "memory", [hex(i) for i in range(size) if ma[i] != mb[i]][:8]))
            print(f"set_vertex_layout, set_vertex_stream, set_index_buffer: {CASES} cases identical (cases with calls: {seen})", flush=True)
            # P0069: the enhanced set_vertex_stream / set_index_buffer leave the device as the faithful ones do and
            # hand the native context the buffer, offset and vertex count the faithful ones build their V#s from.
            lib.recon_buffers_enhanced.argtypes = [C.c_void_p, C.c_uint32, C.c_uint32, C.c_uint32, C.c_uint32, C.c_int32]
            fields = slice(0x1D68, 0x1E78)  # (index handle and buffer, the streams' handles and offsets)
            handed = {1: 0, 2: 0}
            for case in range(CASES):
                seed, which = rng.getrandbits(64), 1 + case % 2
                stream, n = rng.randrange(0, 4), rng.choice((0, rng.randrange(1, 500)))
                off = rng.choice((0, rng.randrange(0, 4096)))
                lib.probe_case_buffers(seed)
                h = lib.probe_handle()
                if which == 1 and case % 7 == 1: h = 0xFFFFFFFF
                before = bytes(probe[fields])
                lib.recon_buffers(lib.probe_device(), which, 0, h, stream, off, n)
                k = lib.probe_log(out)
                faithful, after = list(out[:k]), bytes(probe[fields])
                lib.probe_case_buffers(seed)
                lib.recon_buffers_enhanced(lib.probe_device(), which, h, stream, off, n)
                k = lib.probe_log(out)
                enhanced = list(out[:k])
                if bytes(probe[fields]) != after:
                    raise AssertionError(("enhanced buffers: device", which, case))
                calls = [enhanced[i:i + (7 if enhanced[i] == 300 else 4)] for i in range(0, len(enhanced), 7 if enhanced and enhanced[0] == 300 else 4)]
                bound = after != before  # (the faithful setter got past its early outs)
                if len(calls) != int(bound) or any(c[0] != (300 if which == 1 else 301) for c in calls):
                    raise AssertionError(("enhanced buffers: native calls", which, case, [hex(x) for x in enhanced]))
                if not calls: continue
                handed[which] += 1
                c = calls[0]
                buffer = c[4] if which == 1 else c[3]
                if which == 2:
                    if (c[2], buffer) != (h, struct.unpack_from("<Q", after, 0x1D70 - 0x1D68)[0] - pm + 0x1000000000):
                        raise AssertionError(("enhanced index buffer", case, [hex(x) for x in c]))
                    continue
                if (c[2], c[3], c[5]) != (stream, h, off):
                    raise AssertionError(("enhanced stream", case, [hex(x) for x in c]))
                # the faithful setter's V#s, one per layout element of the stream: the buffer's address + the stream
                # offset + the element's, and the vertex count the native context was handed
                address = struct.unpack_from("<Q", probe, buffer - 0x1000000000 + 0x28)[0]
                lay = struct.unpack_from("<Q", probe, 0x1D60)[0] - pm
                count = struct.unpack_from("<I", probe, lay)[0]
                expect = [(address + off + probe[lay + 0x18 + i * 8]) & 0xFFFFFFFFFFFFFFFF
                          for i in range(min(count, 32)) if probe[lay + 0x19 + i * 8] == stream]
                got = [(faithful[i + 1], faithful[i + 4]) for i in range(len(faithful) - 4) if faithful[i] == 80 and faithful[i + 1] in expect]
                if [a for a, _ in got] != expect or any(v != c[6] for _, v in got):
                    raise AssertionError(("enhanced stream: V#s", case, [hex(x) for x in expect], got, [hex(x) for x in c]))
            print(f"set_vertex_stream, set_index_buffer (enhanced, P0069): {CASES} cases as the faithful ones "
                  f"(buffers handed to the native context: {handed})", flush=True)
            mem.view[0x01a1f4b8:0x01a1f4c0] = (lib.probe_mem() + 0x18F00).to_bytes(8, "little")  # the dummy texture
            o_tex = C.CFUNCTYPE(None, C.c_void_p, C.c_int32, C.c_uint32, C.c_void_p)(mem.addr + 0x7def20)
            for case in range(CASES):
                seed, stage, slot = rng.getrandbits(64), rng.randrange(-1, 9), rng.randrange(0, 16)
                results = []
                for side in (o_tex, lib.recon_texture):
                    t = lib.probe_case_texture(seed, stage & 0xFFFFFFFF, slot)
                    side(lib.probe_device(), stage, slot, t or None)
                    k = lib.probe_log(out)
                    results.append((list(out[:k]), bytes(probe)))
                if results[0] != results[1]:
                    (la, ma), (lb, mb) = results
                    raise AssertionError(("texture", stage, case, "log", [hex(x) for x in la], [hex(x) for x in lb],
                                          "memory", [hex(i) for i in range(size) if ma[i] != mb[i]][:8]))
            print(f"set_texture: {CASES} cases identical", flush=True)
            # P0078, P0089: the enhanced set_texture leaves the device as the faithful one does, but for what makes a
            # texture valid: that it names something native (some do in mode 1, none in mode 0), never its T#. One that
            # doesn't leaves the dummy in the slot. The texture bound is what the native context is handed (303), and
            # only when the slot changes.
            lib.recon_texture_enhanced.argtypes = [C.c_void_p, C.c_int32, C.c_uint32, C.c_void_p, C.c_int]
            lib.probe_described.argtypes, lib.probe_described.restype = [C.c_uint64], C.c_uint64
            gnm, dev = [-1, 1, 2, 3, 5, 0, 6, 4], lib.probe_device() - lib.probe_mem()
            rel = lambda a: 0x1000000000 + a - lib.probe_mem() if a else 0
            bound = 0
            for case in range(CASES):
                seed, stage, slot, mode = rng.getrandbits(64), rng.randrange(-1, 9), rng.randrange(0, 16), case & 1
                t = lib.probe_case_texture(seed, stage & 0xFFFFFFFF, slot)
                o_tex(lib.probe_device(), stage, slot, t or None)
                k = lib.probe_log(out)
                faithful, mf = list(out[:k]), bytes(probe)
                t = lib.probe_case_texture(seed, stage & 0xFFFFFFFF, slot)
                lib.recon_texture_enhanced(lib.probe_device(), stage, slot, t or None, mode)
                k = lib.probe_log(out)
                enhanced, me = list(out[:k]), bytes(probe)
                at = dev + 0x1E78 + (gnm[stage] * 16 + slot) * 8 if 1 <= stage <= 7 else None
                expect = bytearray(mf)
                described = mode == 1 and t and lib.probe_described(t)
                if at is not None and t and enhanced:
                    expect[at:at + 8] = t.to_bytes(8, "little") if described else bytes(mem[0x01a1f4b8:0x01a1f4c0])
                if me != bytes(expect):
                    raise AssertionError(("enhanced texture: memory", case, mode, [hex(i) for i in range(size) if me[i] != expect[i]][:8]))
                handed = [enhanced[i:i + 5] for i in range(len(enhanced) - 4) if enhanced[i] == 303]
                slot_now = int.from_bytes(me[at:at + 8], "little") if at is not None else 0
                changed = at is not None and enhanced != []
                if changed and handed != [[303, rel(lib.probe_device()), gnm[stage], slot, rel(slot_now)]]:
                    raise AssertionError(("enhanced texture: handed", case, mode, [hex(x) for x in enhanced]))
                if changed and 53 in enhanced:
                    raise AssertionError(("enhanced texture: T# asked", case, [hex(x) for x in enhanced]))
                bound += len(handed)
            print(f"set_texture (enhanced, P0078): {CASES} cases as the faithful one, native textures bound "
                  f"without their T# ({bound} hand-offs)", flush=True)
            mem.view[0x026df2b4:0x026df2b8] = b"\x07\x00\x00\x00"
            lib.probe_set_image.argtypes = [C.c_uint64]
            lib.probe_set_image(mem.addr)
            V, U, U16 = C.c_void_p, C.c_uint32, C.c_uint16
            more = [(0x7de8c0, [V, U, U, V]), (0x7df250, [V, U, U]), (0x7df310, [V, U, V]), (0x7e1110, [V, U]),
                    (0x7df420, [V, U16, U, V]), (0x7df4b0, [V, U16, U, V]), (0x7df540, [V, U16, U, V]),
                    (0x7df5c0, [V, U16, U, V]), (0x7df630, [V, U, U, U])]
            for case in range(CASES):
                seed, which = rng.getrandbits(64), case % 9
                a, b, c = rng.randrange(0, 16), rng.randrange(0, 16), rng.randrange(0, 0x400)
                va, argt = more[which]
                if which == 0: a, b = rng.randrange(0, 7), rng.randrange(0, 16)
                if which == 1: b = rng.randrange(0, 4) << 13 | rng.randrange(1, 16)
                if 4 <= which <= 7: b = rng.randrange(0, 17 - a)
                if which == 8: a, b = rng.randrange(0, 7), rng.randrange(0, 20)
                smp = lib.probe_mem() + 0x18D00 + a + rng.randrange(0, 2) * 0x80
                results = []
                for side in ("orig", "recon"):
                    t = lib.probe_case_more(seed)
                    p = smp if 4 <= which <= 7 else t
                    if side == "orig":
                        fn = C.CFUNCTYPE(C.c_uint64 if which == 8 else None, *argt)(mem.addr + va)
                        args = {0: (a, b, p or None), 1: (a, b), 2: (a, p or None), 3: (a,), 8: (a, b, c)}.get(which, (a, b, p))
                        r = fn(lib.probe_device(), *args)
                        n0 = lib.probe_log(out)
                        lst = list(out[:n0]) + ([r] if which == 8 else [])
                    else:
                        lib.recon_more(lib.probe_device(), which, a, b, c, p)
                        n0 = lib.probe_log(out)
                        lst = list(out[:n0])
                    results.append((lst, bytes(probe)))
                if results[0] != results[1]:
                    (la, ma), (lb, mb) = results
                    raise AssertionError(("more", which, case, "log", [hex(x) for x in la], [hex(x) for x in lb],
                                          "memory", [hex(i) for i in range(size) if ma[i] != mb[i]][:8]))
            print(f"texture, sampler and constant-buffer setters (nine): {CASES} cases identical", flush=True)
            mem.view[0x01a1f4c0:0x01a1f4c8] = lib.probe_stencil_table().to_bytes(8, "little")
            for va in (0x7de4a0, 0x7de590, 0x7de640, 0x7e0de0):  # (begin_inherit's callees, recorders until now)
                unhook(mem, va)
            for i in range(8):  # (the stencil index tables: rows inside the probe's 0x400-byte table, and the 015d1cd0 rows)
                mem.view[0x018ded80 + i * 4:0x018ded84 + i * 4] = (i * 3 % 25).to_bytes(4, "little")
                mem.view[0x018dec70 + i * 4:0x018dec74 + i * 4] = (i % 8).to_bytes(4, "little")
            V, U, F = C.c_void_p, C.c_uint32, C.c_float
            st = [(0x7de4a0, [V, U]), (0x7de590, [V, U]), (0x7de640, [V, U]), (0x7de710, [V, C.c_uint8, F, F]),
                  (0x7de860, [V, U]), (0x7e0de0, [V, U, C.c_uint8]), (0x7e0f70, [V, U]), (0x7e0f90, [V, U]),
                  (0x7e2a80, [V, C.c_uint8])]
            for case in range(CASES):
                seed, which = rng.getrandbits(64), case % 9
                a, b = rng.randrange(0, 6), rng.randrange(0, 256)
                if which == 3: a = rng.randrange(0, 2)
                if which == 4: a = rng.choice((0xAD, 0xB0, 1, 2, 3))
                if which == 8: a = rng.randrange(0, 2)
                lo, hi = rng.choice((0.0, 0.25, 0.5, 0.75)), rng.choice((1.0, 0.5))
                va, argt = st[which]
                results = []
                for side in ("orig", "recon"):
                    lib.probe_case_state(seed, int(which in (2, 6, 7, 8)))
                    if side == "orig":
                        fn = C.CFUNCTYPE(None, *argt)(mem.addr + va)
                        args = {3: (a, lo, hi), 5: (a, b)}.get(which, (a,))
                        fn(lib.probe_device(), *args)
                    else:
                        lib.recon_state(lib.probe_device(), which, a, b, lo, hi)
                    k = lib.probe_log(out)
                    results.append((list(out[:k]), bytes(probe)))
                if results[0] != results[1]:
                    (la, ma), (lb, mb) = results
                    raise AssertionError(("state", which, case, "log", [hex(x) for x in la][:30], [hex(x) for x in lb][:30],
                                          "memory", [hex(i) for i in range(size) if ma[i] != mb[i]][:8]))
            print(f"render-state setters (nine): {CASES} cases identical", flush=True)
            o_dispatch = C.CFUNCTYPE(None, C.c_void_p, C.c_void_p, C.c_uint32, C.c_uint32, C.c_uint32, C.c_int32)(mem.addr + 0x7e0780)
            for case in range(CASES):
                seed = rng.getrandbits(64)
                cs = rng.choice((0, lib.probe_mem() + 0x18E00))
                x, y, z, wait = rng.randrange(0, 300), rng.randrange(0, 300), rng.randrange(1, 4), rng.choice((0, 1, 2))
                results = []
                for side in (o_dispatch, lib.recon_dispatch):
                    lib.probe_case_state(seed, 0)
                    side(lib.probe_device(), cs or None, x, y, z, wait)
                    k = lib.probe_log(out)
                    results.append((list(out[:k]), bytes(probe)))
                if results[0] != results[1]:
                    (la, ma), (lb, mb) = results
                    raise AssertionError(("dispatch", case, "log", [hex(x) for x in la], [hex(x) for x in lb],
                                          "memory", [hex(i) for i in range(size) if ma[i] != mb[i]][:8]))
            print(f"dispatch: {CASES} cases identical", flush=True)
            unhook(mem, 0x7dc270)  # (a recorder for the list sections until now)
            o_reset = C.CFUNCTYPE(None, C.c_void_p, C.c_uint8)(mem.addr + 0x7dc270)
            for case in range(CASES):
                seed, full = rng.getrandbits(64), rng.randrange(0, 2)
                results = []
                for side in (o_reset, lib.recon_reset):
                    lib.probe_case_state(seed, 1)
                    side(lib.probe_device(), full)
                    k = lib.probe_log(out)
                    results.append((list(out[:k]), bytes(probe)))
                if results[0] != results[1]:
                    (la, ma), (lb, mb) = results
                    raise AssertionError(("reset", case, "log", [hex(x) for x in la][:40], [hex(x) for x in lb][:40],
                                          "memory", [hex(i) for i in range(size) if ma[i] != mb[i]][:8]))
            print(f"reset_device_state: {CASES} cases identical", flush=True)
            unhook(mem, 0x7dfac0)  # (a recorder for set_render_targets' section)
            o_vp = C.CFUNCTYPE(None, C.c_void_p, *([C.c_uint32] * 4), C.c_float, C.c_float)(mem.addr + 0x7dfac0)
            o_vpo = C.CFUNCTYPE(None, C.c_void_p, *([C.c_uint32] * 4), C.c_float, C.c_float)(mem.addr + 0x7de370)
            for case in range(CASES):
                seed = rng.getrandbits(64)
                pair = (o_vp, lib.recon_viewport) if case & 1 else (o_vpo, lib.recon_viewport_only)
                x, y, w, h = (rng.randrange(0, 4096) for _ in range(4))
                z0, z1 = rng.choice((0.0, 0.25, 0.5)), rng.choice((1.0, 0.5, 0.75))
                results = []
                for side in pair:
                    lib.probe_case_state(seed, 0)
                    side(lib.probe_device(), x, y, w, h, z0, z1)
                    k = lib.probe_log(out)
                    results.append((list(out[:k]), bytes(probe)))
                if results[0] != results[1]:
                    (la, ma), (lb, mb) = results
                    raise AssertionError(("viewport", case, "log", [hex(v) for v in la], [hex(v) for v in lb],
                                          "memory", [hex(i) for i in range(size) if ma[i] != mb[i]][:8]))
            print(f"set_viewport_scissor, set_viewport: {CASES} cases identical", flush=True)
            o_fs = C.CFUNCTYPE(None, C.c_float, C.c_float, C.c_void_p, C.c_int32, C.c_int32)(mem.addr + 0x7e2cb0)
            for case in range(CASES):
                seed = rng.getrandbits(64)
                u, v = rng.choice((0.0, 0.5, 1.0, 0.125)), rng.choice((0.0, 0.25, 1.0))
                w, h = rng.randrange(1, 4096), rng.randrange(1, 4096)
                results = []
                for side in (o_fs, lib.recon_fullscreen):
                    lib.probe_case_fullscreen(seed)
                    side(u, v, lib.probe_device(), w, h)
                    k = lib.probe_log(out)
                    results.append((list(out[:k]), bytes(probe)))
                if results[0] != results[1]:
                    (la, ma), (lb, mb) = results
                    raise AssertionError(("fullscreen", case, "log", [hex(x) for x in la][:40], [hex(x) for x in lb][:40],
                                          "memory", [hex(i) for i in range(size) if ma[i] != mb[i]][:8]))
            print(f"draw_fullscreen: {CASES} cases identical", flush=True)
            o_vcb = C.CFUNCTYPE(None, C.c_void_p)(mem.addr + 0x7e2b50)
            for case in range(CASES):
                seed = rng.getrandbits(64)
                results = []
                for side in (o_vcb, lib.recon_vs_constant_block):
                    lib.probe_case_state(seed, 0)
                    side(lib.probe_device())
                    k = lib.probe_log(out)
                    results.append((list(out[:k]), bytes(probe)))
                if results[0] != results[1]:
                    (la, ma), (lb, mb) = results
                    raise AssertionError(("vs_constant_block", case, "log", [hex(x) for x in la][:40], [hex(x) for x in lb][:40],
                                          "memory", [hex(i) for i in range(size) if ma[i] != mb[i]][:8]))
            print(f"bind_vs_constant_block: {CASES} cases identical", flush=True)
            lib.probe_set_clear_entry(mem.addr + 0x7e2480)
            for case in range(CASES):
                seed, mask = rng.getrandbits(64), rng.randrange(0, 256)
                col = [rng.choice((0.0, 1.0, 0.5, 0.25)) for _ in range(4)]
                results = []
                for side in (lib.orig_clear, lib.recon_clear):
                    lib.probe_case_clear(seed)
                    side(*col, lib.probe_device(), mask)
                    k = lib.probe_log(out)
                    results.append((list(out[:k]), bytes(probe)))
                if results[0] != results[1]:
                    (la, ma), (lb, mb) = results
                    raise AssertionError(("clear", case, "log", [hex(x) for x in la][:60], [hex(x) for x in lb][:60],
                                          "memory", [hex(i) for i in range(size) if ma[i] != mb[i]][:8]))
            print(f"clear_color_targets: {CASES} cases identical", flush=True)
            o_cds = C.CFUNCTYPE(None, C.c_float, C.c_void_p, C.c_uint32, C.c_uint8)(mem.addr + 0x7e2760)
            o_clear = C.CFUNCTYPE(None, C.c_void_p, C.c_uint32)(mem.addr + 0x7e2a00)
            for case in range(CASES):
                seed, mask, which = rng.getrandbits(64), rng.randrange(0, 256), case & 1
                depth, st = rng.choice((0.0, 1.0, 0.5)), rng.randrange(0, 256)
                results = []
                for side in ("orig", "recon"):
                    lib.probe_case_clear(seed)
                    lib.probe_clear_values(seed)
                    if which == 0:
                        (o_cds if side == "orig" else lib.recon_cds)(depth, lib.probe_device(), mask, st)
                    else:
                        (o_clear if side == "orig" else lib.recon_cleardev)(lib.probe_device(), mask)
                    k = lib.probe_log(out)
                    results.append((list(out[:k]), bytes(probe)))
                if results[0] != results[1]:
                    (la, ma), (lb, mb) = results
                    k = next((i for i in range(min(len(la), len(lb))) if la[i] != lb[i]), min(len(la), len(lb)))
                    raise AssertionError(("clear2", which, case, "log", len(la), len(lb), k, [hex(x) for x in la][max(0, k - 8):k + 8], [hex(x) for x in lb][max(0, k - 8):k + 8],
                                          "memory", [hex(i) for i in range(size) if ma[i] != mb[i]][:8]))
            print(f"clear_depth_stencil, clear: {CASES} cases identical", flush=True)
            o_cdbd = C.CFUNCTYPE(None, C.c_void_p, C.c_void_p)(mem.addr + 0x7df850)
            for case in range(CASES):
                seed = rng.getrandbits(64)
                own = rng.random() < 0.3
                results = []
                for side in (o_cdbd, lib.recon_cdbd):
                    lib.probe_case_clear(seed)
                    t = lib.probe_device() + 0x26b0 if own else lib.probe_mem() + 0x17000
                    side(lib.probe_device(), t)
                    k = lib.probe_log(out)
                    results.append((list(out[:k]), bytes(probe)))
                if results[0] != results[1]:
                    (la, ma), (lb, mb) = results
                    k = next((i for i in range(min(len(la), len(lb))) if la[i] != lb[i]), min(len(la), len(lb)))
                    raise AssertionError(("cdbd", case, len(la), len(lb), k, [hex(x) for x in la][max(0, k - 8):k + 8], [hex(x) for x in lb][max(0, k - 8):k + 8],
                                          "memory", [hex(i) for i in range(size) if ma[i] != mb[i]][:8]))
            print(f"clear_depth_by_draw: {CASES} cases identical", flush=True)
            o_dec = C.CFUNCTYPE(C.c_uint8, C.c_void_p, C.c_void_p, C.c_uint32)(mem.addr + 0x7e2000)
            for case in range(CASES):
                seed, shift = rng.getrandbits(64), rng.randrange(0, 40)
                results = []
                for side in (o_dec, lib.recon_decompress):
                    lib.probe_case_clear(seed)
                    r = side(lib.probe_device(), lib.probe_mem() + 0x17000, shift)
                    k = lib.probe_log(out)
                    results.append((list(out[:k]) + [int(r)], bytes(probe)))
                if results[0] != results[1]:
                    (la, ma), (lb, mb) = results
                    k = next((i for i in range(min(len(la), len(lb))) if la[i] != lb[i]), min(len(la), len(lb)))
                    raise AssertionError(("decompress", case, len(la), len(lb), k, [hex(x) for x in la][max(0, k - 8):k + 8], [hex(x) for x in lb][max(0, k - 8):k + 8],
                                          "memory", [hex(i) for i in range(size) if ma[i] != mb[i]][:8]))
            print(f"decompress_target: {CASES} cases identical", flush=True)
            o_copy = C.CFUNCTYPE(None, C.c_void_p, C.c_void_p, C.c_void_p)(mem.addr + 0x7e0040)
            for case in range(CASES):
                seed = rng.getrandbits(64)
                results = []
                for side in (o_copy, lib.recon_copy):
                    lib.probe_case_clear(seed)
                    lib.probe_copy_shaders()
                    side(lib.probe_device(), lib.probe_mem() + 0x18A00, lib.probe_mem() + 0x17000)
                    k = lib.probe_log(out)
                    results.append((list(out[:k]), bytes(probe)))
                if results[0] != results[1]:
                    (la, ma), (lb, mb) = results
                    k = next((i for i in range(min(len(la), len(lb))) if la[i] != lb[i]), min(len(la), len(lb)))
                    raise AssertionError(("copy", case, len(la), len(lb), k, [hex(x) for x in la][max(0, k - 8):k + 8], [hex(x) for x in lb][max(0, k - 8):k + 8],
                                          "memory", [hex(i) for i in range(size) if ma[i] != mb[i]][:8]))
            print(f"copy_texture: {CASES} cases identical", flush=True)
            o_res = C.CFUNCTYPE(None, C.c_void_p, C.c_void_p, C.c_void_p)(mem.addr + 0x7e08a0)
            for case in range(CASES):
                seed = rng.getrandbits(64)
                results = []
                for side in (o_res, lib.recon_resolve):
                    lib.probe_case_clear(seed)
                    lib.probe_copy_shaders()
                    side(lib.probe_device(), lib.probe_mem() + 0x17000, lib.probe_device() + 0x26b0)
                    k = lib.probe_log(out)
                    results.append((list(out[:k]), bytes(probe)))
                if results[0] != results[1]:
                    (la, ma), (lb, mb) = results
                    k = next((i for i in range(min(len(la), len(lb))) if la[i] != lb[i]), min(len(la), len(lb)))
                    raise AssertionError(("resolve", case, len(la), len(lb), k, [hex(x) for x in la][max(0, k - 8):k + 8], [hex(x) for x in lb][max(0, k - 8):k + 8],
                                          "memory", [hex(i) for i in range(size) if ma[i] != mb[i]][:8]))
            print(f"resolve_depth: {CASES} cases identical", flush=True)
            o_cd = C.CFUNCTYPE(None, C.c_void_p, C.c_void_p, C.c_void_p)(mem.addr + 0x7e0ae0)
            for case in range(CASES):
                seed = rng.getrandbits(64)
                results = []
                for side in (o_cd, lib.recon_copy_depth):
                    lib.probe_case_clear(seed)
                    lib.probe_copy_shaders()
                    side(lib.probe_device(), lib.probe_mem() + 0x17000, lib.probe_device() + 0x26b0)
                    k = lib.probe_log(out)
                    results.append((list(out[:k]), bytes(probe)))
                if results[0] != results[1]:
                    (la, ma), (lb, mb) = results
                    k = next((i for i in range(min(len(la), len(lb))) if la[i] != lb[i]), min(len(la), len(lb)))
                    raise AssertionError(("copy_depth", case, len(la), len(lb), k, [hex(x) for x in la][max(0, k - 8):k + 8], [hex(x) for x in lb][max(0, k - 8):k + 8],
                                          "memory", [hex(i) for i in range(size) if ma[i] != mb[i]][:8]))
            print(f"copy_depth: {CASES} cases identical", flush=True)
            o_flush = C.CFUNCTYPE(None, C.c_void_p)(mem.addr + 0x7e03a0)
            o_unbind = C.CFUNCTYPE(None, C.c_void_p, C.c_void_p)(mem.addr + 0x7e1510)
            for case in range(CASES):
                seed, which = rng.getrandbits(64), case & 1
                t = rng.choice((lib.probe_mem() + 0x18C00, mem.addr + 0x026df2b4, lib.probe_mem() + 0x18C40))
                results = []
                for side in ("orig", "recon"):
                    lib.probe_case_clear(seed)
                    lib.probe_bound_textures(mem.addr + 0x026df2b4)
                    if which == 0: (o_flush if side == "orig" else lib.recon_flush)(lib.probe_device())
                    else: (o_unbind if side == "orig" else lib.recon_unbind)(lib.probe_device(), t)
                    k = lib.probe_log(out)
                    results.append((list(out[:k]), bytes(probe)))
                if results[0] != results[1]:
                    (la, ma), (lb, mb) = results
                    raise AssertionError(("flush/unbind", which, case, [hex(x) for x in la][:30], [hex(x) for x in lb][:30],
                                          "memory", [hex(i) for i in range(size) if ma[i] != mb[i]][:8]))
            print(f"gpu_flush_wait, unbind_texture_everywhere: {CASES} cases identical", flush=True)
            o_ob = C.CFUNCTYPE(None, C.c_void_p, C.c_void_p)(mem.addr + 0x7e12c0)
            o_oe = C.CFUNCTYPE(None, C.c_void_p, C.c_void_p)(mem.addr + 0x7e1390)
            for case in range(CASES):
                seed, end = rng.getrandbits(64), case & 1
                results = []
                for side in ("orig", "recon"):
                    q = lib.probe_query(seed)
                    if side == "orig": (o_oe if end else o_ob)(lib.probe_device(), q)
                    else: lib.recon_occlusion(lib.probe_device(), end, q)
                    k = lib.probe_log(out)
                    results.append((list(out[:k]), bytes(probe)))
                if results[0] != results[1]:
                    (la, ma), (lb, mb) = results
                    raise AssertionError(("occlusion", end, case, [hex(x) for x in la], [hex(x) for x in lb],
                                          "memory", [hex(i) for i in range(size) if ma[i] != mb[i]][:8]))
            print(f"occlusion_begin, occlusion_end: {CASES} cases identical", flush=True)
            o_pb = C.CFUNCTYPE(None, C.c_void_p, C.c_void_p)(mem.addr + 0x7e14b0)
            o_pe = C.CFUNCTYPE(None, C.c_void_p, C.c_void_p)(mem.addr + 0x7e14d0)
            for case in range(CASES):
                seed, end = rng.getrandbits(64), case & 1
                results = []
                for side in ("orig", "recon"):
                    q = lib.probe_query(seed)
                    if side == "orig": (o_pe if end else o_pb)(lib.probe_device(), q)
                    else: lib.recon_predicate(lib.probe_device(), end, q)
                    k = lib.probe_log(out)
                    results.append((list(out[:k]), bytes(probe)))
                if results[0] != results[1]:
                    (la, ma), (lb, mb) = results
                    raise AssertionError(("predicate", end, case, [hex(x) for x in la], [hex(x) for x in lb],
                                          "memory", [hex(i) for i in range(size) if ma[i] != mb[i]][:8]))
            print(f"predicate_begin, predicate_end: {CASES} cases identical", flush=True)
            base = len(HOOKS) + 1 + len(TARGET_HOOKS)
            for k, va in enumerate(LATE_HOOKS):
                hook(mem, va, lib.probe_hook(base + k))
            o_es = C.CFUNCTYPE(None, C.c_void_p)(mem.addr + 0x7dce80)
            for case in range(CASES):
                seed = rng.getrandbits(64)
                results = []
                for side in (o_es, lib.recon_end_and_submit):
                    lib.probe_case_state(seed, 0)
                    side(lib.probe_device())
                    k = lib.probe_log(out)
                    results.append((list(out[:k]), bytes(probe)))
                if results[0] != results[1]:
                    (la, ma), (lb, mb) = results
                    raise AssertionError(("end_and_submit", case, [hex(x) for x in la], [hex(x) for x in lb],
                                          "memory", [hex(i) for i in range(size) if ma[i] != mb[i]][:8]))
            for va in LATE_HOOKS:
                unhook(mem, va)
            print(f"cmdlist_end_and_submit: {CASES} cases identical", flush=True)
            base = len(HOOKS) + 1 + len(TARGET_HOOKS) + len(LATE_HOOKS)
            for k, va in enumerate(FLIP_HOOKS):
                hook(mem, va, lib.probe_hook(base + k))
            o_wf = C.CFUNCTYPE(None, C.c_void_p)(mem.addr + 0x7e5450)
            o_sd = C.CFUNCTYPE(C.c_bool, C.c_void_p)(mem.addr + 0x7e56c0)
            waited = 0
            for case in range(CASES):
                seed, which = rng.getrandbits(64), case & 1
                results = []
                for side in ("orig", "recon"):
                    lib.probe_case_flip(seed)
                    if which == 0: r = (o_wf if side == "orig" else lib.recon_wait_for_flip)(lib.probe_device())
                    else: r = bool((o_sd if side == "orig" else lib.recon_frame_submit_done)(lib.probe_device()))
                    lib.probe_flip_done()
                    k = lib.probe_log(out)
                    results.append((r, list(out[:k]), bytes(probe)))
                if which == 0 and 174 in results[0][1]: waited += 1
                if results[0] != results[1]:
                    (ra, la, ma), (rb, lb, mb) = results
                    raise AssertionError(("flip", which, case, ra, rb, [hex(x) for x in la][:40], [hex(x) for x in lb][:40],
                                          "memory", [hex(i) for i in range(size) if ma[i] != mb[i]][:8]))
            o_sh = C.CFUNCTYPE(C.c_bool, C.c_void_p)(mem.addr + 0x7e5330)
            for case in range(CASES):
                seed = rng.getrandbits(64)
                results = []
                for side in (o_sh, lib.recon_gfx_shutdown):
                    lib.probe_case_shutdown(seed)
                    r = bool(side(lib.probe_device()))
                    k = lib.probe_log(out)
                    results.append((r, list(out[:k]), bytes(probe)))
                if results[0] != results[1]:
                    (ra, la, ma), (rb, lb, mb) = results
                    raise AssertionError(("shutdown", case, ra, rb, [hex(x) for x in la][:40], [hex(x) for x in lb][:40],
                                          "memory", [hex(i) for i in range(size) if ma[i] != mb[i]][:8]))
            print(f"gfx_shutdown: {CASES} cases identical", flush=True)
            for va in FLIP_HOOKS:
                unhook(mem, va)
            print(f"wait_for_flip, frame_submit_done: {CASES} cases identical ({waited} waited on the queue)", flush=True)
            unhook(mem, 0x7e0780) if 0x7e0780 in ORIGINAL else None
            I = C.c_int32
            o_cc = C.CFUNCTYPE(None, C.c_void_p, C.c_void_p, I, I, I, I, C.c_void_p, I, I)(mem.addr + 0x7e05c0)
            for case in range(CASES):
                seed = rng.getrandbits(64)
                a = [rng.randrange(-20, 4096) for _ in range(6)]
                results = []
                for side in (o_cc, lib.recon_ccopy):
                    lib.probe_case_clear(seed)
                    g = lib.probe_device()
                    side(g, lib.probe_mem() + 0x18A00, a[0], a[1], a[2], a[3], lib.probe_mem() + 0x18B00, a[4], a[5])
                    k = lib.probe_log(out)
                    results.append((list(out[:k]), bytes(probe)))
                if results[0] != results[1]:
                    (la, ma), (lb, mb) = results
                    k = next((i for i in range(min(len(la), len(lb))) if la[i] != lb[i]), min(len(la), len(lb)))
                    raise AssertionError(("ccopy", case, len(la), len(lb), k, [hex(x) for x in la][max(0, k - 8):k + 8], [hex(x) for x in lb][max(0, k - 8):k + 8],
                                          "memory", [hex(i) for i in range(size) if ma[i] != mb[i]][:8]))
            print(f"compute_copy: {CASES} cases identical", flush=True)
            o_ft = C.CFUNCTYPE(None, C.c_void_p, C.c_void_p)(mem.addr + 0x7df6e0)
            lib.probe_case_flush_targets.argtypes = [C.c_uint64]
            lib.probe_case_flush_targets.restype = C.c_uint64
            seen_ft = 0
            for case in range(CASES):
                seed = rng.getrandbits(64)
                results = []
                for side in (o_ft, lib.recon_flush_targets):
                    st = lib.probe_case_flush_targets(seed)
                    side(lib.probe_device(), st)
                    if side is o_ft and lib.probe_calls(132): seen_ft += 1
                    k = lib.probe_log(out)
                    results.append((list(out[:k]), bytes(probe)))
                if results[0] != results[1]:
                    (la, ma), (lb, mb) = results
                    raise AssertionError(("flush_targets", case, [hex(x) for x in la][:40], [hex(x) for x in lb][:40],
                                          "memory", [hex(i) for i in range(size) if ma[i] != mb[i]][:8]))
            print(f"flush_render_targets: {CASES} cases identical ({seen_ft} flushed a target)", flush=True)
            lib.probe_set_misc_entry(mem.addr + 0x7e1b60)
            o_fr = C.CFUNCTYPE(None, C.c_void_p)(mem.addr + 0x7dcaf0)
            o_cbc = C.CFUNCTYPE(None, C.c_void_p, C.c_void_p, C.c_uint32, C.c_void_p, C.c_uint32)(mem.addr + 0x7e1d10)
            for case in range(CASES):
                seed, which = rng.getrandbits(64), case % 3
                col = [rng.choice((0.0, 1.0, 0.5, 0.25, 0.9)) for _ in range(4)]
                bits = rng.choice((8, 16, 32, 64, 0, 24, 128))
                x, y = rng.randrange(0, 0x10000), rng.randrange(0, 0x400)
                results = []
                for side in ("orig", "recon"):
                    lib.probe_case_clear(seed)
                    lib.probe_ring(seed)
                    p, q = lib.probe_mem() + 0x18A00, lib.probe_mem() + 0x18B00
                    if side == "orig":
                        if which == 0: o_fr(lib.probe_device())
                        elif which == 1: lib.orig_fast_clear(lib.probe_device(), *col, bits, y)
                        else: o_cbc(lib.probe_device(), p, x, q, y)
                    else:
                        lib.recon_misc(which, lib.probe_device(), *col, bits if which == 1 else x, y, p, q)
                    k = lib.probe_log(out)
                    results.append((list(out[:k]), bytes(probe)))
                if results[0] != results[1]:
                    (la, ma), (lb, mb) = results
                    k = next((i for i in range(min(len(la), len(lb))) if la[i] != lb[i]), min(len(la), len(lb)))
                    raise AssertionError(("misc", which, case, len(la), len(lb), k, [hex(v) for v in la][max(0, k - 8):k + 8], [hex(v) for v in lb][max(0, k - 8):k + 8],
                                          "memory", [hex(i) for i in range(size) if ma[i] != mb[i]][:8]))
            print(f"device_frame_reset, set_fast_clear_color, clear_by_compute: {CASES} cases identical", flush=True)
            lib.probe_set_fast_entry(mem.addr + 0x7e1ea0)
            for case in range(CASES):
                seed, slot = rng.getrandbits(64), rng.randrange(0, 8)
                col = [rng.choice((0.0, 1.0, 0.5, 0.25)) for _ in range(4)]
                results = []
                for side in (lib.orig_fast_clear_target, lib.recon_fast_clear):
                    lib.probe_case_clear(seed)
                    r = side(lib.probe_device(), *col, lib.probe_mem() + 0x17000, slot)
                    k = lib.probe_log(out)
                    results.append((list(out[:k]) + [r & 1], bytes(probe)))
                if results[0] != results[1]:
                    (la, ma), (lb, mb) = results
                    k = next((i for i in range(min(len(la), len(lb))) if la[i] != lb[i]), min(len(la), len(lb)))
                    raise AssertionError(("fast_clear", case, len(la), len(lb), k, [hex(v) for v in la][max(0, k - 8):k + 8], [hex(v) for v in lb][max(0, k - 8):k + 8],
                                          "memory", [hex(i) for i in range(size) if ma[i] != mb[i]][:8]))
            print(f"fast_clear_target: {CASES} cases identical", flush=True)
            o_fb = C.CFUNCTYPE(C.c_uint8, C.c_void_p)(mem.addr + 0x7dcb50)
            for case in range(CASES):
                seed = rng.getrandbits(64)
                results = []
                for side in (o_fb, lib.recon_frame_begin):
                    lib.probe_case_clear(seed)
                    lib.probe_ring(seed)
                    lib.probe_frame(seed)
                    r = side(lib.probe_device())
                    k = lib.probe_log(out)
                    results.append((list(out[:k]) + [r & 1], bytes(probe)))
                if results[0] != results[1]:
                    (la, ma), (lb, mb) = results
                    k = next((i for i in range(min(len(la), len(lb))) if la[i] != lb[i]), min(len(la), len(lb)))
                    raise AssertionError(("frame_begin", case, len(la), len(lb), k, [hex(v) for v in la][max(0, k - 8):k + 8], [hex(v) for v in lb][max(0, k - 8):k + 8],
                                          "memory", [hex(i) for i in range(size) if ma[i] != mb[i]][:8]))
            print(f"device_frame_begin: {CASES} cases identical", flush=True)
            o_pp = C.CFUNCTYPE(C.c_uint8, C.c_void_p, C.c_void_p)(mem.addr + 0x7e5590)
            for case in range(CASES):
                seed = rng.getrandbits(64)
                results = []
                for side in (o_pp, lib.recon_present):
                    lib.probe_case_clear(seed)
                    lib.probe_ring(seed)
                    lib.probe_frame(seed)
                    res = lib.probe_resolution(seed)
                    r = side(lib.probe_device(), res)
                    k = lib.probe_log(out)
                    results.append((list(out[:k]) + [r & 1], bytes(probe)))
                if results[0] != results[1]:
                    (la, ma), (lb, mb) = results
                    k = next((i for i in range(min(len(la), len(lb))) if la[i] != lb[i]), min(len(la), len(lb)))
                    raise AssertionError(("present", case, len(la), len(lb), k, [hex(v) for v in la][max(0, k - 8):k + 8], [hex(v) for v in lb][max(0, k - 8):k + 8],
                                          "memory", [hex(i) for i in range(size) if ma[i] != mb[i]][:8]))
            print(f"present_prepare: {CASES} cases identical", flush=True)


if __name__ == "__main__":
    main(sys.argv[1])
