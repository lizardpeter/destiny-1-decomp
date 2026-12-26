"""Input lifecycle, update ownership and pad outputs, replayed against the original.

The callees see the same globals, and the test compares their inputs in order as well as
the return values and all bytes of the two pad buffers and the rest of InputGlobals.
"""
import ctypes as C
import random
import struct
import sys

import replay

FUNCTIONS = [
    ("ps4-0133", "000acef0", "input_globals_init"),
    ("ps4-0133", "000ad100", "input_globals_dispose"),
    ("ps4-0133", "000ad110", "input_keyboard_buffer_link"),
    ("ps4-0133", "000ad120", "input_take_update"),
    ("ps4-0133", "000ad140", "input_release_update"),
    ("ps4-0133", "000ad830", "input_update_owned"),
    ("ps4-0133", "000ad4e0", "input_clear_vibration"),
    ("ps4-0133", "000ae1e0", "gamepad_poll_all"),
]
G = 0x01ad40d0
END = G + 0xd30
CASES = 1024


def main(eboot):
    with replay.tempdir() as tmp, replay.map_image(eboot) as mem:
        lib = replay.build("input_lifecycle_probe.cpp", tmp, ["evil/shared/engine/source/engine/input/input_lifecycle.cpp"])
        signatures = [
            (lib.recon_init, C.c_bool), (lib.recon_dispose, None), (lib.recon_link, None, C.c_uint64),
            (lib.recon_take, C.c_uint32), (lib.recon_release, C.c_uint64), (lib.recon_owned, C.c_bool),
            (lib.recon_clear, None), (lib.recon_poll, None, C.c_int32, C.c_int32, C.c_void_p, C.c_void_p),
        ]
        calls = []
        for (_, va, name), (fn, result, *args) in zip(FUNCTIONS, signatures, strict=True):
            fn.argtypes, fn.restype = args, result
            calls.append((name, mem.function(int(va, 16), result, *args), fn))

        # Initialization passes a 14-byte description (the last two bytes of its slot are padding).
        # A callback can change initialized before the return, and poll writes the individual states.
        trace, callbacks = [], []

        def record(va, *args):
            trace.append((va, args, bytes(mem[G:END])))

        def register(description):
            record(0xf2bb0, C.string_at(description, 14))
            return buffer_id

        def update(initial):
            record(0xacf80, initial)
            mem[G] = after_update

        def poll(slot, elapsed, state):
            record(0xae0c0, slot, elapsed, state)
            start = state - mem.addr
            mem[start:start + 0xc0] = bytes([slot + 1]) * 0xc0
            return bool(poll_mask & (1 << slot))

        def current_thread():
            record(0xf7c30)
            return thread

        def hook(va, fn, result=None, *types):
            callback = C.CFUNCTYPE(result, *types)(fn)
            callbacks.append(callback)
            mem[va:va + 12] = b"\x48\xb8" + struct.pack("<Q", C.cast(callback, C.c_void_p).value) + b"\xff\xe0"

        guard = C.c_uint64(0x31502)
        struct.pack_into("<Q", mem.view, 0x01a1f100, C.addressof(guard))
        host_memset = C.CDLL(None).memset
        host_memset.restype = C.c_void_p
        host_memset.argtypes = [C.c_void_p, C.c_int, C.c_size_t]
        hook(0x012aa980, host_memset, host_memset.restype, *host_memset.argtypes)
        hook(0xf2bb0, register, C.c_uint32, C.c_void_p)
        for address in (0xf6550, 0xada40, 0xadbd0):
            hook(address, lambda address=address: record(address))
        hook(0xacf80, update, None, C.c_int32)
        hook(0xf4a60, lambda a, b: record(0xf4a60, a, b), None, C.c_uint64, C.c_uint32)
        hook(0xf7c30, current_thread, C.c_uint64)
        hook(0xae260, lambda *args: record(0xae260, *args), None, C.c_bool, C.c_int32, C.c_void_p, C.c_void_p)
        hook(0xae0c0, poll, C.c_bool, C.c_uint32, C.c_int32, C.c_void_p)

        rng = random.Random(0xacef0)
        for case in range(CASES):
            state = bytearray(rng.randbytes(END - G))
            state[0] = rng.choice((0, 1, 255))
            index = (case >> 4) & 1
            base = 0x10 + index * 0x3b0
            for slot in range(4):
                state[base + slot] = rng.choice((1, 255)) if case & (1 << slot) else 0
            thread = rng.choice((0, 1, 0x7fffffff, 0xffffffff80000001, 0xffffffffffffffff))
            owner = rng.choice((0, thread & 0xffffffff, rng.getrandbits(32)))
            struct.pack_into("<iI", state, 0x770, index, owner)
            buffer_id = rng.getrandbits(32)
            after_update = rng.choice((0, 1, 128))
            poll_mask = rng.randrange(16)
            count = rng.choice((-1, 0, 1, 2, 3, 4))
            ms = rng.choice((-1, 0, 16, 100, 0x7fffffff))
            connected = mem.addr + G + base
            inputs = [(), (), (rng.getrandbits(64),), (), (), (), (), (ms, count, connected, connected + 16)]
            for (name, original, recon), args in zip(calls, inputs, strict=True):
                observations = []
                for side in (original, recon):
                    mem[G:END] = state
                    trace.clear()
                    result = side(*args)
                    observations.append((result, bytes(mem[G:END]), trace.copy()))
                if observations[0] != observations[1]:
                    raise AssertionError((name, case, [obs[0] for obs in observations],
                                          [[event[:2] for event in obs[2]] for obs in observations]))
        print(f"input_lifecycle: {len(calls)} functions, {CASES} cases each identical", flush=True)


if __name__ == "__main__":
    main(sys.argv[1])
