"""external_libraries/havok/platform_thread.cpp (hkCriticalSection, hkSemaphore and the engine's thread-safe Havok allocator)
against the original (native replay, replay.py): the same console calls, messages, stops for the debugger, results and
objects over random states and failures. The enhanced overrides (P0118) make the PC's calls and never the console's: the
allocator's must try the lock as often and hold it around the same question; the locks' own calls are checked one by one.
"""
import ctypes as C
import struct
import sys

import replay

FUNCTIONS = [("ps4-0133", va, name) for va, name in (
    ("010137b0", "critical_section_create"), ("00c40900", "semaphore_create"), ("00c40a20", "semaphore_destroy"),
    ("00c40ab0", "semaphore_acquire"), ("00c40bb0", "semaphore_release"), ("010136d0", "allocator_destroy"),
    ("01013740", "allocator_destroy_extended"), ("0021aa20", "allocator_lock"), ("0021aaa0", "allocator_unlock"),
    ("0021aaf0", "allocator_block_alloc"), ("0021abc0", "allocator_block_free"), ("0021aca0", "allocator_buffer_alloc"),
    ("0021ad70", "allocator_buffer_free"), ("0021ae50", "allocator_buffer_realloc"), ("0021af40", "allocator_block_alloc_batch"),
    ("0021b020", "allocator_block_free_batch"), ("0021b100", "allocator_statistics"), ("0021b1c0", "allocator_allocated_size"),
    ("0021b2a0", "allocator_reset_peak"), ("0021b390", "allocator_collect"), ("0021b470", "allocator_collect_some"),
    ("0021b550", "allocator_set_soft_limit"), ("0021b630", "allocator_soft_limit"), ("0021b710", "allocator_can_alloc"),
    ("0021b7f0", "allocator_walk"), ("0021b930", "allocator_set_scrub"), ("0021ba20", "allocator_add_to_snapshot"))]
CASES = 3000
# in the probe's order: pthread_mutexattr_init, settype, mutex init, destroy, trylock, lock, unlock, condattr_init, cond init,
# destroy, wait, signal, printf, perror
PATCHED = [0x012ab520, 0x012ab530, 0x012aaa60, 0x012aaa70, 0x012ab4f0, 0x012ab500, 0x012ab510, 0x012abe70, 0x012abe80,
           0x012abe90, 0x012abea0, 0x012abeb0, 0x012aab90, 0x012ab4e0]


def check(name, said):
    fields, calls = said.split("|", 1)
    count, most, handle, condition, section, spins = fields.split()
    calls = calls.splitlines()
    assert len(calls) == 1, said
    call = calls[0].split()
    if name == "critical_section_create": assert calls == ["PC mutex 1 1"] and section == "5000" and int(spins) == int(most) % 2**32, said
    elif name == "semaphore_create": assert call == ["PC", "semaphore", count, most, "1"] and handle == "7000" and condition == "0", said
    elif name == "semaphore_destroy": assert calls == ["PC semaphore end 1"] and handle == "0", said
    elif name == "semaphore_acquire": assert calls == ["PC wait 1 1 0"], said
    elif name == "semaphore_release": assert call[:3] == ["PC", "fill", "1"] and -1 <= int(call[3]) <= 3, said
    return call[-1]


def main(eboot):
    with replay.tempdir() as tmp:
        lib = replay.build("havok_thread_probe.cpp", tmp, [
            "external_libraries/havok/platform_thread.cpp", "../enhanced/external_libraries/havok/platform_thread.cpp"], trap_native=True)
        lib.probe_fn.restype = C.c_uint64
        lib.probe_faithful.argtypes = lib.probe_allocator.argtypes = [C.c_int, C.c_uint64, C.c_uint64]
        lib.probe_enhanced.argtypes = [C.c_int, C.c_uint64]
        lib.probe_enhanced.restype = lib.probe_log.restype = C.c_char_p
        lib.probe_start()
        with replay.map_image(eboot) as mem:
            for i, va in enumerate(PATCHED):
                mem[va:va + 12] = b"\x48\xb8" + struct.pack("<Q", lib.probe_fn(i)) + b"\xff\xe0"
            guard = C.c_uint64(0x5151)
            struct.pack_into("<Q", mem.view, 0x01a1f100, C.addressof(guard))
            for which, (_, va, name) in enumerate(FUNCTIONS):
                original, last = mem.addr + int(va, 16), set()
                for case in range(CASES):
                    said = lib.probe_faithful(which, case, original)
                    assert not said, (name, case, lib.probe_log(0).decode(), lib.probe_log(1).decode())
                    if name.startswith("allocator"):
                        said = lib.probe_allocator(which, case, original)
                        assert not said, (name, case, "enhanced", said, lib.probe_log(0).decode(), lib.probe_log(1).decode())
                    else: last.add(check(name, lib.probe_enhanced(which, case).decode()))
                if name == "semaphore_release": assert last == {"-1", "0", "1", "2", "3"}, last
                print(f"{name}: {CASES} cases identical, enhanced checked", flush=True)


if __name__ == "__main__":
    main(sys.argv[1])
