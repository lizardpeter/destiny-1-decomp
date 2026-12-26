"""Compare scalar and pointer math calls on a common arena, including pointer identity and write extent."""
import ctypes as C
import struct


class MathReplay:
    def __init__(self, image, lib, specs):
        self.pairs = {}
        self.calls = 0
        lib.math_entry.argtypes = [C.c_uint64]
        lib.math_entry.restype = C.c_void_p
        for va, name, result, *inputs in specs:
            address = lib.math_entry(int(va, 16))
            if not address:
                raise AssertionError(f"missing or duplicate faithful entry for {name}")
            self.pairs[name] = (image.function(int(va, 16), result, *inputs),
                                C.CFUNCTYPE(result, *inputs)(address), result)

    def check(self, arena, name, *args):
        original, faithful, result = self.pairs[name]
        self.calls += 1
        before = bytes(arena)
        expected = original(*args)
        after = bytes(arena)
        C.memmove(arena, before, len(before))
        actual = faithful(*args)
        current = bytes(arena)
        if result in (C.c_float, C.c_double):
            fmt = "<f" if result == C.c_float else "<d"
            expected, actual = (struct.pack(fmt, x) for x in (expected, actual))
        if expected != actual or after != current:
            pos = next((i for i, (a, b) in enumerate(zip(after, current)) if a != b), None)
            raise AssertionError(f"{name} call {self.calls}, args {args}, expected {expected!r}, "
                                 f"got {actual!r}, first differing byte {pos}, input {before.hex()}")
        C.memmove(arena, before, len(before))
