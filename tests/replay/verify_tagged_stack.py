"""Compare whole arenas, then mix both versions on the same 16-byte head."""
import concurrent.futures
import ctypes as C
import random
import struct
import sys
import threading

import replay

P = C.c_void_p
SPECS = [
    ("000f2150", "stack_replace_link", P, P),
    ("000f2160", "stack_push", None, P),
    ("000f21b0", "stack_push_many", None, C.c_int32, P),
    ("000f2220", "stack_pop", P),
    ("000f2280", "stack_pop_all", P),
]
FUNCTIONS = [("ps4-0133", va, name) for va, name, *_ in SPECS]


def sequential(pairs):
    rng = random.Random(0xf2160)
    buf = C.create_string_buffer(0x400)
    head = (C.addressof(buf) + 15) & ~15
    for trial in range(4096):
        buf.raw = rng.randbytes(len(buf))
        nodes = [head + 32 + i * 16 for i in range(32)]
        rng.shuffle(nodes)
        n = trial % 16
        count = rng.choice([n, 0, 0xffffffff, 1 << 31])
        generation = rng.choice([0xffffffff, 0, 1, rng.getrandbits(32)])
        struct.pack_into("<QII", buf, head - C.addressof(buf), nodes[0] if n else 0, generation, count)
        for i in range(n):
            C.c_void_p.from_address(nodes[i]).value = nodes[i + 1] if i + 1 < n else None
        to_push = (P * 16)(*nodes[16:])
        args = [(nodes[20], nodes[1]), (head, nodes[16]), (head, trial % 18 - 1, to_push), (head,), (head,)]
        for (name, original, faithful), inputs in zip(pairs, args, strict=True):
            before = bytes(buf)
            result = original(*inputs)
            expected = bytes(buf)
            C.memmove(buf, before, len(buf))
            got = faithful(*inputs)
            if got != result or bytes(buf) != expected:
                raise AssertionError((name, trial, result, got))
            C.memmove(buf, before, len(buf))


def mixed(pairs):
    # Keep every node alive, and never reuse one during concurrent pops.
    total = 4096
    nodes = C.create_string_buffer(16 * (total + 2))
    head = (C.addressof(nodes) + 15) & ~15
    addresses = [head + 16 * (i + 1) for i in range(total)]
    barrier = threading.Barrier(4, timeout=30)

    def worker(index, add):
        side = 1 + (index & 1)
        barrier.wait()
        if add:
            for p in addresses[index::4]:
                pairs[1][side](head, p)
            return []
        return [pairs[3][side](head) for _ in addresses[index::4]]

    with concurrent.futures.ThreadPoolExecutor(max_workers=4) as pool:
        list(pool.map(lambda i: worker(i, True), range(4)))
        fields = struct.unpack("<QII", C.string_at(head, 16))
        if fields[0] not in addresses or fields[1:] != (total, total):
            raise AssertionError(("push", fields))
        popped = [p for group in pool.map(lambda i: worker(i, False), range(4)) for p in group]
    fields = struct.unpack("<QII", C.string_at(head, 16))
    if set(popped) != set(addresses) or fields != (0, 2 * total, 0):
        raise AssertionError(("pop", len(set(popped)), fields))


def main(eboot):
    with replay.tempdir() as tmp, replay.map_image(eboot) as mem:
        lib = replay.build("index_list_probe.cpp", tmp, ["evil/shared/engine/source/engine/containers/tagged_stack.cpp"])
        lib.container_entry.argtypes, lib.container_entry.restype = [C.c_uint64], P
        pairs = []
        for va, name, result, *args in SPECS:
            fn = lib.container_entry(int(va, 16))
            if not fn:
                raise AssertionError(name)
            original = mem.function(int(va, 16), result, P, *args)
            pairs.append((name, original, C.CFUNCTYPE(result, P, *args)(fn)))
        sequential(pairs)
        mixed(pairs)
    print("tagged stack: 20,480 calls matched and 4,096 nodes recovered once each across four threads")


if __name__ == "__main__":
    main(sys.argv[1])
