"""Shared replay support for memory-manager units. Each test has its own mapped process."""
import ctypes as C
import struct

import replay

P, U8, U16, U32, U64 = C.c_void_p, C.c_uint8, C.c_uint16, C.c_uint32, C.c_uint64


class Calls:
    """Run the two implementations on the same addresses, restoring all watched data in between.

    Stubs live only in the private replay mapping. The caller owns the buffers given to watch().
    """
    def __init__(self, mem, lib, specs):
        self.mem, self.functions = mem, {}
        self.regions, self.callbacks, self.log = [], [], []
        self.calls = 0
        self.error = None
        lib.memory_block_function.argtypes = [U64]
        lib.memory_block_function.restype = P
        for va, name, ret, *args in specs:
            entry = lib.memory_block_function(int(va, 16))
            if not entry or name in self.functions:
                raise AssertionError(f"missing or duplicate entry {name}")
            self.functions[name] = mem.function(int(va, 16), ret, *args), C.CFUNCTYPE(ret, *args)(entry)

    def watch(self, ptr, size):
        self.regions.append((ptr, size))

    def globals(self, va, size):
        self.watch(self.mem.addr + va, size)

    def snapshot(self):
        return tuple(C.string_at(ptr, size) for ptr, size in self.regions)

    def restore(self, snapshot):
        for (ptr, size), data in zip(self.regions, snapshot):
            C.memmove(ptr, data, size)

    def stub(self, va, ret, args, action=None, *, record=True):
        def invoke(*values):
            try:
                if record:
                    self.log.append((va, values))
                return action(*values) if action else None
            except Exception as exc:
                # ctypes normally prints and swallows exceptions in callbacks.
                self.error = exc
                return 0
        fn = C.CFUNCTYPE(ret, *args)(invoke)
        self.callbacks.append(fn)
        dest = C.cast(fn, P).value
        self.mem[va:va + 12] = b"\x48\xb8" + struct.pack("<Q", dest) + b"\xff\xe0"

    def check(self, name, *args):
        self.calls += 1
        before = self.snapshot()
        original, faithful = self.functions[name]

        def run(fn):
            self.log.clear()
            ret = fn(*args)
            if self.error is not None:
                raise self.error
            return ret, list(self.log), self.snapshot()

        truth = run(original)
        self.restore(before)
        got = run(faithful)
        if truth[:2] != got[:2]:
            raise AssertionError((self.calls, name, args, "return/calls", truth[:2], got[:2]))
        for i, (a, b) in enumerate(zip(truth[2], got[2])):
            if a != b:
                off = next(j for j in range(len(a)) if a[j] != b[j])
                raise AssertionError((self.calls, name, args, "region", i, "offset", hex(off), a[off], b[off]))
        return got[0]


def run(eboot, source, specs, compare):
    with replay.tempdir() as tmp:
        lib = replay.build("memory_blocks_probe.cpp", tmp, ["evil/shared/engine/source/engine/memory/" + source])
        with replay.map_image(eboot) as mem:
            calls = Calls(mem, lib, specs)
            compare(calls)
            print(f"{source}: {calls.calls} comparisons, including all watched bytes and call traces")
