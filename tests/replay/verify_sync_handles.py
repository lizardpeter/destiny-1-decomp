"""Check manager state, queue callback order and every handle category."""
import ctypes as C
import random
import struct
import sys

import replay
from memory_calls import Calls, P, U8, U16, U32, U64

I = C.c_int32
GLOBAL = 0x25d11b8
SPECS = [
    ("000f5fd0", "sync_get_parameter", None, P),
    ("000f6530", "sync_manager_active", U8),
    ("000f6810", "sync_flush_pending", None),
    ("000f6830", "sync_take_sequence", I),
    ("000f6850", "sync_pending_after", U8, I),
    ("000f6870", "sync_mark_requested", None),
    ("000f6880", "sync_set_bits", None, P, I),
    ("000f6960", "sync_clear_bits", None, P, I),
    ("000f6b40", "sync_get_queue", P),
    ("000f6b70", "sync_register_type1", U32, P),
    ("000f6c30", "sync_register_type2", U32, P),
    ("000f6d00", "sync_register_type3", U32, P),
    ("000f6d70", "sync_register_type4", U32, P),
    ("000f6e50", "sync_register_type5", U32, P),
    ("000f6ed0", "sync_handle_result", U32, U32),
    ("000f6f90", "sync_record_type1", P, U32),
    ("000f6fc0", "sync_record_type3", P, U32),
    ("000f6ff0", "sync_record_type4", P, U32),
    ("000f7020", "sync_payload_type3", P, U32),
    ("000f7040", "sync_payload_type4", P, U32),
    ("000f5f00", "sync_manager_init", None, U64),
    ("000f5ff0", "sync_manager_stop", None),
    ("000f68c0", "sync_reserve_slots", None, I, P),
    ("000f69a0", "sync_attach_thread", None, I, U64),
    ("000f6a10", "sync_detach_thread", None, I),
    ("000f6ac0", "sync_thread_slot", I),
    ("000f6b00", "sync_thread_attached", U8),
    ("000f74c0", "sync_record6_init", None, P, U32, U32, P),
    ("000f6550", "sync_activate_groups", None),
    ("000f60b0", "sync_rewind_groups", None, I),
]
FUNCTIONS = [("ps4-0133", va, name) for va, name, *_ in SPECS]


