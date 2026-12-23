"""native/src/pc_libc_stdio.cpp (the executable's C streams) against libc.prx's own stdio (native replay,
replay.py: map_libc).

The probe drives libc.prx's functions and the native ones with the same random sequences of calls (fopen with every
kind of mode and path, fread, fwrite, fputs, fgetc, fseek / fseeko, ftell / ftello, ferror, fflush, fclose, the
formatted output, puts, perror, getchar, the standard streams). libc.prx's imports are answered as d1-native answers
them, on a folder of its own. Results, errno and data must be identical at every call, the files and the text on
standard output and error after every sequence. The runs: ordinary; no file longer than 100,000 bytes (writes
that fail or are cut short); standard output and error full (every write fails); the standard streams
closed and their places taken over by fopen; and the 256 places of the stream table filled. These are C library functions, not
the executable's: no record.
"""
import ctypes as C
import struct
import sys

import replay

FUNCTIONS = []
OBJECTS = ["_Stdin", "_Stdout", "_Stderr"]
ALLOCATOR = {b"malloc": 0xb4a68, b"free": 0xb4a70}  # libc.prx's pointers to the allocator in use
STEPS = 60
# (what, seed, sequences, standard output full, file size limit, streams closed)
RUNS = [("ordinary", 1, 6000, 0, 0, 0), ("file size limit", 2, 2000, 0, 100000, 0),
        ("full output", 3, 2000, 1, 0, 0), ("standard streams closed", 4, 2000, 0, 0, 1)]


def link(eboot, mem, probe):
    """libc.prx's symbolic relocations: its own exports to themselves, and its imports to the probe's answers;
    its allocator is the host's; anything else is a trap. Returns its exports, NID -> address."""
    data = replay.libc_path(eboot).read_bytes()
    phoff, = struct.unpack_from("<Q", data, 0x20)
    count, = struct.unpack_from("<H", data, 0x38)
    dyn = dlib = None
    for i in range(count):
        ptype, _, off, _, _, filesz, _, _ = struct.unpack_from("<IIQQQQQQ", data, phoff + 56 * i)
        if ptype == 2: dyn = (off, filesz)
        elif ptype == 0x61000000: dlib = off
    tags = {}
    for o in range(dyn[0], dyn[0] + dyn[1], 16):
        tag, val = struct.unpack_from("<qQ", data, o)
        if tag == 0: break
        tags.setdefault(tag, val)
    strings, symbols = dlib + tags[0x61000035], dlib + tags[0x61000039]

    def symbol(i):
        name, _, _, section, value, _ = struct.unpack_from("<IBBHQQ", data, symbols + 24 * i)
        at = strings + name
        return data[at:data.index(b"\0", at)].split(b"#")[0], mem.addr + value if value and section else 0

    exports = dict(symbol(i) for i in range(tags[0x6100003f] // 24))
    # DT_SCE_RELA / RELASZ, JMPREL / PLTRELSZ; R_X86_64_64, GLOB_DAT, JUMP_SLOT
    for table, size in ((0x6100002f, 0x61000031), (0x61000029, 0x6100002d)):
        for o in range(dlib + tags[table], dlib + tags[table] + tags[size], 24):
            where, info, addend = struct.unpack_from("<QQq", data, o)
            if info & 0xffffffff not in (1, 6, 7) or where == 0xb4498: continue  # (the stack guard: map_libc)
            nid, value = symbol(info >> 32)
            value = probe.probe_import(nid) or value or probe.probe_trap()
            struct.pack_into("<Q", mem.view, where, value + addend)
    for name, where in ALLOCATOR.items():
        struct.pack_into("<Q", mem.view, where, probe.probe_import(probe.probe_nid(name)))
    return exports


def main(eboot):
    with replay.tempdir() as tmp:
        lib = replay.build("libc_stdio_probe.cpp", tmp, ["../native/src/pc_libc_stdio.cpp", "../native/src/pc_libc_printf.cpp",
                                                        "../native/src/file_device.cpp"])
        lib.probe_import.restype = lib.probe_trap.restype = C.c_uint64
        lib.probe_import.argtypes = [C.c_char_p]
        lib.probe_function.restype = lib.probe_report.restype = C.c_char_p
        lib.probe_nid.restype = C.c_char_p
        lib.probe_nid.argtypes = [C.c_char_p]
        lib.probe_setup.argtypes = [C.c_void_p, C.c_char_p]
        lib.probe_run.restype = C.c_uint64
        lib.probe_run.argtypes = [C.c_uint64, C.c_uint64, C.c_uint64, C.c_int, C.c_uint64, C.c_int]
        with replay.map_libc(eboot) as mem:
            exports = link(eboot, mem, lib)
            names = []
            while (name := lib.probe_function(len(names))) is not None: names.append(name)
            names += [o.encode() for o in OBJECTS]
            addresses = (C.c_uint64 * len(names))(*(exports[lib.probe_nid(n)] for n in names))
            lib.probe_setup(addresses, str(tmp).encode())

            def fail(what):
                raise AssertionError(what + ":\n" + lib.probe_report().decode("utf-8", "replace"))

            opened = lib.probe_many()
            if opened < 0: fail("filling the stream table")
            total = 0
            for what, seed, count, full, limit, closed in RUNS:
                bad = lib.probe_run(seed, count, STEPS, full, limit, closed)
                if bad: fail(f"{what}: sequence {bad - 1} of seed {seed}")
                total += count
            print(f"libc stdio: {total} sequences of {STEPS} calls identical to libc.prx's streams, {opened} streams open at once",
                  flush=True)


if __name__ == "__main__":
    main(sys.argv[1])