def compare(t):
    rng = random.Random(0xf6b70)
    buf = C.create_string_buffer(0x3400)
    ptr = C.addressof(buf)
    global_slot = P.from_address(t.mem.addr + GLOBAL)
    t.watch(ptr, len(buf))
    t.globals(GLOBAL, 8)
    global_slot.value = None
    t.check("sync_manager_active")

    def flush(queue):
        t.log.append(("queue", bytes(buf[:0xe78])))
        U8.from_address(queue + 1).value = 0
        if replace:
            global_slot.value = ptr + 32

    def submit(queue, seq, handle, parameter):
        t.log.append(("before result", bytes(buf[:0xe78])))
        return (handle ^ parameter) & 0xffffffff

    t.stub(0xf3bd0, None, [P], flush)
    t.stub(0xf33f0, U32, [P, I, U32, U64], submit)
    for trial in range(1024):
        buf.raw = rng.randbytes(len(buf))
        global_slot.value = ptr
        values = [-1, 0, 1, 15, 16, 0x7fffffff, -0x80000000, rng.randrange(-100, 100)]
        counter, limit = rng.choices(values, k=2)
        struct.pack_into("<BBxxii", buf, 0, trial & 1, trial & 2, counter, limit)
        buf[0x19] = (trial >> 2) & 1
        replace = False
        t.check("sync_get_parameter", ptr + 0x3210)
        t.check("sync_manager_active")
        t.check("sync_take_sequence")
        t.check("sync_pending_after", rng.choice(values))
        t.check("sync_mark_requested")
        t.check("sync_get_queue")
        t.check("sync_flush_pending")
        bits = [0, 31, 32, 63, 63] + rng.choices(range(64), k=19)
        struct.pack_into("<24i", buf, 0x3240, *bits)
        for name in ("sync_set_bits", "sync_clear_bits"):
            t.check(name, ptr + 0x3240, trial % 26 - 1)

        sizes = (80, 4, 12, 34, 10, 3)
        for typ, off in enumerate((0x38, 0x7c0, 0x828, 0x950, 0xd98), 1):
            global_slot.value = ptr
            replace = trial % 7 == 0
            buf[0x19] = trial & 1
            cap = sizes[typ - 1]
            index = rng.choice((0, cap - 1, cap, rng.randrange(cap)))
            struct.pack_into("<ii", buf, 4, counter, limit)
            struct.pack_into("<I", buf, off, index)
            t.check(f"sync_register_type{typ}", ptr + 0x3280)

        global_slot.value = ptr
        category = trial % 16
        index = rng.randrange(sizes[category - 1]) if 1 <= category <= 6 else 0
        t.check("sync_handle_result", (rng.randrange(16) << 28) | (category << 24) | index)
        for _, name, *_ in SPECS[15:20]:
            t.check(name, rng.getrandbits(32))


    # Redirect the two original TLS displacements into the guarded test buffer.
    tls = ptr + 0x33c0
    thread = t.thread_base
    U64.from_address(t.mem.addr + 0x1a1f220).value = tls - thread
    U64.from_address(t.mem.addr + 0x1a1f228).value = tls + 8 - thread
    guard = U64(0x23456789)
    P.from_address(t.mem.addr + 0x1a1f100).value = C.addressof(guard)

    def allocate(tag, count, size, mode, label, out):
        t.log.append(("allocate", tag, count, size, mode, label, U16.from_address(out).value))
        U16.from_address(out).value = trial
        return raw

    def fill(dst, byte, size):
        if not ptr <= dst <= ptr + len(buf) - size:
            raise AssertionError(("fill", dst, size))
        return C.memset(dst, byte, size)

    def observe(*args):
        t.log.append(("state", bytes(buf[:0x3220])))

    replace = False
    t.stub(0xaf710, P, [U16, U32, U64, U32, P, P], allocate, record=False)
    t.stub(0x12aa980, P, [P, I, U64], fill)
    t.stub(0xf3380, None, [P, U64], observe)
    t.stub(0xf3e00, None, [P], observe)
    for trial in range(256):
        buf.raw = rng.randbytes(len(buf))
        raw = ptr + trial % 128
        t.check("sync_manager_init", rng.getrandbits(64))
        global_slot.value = ptr
        buf.raw = rng.randbytes(len(buf))
        buf[0] = trial & 1
        buf[0x19] = trial & 2
        struct.pack_into("<ii", buf, 4, 0, 0)
        if trial % 4 == 0:
            struct.pack_into("<II", buf, 0x3110, 0, 0)
        t.check("sync_reserve_slots", trial % 41, ptr + 0x3250)
        slot = trial % 32
        I.from_address(tls).value = trial % 35 - 1
        t.check("sync_thread_attached")
        t.check("sync_attach_thread", slot, rng.getrandbits(64))
        t.check("sync_thread_attached")
        t.check("sync_thread_slot")
        t.check("sync_detach_thread", slot)
        t.check("sync_thread_attached")
        t.check("sync_thread_slot")
        t.check("sync_record6_init", ptr + 0x30c8, rng.getrandbits(32), rng.getrandbits(32), ptr)
        t.check("sync_manager_stop")
        t.check("sync_manager_stop")

    # Exercise the full group walk, including holes and dropping multiple
    # sequences. The type 6 constructor runs directly on both sides.
    def group_event(*args):
        t.log.append(("group", bytes(buf[4:12]), bytes(buf[0x30c8:0x3110])))

    for va in (0xf2bc0, 0xf4a90, 0xf4ce0):
        t.stub(va, None, [P, U32, U32, P], group_event)
    t.stub(0xf5730, None, [P, U32, P], group_event)
    for va in (0xf2c50, 0xf4b30, 0xf57b0, 0xf4e20, 0xf7070, 0xf3870):
        t.stub(va, None, [P], group_event)
    t.stub(0xf3610, None, [P, I], group_event)
    layout = [(0x38, 80, 24), (0x7c0, 4, 24), (0x828, 12, 24),
              (0x950, 34, 32), (0xd98, 10, 16), (0xe40, 3, 16)]
    for trial in range(512):
        buf.raw = rng.randbytes(len(buf))
        global_slot.value = ptr
        seq, limit = rng.randrange(6), rng.randrange(6)
        struct.pack_into("<ii", buf, 4, seq, limit)
        buf[0x19] = trial & 1
        for off, capacity, stride in layout:
            count = rng.choice((0, capacity, rng.randrange(capacity)))
            struct.pack_into("<I", buf, off, count)
            for i in range(count):
                struct.pack_into("<i", buf, off + 8 + i * stride, rng.randint(-1, 5))
        before = bytes(buf)
        t.check("sync_activate_groups")
        if trial % 3 == 0:
            buf.raw = before
        buf[0x19] = trial & 1
        t.check("sync_rewind_groups", rng.randrange(6))


def main(eboot):
    with replay.tempdir() as tmp, replay.map_image(eboot) as mem:
        lib = replay.build("memory_blocks_probe.cpp", tmp, [
            "evil/shared/engine/source/engine/core/sync_handles.cpp",
            "../tests/replay/sync_thread_probe.cpp"])
        lib.sync_thread_base.restype = P
        calls = Calls(mem, lib, SPECS)
        calls.thread_base = lib.sync_thread_base()
        compare(calls)
        print(f"sync handles: {calls.calls} comparisons of manager, TLS slots, callbacks and returns")


if __name__ == "__main__":
    main(sys.argv[1])
