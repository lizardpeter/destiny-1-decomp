"""native/src/pc_cxx_runtime.cpp (the executable's exceptions, unwinder and RTTI) against libc.prx's own C++
runtime, on the executable's code (native replay, replay.py).

1. The unwind table: every function the executable's .eh_frame_hdr lists, decoded by readelf (binutils), row for
   row: the CFA and the saved registers at the first and the last address of each row.
2. The executable's JSON library is what throws and catches: it throws an int when its heap fails, runs cleanups,
   throws again out of handlers, and its two parse functions catch everything and answer 0x80848102. Both images are
   mapped and relocated; every import the code needs is bound. Texts are parsed, copied and assigned with every
   single allocation failing in turn, and with every allocation from a point on failing, first with libc.prx's
   runtime behind the imports, then with the native one: the return value, each allocation, free, exception
   allocated, handler entered (with the object: the int, or a standard exception's what()) and left, with its
   address in the executable, every byte of the heap, and the callee-saved registers must be the same.
3. Exceptions nothing catches (thrown outside the parse functions), and one that has to pass a host function: both
   runtimes must stop the process.
"""
import ctypes as C
import os
import pathlib
import re
import signal
import struct
import subprocess
import sys

import replay

FUNCTIONS = []
RUNTIME = ["__cxa_allocate_exception", "__cxa_throw", "__cxa_rethrow", "__cxa_begin_catch", "__cxa_end_catch",
           "__cxa_call_unexpected", "__gxx_personality_v0", "_Unwind_Resume", "_ZSt14_Xlength_errorPKc",
           "_ZSt14_Xout_of_rangePKc", "_ZSt11_Xbad_allocv"]
OBJECTS = ["_ZTVN10__cxxabiv117__class_type_infoE", "_ZTVN10__cxxabiv120__si_class_type_infoE",
           "_ZTVN10__cxxabiv121__vmi_class_type_infoE", "_ZTIi"]
# the JSON library (names made up, from what the functions do)
JSON_INITIALIZE, JSON_ALLOC, VALUE_SET, VALUE_COPY, PARSE_READER, PARSE_TEXT = \
    0xf92690, 0xf92010, 0xf92950, 0xf93340, 0xf95590, 0xf95650
JSON_GLOBALS = (0x2957cc8, 0x2957ce8)
PARSE_VALUE_CALL = 0xf955e1  # PARSE_READER's call of the value parser, inside its catch (...)
TERMINATED = 0xffffff06      # the probe's answer when the executable called std::terminate
SPARE = 0x18d5000            # unused bytes after the code segment
LIBC_FPRINTF = 0x116f0       # what libc.prx reports an uncaught exception with
LIBC_MALLOC, LIBC_FREE, LIBC_CALLOC, LIBC_REALLOC = 0x580, 0x590, 0x5a0, 0x5b0  # libc.prx's calls to its replaceable allocator

TEXTS = [
    b'{"name": "a string longer than the sixteen bytes kept inline", "list": [1, -2, 3.5, true, false, null, "x"], '
    b'"empty": {}, "none": []}',
    b'[[[["deep", {"a": [{"b": "' + b"long " * 40 + b'"}]}]], 1], {"k": "v", "k2": "another long enough string value"}]',
    b'{"b": 1, "a": 2, "d": 3, "c": 4, "e": {"z": [], "y": [[], {}]}, "a very long key, longer than sixteen": "z"}',
    b'[1, 2, {"broken": [true, "unterminated',
    b'"just a string that needs memory of its own"',
    b'"' + b"\\u20ac\\n\\\\" * 30 + b'"',
]


class Elf:
    """Segments, relocations and symbols of an SCE module."""

    def __init__(self, path):
        d = self.data = pathlib.Path(path).read_bytes()
        phoff, = struct.unpack_from("<Q", d, 0x20)
        count, = struct.unpack_from("<H", d, 0x38)
        self.ph = [struct.unpack_from("<IIQQQQQQ", d, phoff + 56 * i) for i in range(count)]
        dyn = next(p for p in self.ph if p[0] == 2)
        lib = next(p[2] for p in self.ph if p[0] == 0x61000000)
        self.eh_frame_hdr = next(p[3] for p in self.ph if p[0] == 0x6474e550)
        self.text_size = next(p[5] for p in self.ph if p[0] == 1)
        tags = {}
        for o in range(dyn[2], dyn[2] + dyn[5], 16):
            tag, val = struct.unpack_from("<QQ", d, o)
            tags.setdefault(tag, val)
        strings, symbols = lib + tags[0x61000035], lib + tags[0x61000039]

        def symbol(i):  # (NID, value or None when imported)
            name, _, _, shndx, value, _ = struct.unpack_from("<IBBHQQ", d, symbols + 24 * i)
            end = d.index(b"\0", strings + name)
            return d[strings + name:end].decode().split("#")[0], value if value and shndx else None
        self.exports = dict(symbol(i) for i in range(tags[0x6100003f] // 24))
        self.relocations = []  # (slot, type, NID, value, addend)
        for table, size in ((0x6100002f, 0x61000031), (0x61000029, 0x6100002d)):
            for o in range(lib + tags[table], lib + tags[table] + tags[size], 24):
                slot, info, addend = struct.unpack_from("<QQq", d, o)
                self.relocations.append((slot, info & 0xffffffff, *symbol(info >> 32), addend))

    def bytes_at(self, va, size):
        off = next(p[2] + va - p[3] for p in self.ph if p[0] == 1 and p[3] <= va < p[3] + p[5])
        return self.data[off:off + size]


def nid_names():
    names = {}
    for line in (replay.ROOT / "records" / "import_names.tsv").read_text().splitlines():
        f = line.split("\t")
        if len(f) > 2:
            names[f[0]] = f[2]
    return names


# ------------------------------------------------------------------ the unwind table

class Row(C.Structure):
    _fields_ = [("first", C.c_uint64), ("last", C.c_uint64), ("cfa_reg", C.c_uint32), ("cfa_offset", C.c_int32),
                ("saved", C.c_uint32), ("offset", C.c_int32 * 17)]


REGISTERS = {"rbx": 3, "rbp": 6, "rsp": 7, "r12": 12, "r13": 13, "r14": 14, "r15": 15, "ra": 16}


def readelf_rows(elf, tmp):
    """The rows readelf decodes from the executable's .eh_frame, given to it as a section of an ELF file."""
    hdr = elf.eh_frame_hdr
    start = hdr + 4 + struct.unpack("<i", elf.bytes_at(hdr + 4, 4))[0]
    count, = struct.unpack("<I", elf.bytes_at(hdr + 8, 4))
    names = b"\0.eh_frame\0.shstrtab\0"
    frames = elf.bytes_at(start, hdr - start)
    head = struct.pack("<16sHHIQQQIHHHHHH", b"\x7fELF\2\1\1", 2, 62, 1, 0, 0, 64 + len(frames) + len(names), 0, 64, 0, 0, 64, 3, 2)
    sections = bytes(64) + struct.pack("<IIQQQQIIQQ", 1, 1, 2, start, 64, len(frames), 0, 0, 8, 0) + \
        struct.pack("<IIQQQQIIQQ", 11, 3, 0, 0, 64 + len(frames), len(names), 0, 0, 1, 0)
    path = pathlib.Path(tmp) / "eh_frame.elf"
    path.write_bytes(head + frames + names + sections)
    out = subprocess.Popen(["readelf", "--debug-dump=frames-interp", str(path)], stdout=subprocess.PIPE,
                           stderr=subprocess.DEVNULL, text=True)
    rows, functions, columns, low, end, ours = [], 0, [], 0, None, []

    def finish():
        nonlocal functions
        if end is not None and low < start:  # (others: functions the linker dropped, with no address left)
            if not ours:  # (no instructions of its own: the common row, the one every CIE here has)
                ours.append(Row(first=low, cfa_reg=7, cfa_offset=8, saved=1 << 16))
                ours[0].offset[16] = -8
            for row, after in zip(ours, [r.first for r in ours[1:]] + [end]):
                row.last = after - 1
                if after > row.first:
                    rows.append(row)
            functions += 1
    for line in out.stdout:
        m = re.search(r" (CIE|FDE) (?:.*pc=([0-9a-f]+)\.\.([0-9a-f]+))?", line)
        if m:
            finish()
            low, end, ours = int(m[2] or "0", 16), int(m[3], 16) if m[3] else None, []
        elif line.lstrip().startswith("LOC"):
            columns = line.split()[2:]
        elif end is not None and (f := line.split()) and f[1:] != ["ZERO", "terminator"]:
            m = re.fullmatch(r"(\w+)([+-]\d+)", f[1])
            row = Row(first=int(f[0], 16), cfa_reg=REGISTERS[m[1]], cfa_offset=int(m[2]))
            for name, rule in zip(columns, f[2:], strict=True):
                if rule != "u":
                    if rule[0] != "c":
                        raise AssertionError(f"rule {rule} is not a saved register")
                    row.saved |= 1 << REGISTERS[name]
                    row.offset[REGISTERS[name]] = int(rule[1:])
            if not ours and row.first != low:
                raise AssertionError("first row is not at the function's start")
            ours.append(row)
    finish()
    out.wait()
    return rows, functions, count


def check_table(lib, elf, tmp):
    rows, functions, count = readelf_rows(elf, tmp)
    if functions != count:
        raise AssertionError(f"{functions} functions decoded, {count} listed")
    array = (Row * len(rows))(*rows)
    bad = lib.probe_rows(array, len(rows), replay.IMAGE_BASE)
    if bad >= 0:
        r = rows[bad]
        raise AssertionError(f"row {r.first:08x}..{r.last:08x} differs from readelf's (CFA r{r.cfa_reg}+{r.cfa_offset}, saved {r.saved:#x})")
    print(f"C++ runtime: {functions} functions of the unwind table, {len(rows)} rows as readelf has them", flush=True)


# ------------------------------------------------------------------ the executable's code on either runtime

class Images:
    """The executable and libc.prx mapped, relocated and bound to the probe."""

    def __init__(self, lib, eboot, exe, libc, exe_elf, libc_elf):
        self.lib, self.exe, self.libc, self.libc_elf = lib, exe, libc, libc_elf
        self.names = nid_names()
        self.nids = {n: nid for nid, n in self.names.items()}
        self.keep, self.stubs, self.runtime_slots = [], {}, []
        self.spare = SPARE + 64
        self.guard = C.c_uint64(0x5151)
        self.values = [(C.c_uint64 * 4)(), (C.c_uint64 * 4)()]  # (values know their parent: the same two for every run)
        for i, (mem, elf) in enumerate(((exe, exe_elf), (libc, libc_elf))):
            lib.probe_module(i, mem.addr, mem.size, elf.text_size, mem.addr + elf.eh_frame_hdr)
            for slot, kind, nid, value, addend in elf.relocations:
                if kind == 8:
                    v = mem.addr + addend
                elif kind == 16:
                    v = 1  # (the module's number: the probe has one block of thread storage)
                elif kind in (1, 6, 7):
                    name = self.names.get(nid, nid)
                    if value is not None:
                        v = mem.addr + value
                    elif name in RUNTIME + OBJECTS:
                        self.runtime_slots.append((slot, name, addend if kind == 1 else 0))
                        continue
                    elif name == "__stack_chk_guard":
                        v = C.addressof(self.guard)
                    else:
                        v = lib.probe_function(name.encode()) or self.unbound(name)
                    v += addend if kind == 1 else 0
                else:
                    raise AssertionError(f"relocation type {kind}")
                struct.pack_into("<Q", mem.view, slot, v)
        tls = next(p for p in libc_elf.ph if p[0] == 7)
        lib.probe_tls_image(libc.addr + tls[3], tls[5])
        for stub, name in ((LIBC_MALLOC, b"malloc"), (LIBC_FREE, b"free"), (LIBC_CALLOC, b"calloc"), (LIBC_REALLOC, b"realloc"),
                           (LIBC_FPRINTF, b"fprintf")):
            libc[stub:stub + 14] = b"\xff\x25\0\0\0\0" + struct.pack("<Q", lib.probe_function(name))
        # PARSE_READER's call goes through a jump that changes its arguments and, having no frame, is not seen
        # by an unwinder: any function can so be run under that catch (...)
        exe[SPARE:SPARE + 24] = b"\x49\xba" + bytes(8) + b"\x48\xbe" + bytes(8) + b"\x41\xff\xe2\xcc"
        self.parse_call = bytes(exe[PARSE_VALUE_CALL:PARSE_VALUE_CALL + 5])

    def unbound(self, name):
        if name not in self.stubs:  # mov rdi, name; mov rax, probe_unbound; jmp rax
            text = C.create_string_buffer(name.encode())
            self.keep.append(text)
            code = b"\x48\xbf" + struct.pack("<Q", C.addressof(text)) + b"\x48\xb8" + \
                struct.pack("<Q", C.cast(self.lib.probe_unbound, C.c_void_p).value) + b"\xff\xe0"
            self.exe[self.spare:self.spare + len(code)] = code
            self.stubs[name] = self.exe.addr + self.spare
            self.spare += 24
        return self.stubs[name]

    def bind(self, native):
        def address(name):
            if native:
                a = self.lib.probe_native(name.encode(), name in OBJECTS)
            else:
                a = self.libc.addr + self.libc_elf.exports[self.nids[name]]
            assert a, name
            return a
        self.lib.probe_runtime(*(address(n) for n in ("__cxa_allocate_exception", "__cxa_begin_catch", "__cxa_end_catch")))
        for slot, name, addend in self.runtime_slots:
            v = self.lib.probe_function(b"wrap:" + name.encode()) or address(name) + addend
            struct.pack_into("<Q", self.exe.view, slot, v)

    def call(self, va, *args):
        kept = C.c_uint64()
        r = self.lib.probe_call(self.exe.addr + va, *args, *([0] * (3 - len(args))), C.byref(kept))
        if not kept.value:
            raise AssertionError(f"{va:08x} did not keep the callee-saved registers")
        return r & 0xffffffff

    def under_catch(self, va, value, argument):
        """va(value, argument) run inside PARSE_READER's catch (...)."""
        struct.pack_into("<Q", self.exe.view, SPARE + 2, self.exe.addr + va)
        struct.pack_into("<Q", self.exe.view, SPARE + 12, argument)
        struct.pack_into("<i", self.exe.view, PARSE_VALUE_CALL + 1, SPARE - PARSE_VALUE_CALL - 5)
        r = self.call(PARSE_READER, value, 0, 0)
        self.exe[PARSE_VALUE_CALL:PARSE_VALUE_CALL + 5] = self.parse_call
        return r

    def start(self):
        """A fresh heap and the library initialised on it; two null values."""
        self.lib.probe_reset()
        self.exe[JSON_GLOBALS[0]:JSON_GLOBALS[1]] = bytes(JSON_GLOBALS[1] - JSON_GLOBALS[0])
        self.initializer = C.c_uint64()
        self.parameters = (C.c_uint64 * 4)(self.lib.probe_heap(), 0, 0, 0)
        for v in self.values:
            v[:] = (0, 0, 0, 0)
        if self.call(JSON_INITIALIZE, C.addressof(self.initializer), C.addressof(self.parameters)):
            raise AssertionError("the JSON library did not initialise")

    def outcome(self):
        events, arena = C.c_void_p(), C.c_void_p()
        n = self.lib.probe_events(C.byref(events))
        used = self.lib.probe_arena(C.byref(arena))
        return C.string_at(events, 24 * n), C.string_at(arena, used)


def list_too_long(images, value):
    """Makes the empty list of `value` claim the most entries a list can have."""
    C.c_uint64.from_address(C.c_uint64.from_address(value + 0x10).value + 0x10).value = 0x555555555555554


def scenarios(images):
    """(name, function that runs it and returns the results), each run from a fresh start."""
    def parse(text):
        def run():
            v = C.addressof(images.values[0])
            images.arm()
            r = images.call(PARSE_TEXT, v, C.cast(C.c_char_p(text), C.c_void_p).value, len(text))
            return r, images.values[0][3] & 0xffffffff
        return run

    def copy(text, over, long_list=False):
        def run():
            a, b = (C.addressof(v) for v in images.values)
            images.call(PARSE_TEXT, a, C.cast(C.c_char_p(text), C.c_void_p).value, len(text))
            images.call(PARSE_TEXT, b, C.cast(C.c_char_p(over), C.c_void_p).value, len(over))
            if long_list:
                list_too_long(images, b)
            images.arm()
            r = images.under_catch(VALUE_COPY, b, a)
            return r, images.values[1][3] & 0xffffffff
        return run
    for i, text in enumerate(TEXTS):
        yield f"parse text {i}", parse(text)
        if i != 3:
            for over in (b"null", b"[1]", b'["another string of some length", {"q": 1}]', b'{"name": [1, 2], "x": "y"}'):
                yield f"copy text {i} over {over.decode()}", copy(text, over)
    yield "copy into a list with no room", copy(b"[1, 2, 3]", b"[]", True)


def run_all(images, native):
    images.bind(native)
    results = {}
    for name, run in scenarios(images):
        fail, failures = (-1, 0), 0
        plan = [fail]
        while plan:
            fail = plan.pop()
            images.start()
            images.arm = lambda: images.lib.probe_fail(*fail)
            r = run()
            used = images.lib.probe_allocations()
            images.lib.probe_fail(-1, 0)
            if r[0] != TERMINATED:  # (what is left can still be taken apart)
                for v in images.values:
                    images.call(VALUE_SET, C.addressof(v), 0)
            results[name, fail] = r, *images.outcome()
            if fail == (-1, 0):
                plan = [(n, after) for n in range(used) for after in (0, 1)]
    return results


def compare(images):
    theirs = run_all(images, False)
    ours = run_all(images, True)
    if theirs.keys() != ours.keys():
        raise AssertionError("the runs do not have the same allocations")
    sites, thrown, entered, caught, ended, texts = {3: set(), 4: set(), 5: set()}, 0, 0, 0, 0, set()
    for key, (result, events, arena) in theirs.items():
        if ours[key][0] != result:
            raise AssertionError(f"{key}: results {ours[key][0]}, with libc.prx {result}")
        if ours[key][1] != events:
            a, b = ([e[i:i + 24] for i in range(0, len(e), 24)] for e in (ours[key][1], events))
            i = next((i for i, (x, y) in enumerate(zip(a, b)) if x != y), min(len(a), len(b)))
            raise AssertionError(f"{key}: event {i} is {[struct.unpack('<QQQ', x) for x in a[i:i + 1]]}, "
                                 f"with libc.prx {[struct.unpack('<QQQ', x) for x in b[i:i + 1]]}")
        if ours[key][2] != arena:
            i = next(i for i, (x, y) in enumerate(zip(arena, ours[key][2])) if x != y)
            raise AssertionError(f"{key}: the heap differs at {i:#x}: {ours[key][2][i:i + 32].hex()}, with libc.prx {arena[i:i + 32].hex()}")
        for i in range(0, len(events), 24):
            kind, a, b = struct.unpack_from("<QQQ", events, i)
            if kind in sites:
                sites[kind].add(a - images.exe.addr)
            thrown += kind == 3
            entered += kind == 4
            if kind == 4:
                texts.add(b)
        caught += result[0] == 0x80848102
        ended += result[0] == TERMINATED
    if len(texts) != 2:
        raise AssertionError("not both an int and a standard exception were caught")
    print(f"C++ runtime: {len(theirs)} runs of the executable's JSON library as with libc.prx's runtime: {thrown} ints thrown, "
          f"{entered} handlers entered, {caught} runs answered by the parser's catch (...), {ended} ended by std::terminate; {len(sites[3])} throw sites, "
          f"{len(sites[4])} catch and {len(sites[5])} end-of-catch sites", flush=True)


def ends_by_abort(run):
    """run() in a child process: whether it aborted, and what it wrote."""
    r, w = os.pipe()
    pid = os.fork()
    if not pid:
        os.dup2(w, 2)
        run()
        os._exit(0)
    os.close(w)
    text = b""
    while part := os.read(r, 4096):
        text += part
    os.close(r)
    _, status = os.waitpid(pid, 0)
    return os.WIFSIGNALED(status) and os.WTERMSIG(status) == signal.SIGABRT, text.decode()


def check_stops(images):
    base = images.exe.addr

    def outside():  # a throw with only specifications above it
        images.start()
        images.lib.probe_fail(0, 1)
        images.call(JSON_ALLOC, 100)

    def copy_outside():  # with a handler that throws again above it, and cleanups, but nothing that keeps it
        images.start()
        v = [C.addressof(x) for x in images.values]
        images.call(PARSE_TEXT, v[0], C.cast(C.c_char_p(TEXTS[0]), C.c_void_p).value, len(TEXTS[0]))
        images.lib.probe_fail(6, 0)
        images.call(VALUE_COPY, v[1], v[0])

    def across_host():  # the reader the parser calls is a host function that calls code of the executable that throws
        images.start()
        images.lib.probe_fail(0, 1)
        reader = C.CFUNCTYPE(C.c_int, C.c_void_p, C.c_void_p)(lambda *_: images.call(JSON_ALLOC, 100))
        images.call(PARSE_READER, C.addressof(images.values[0]), C.cast(reader, C.c_void_p).value, 0)

    def length_error():  # helpers called in functions with no handler: string growth past its limit
        images.start()
        images.call(0x100b5b0, 0, 0)
    for native in (False, True):
        images.bind(native)
        for run in (outside, copy_outside, across_host, length_error):
            aborted, text = ends_by_abort(run)
            said = "uncaught exception of type " + ("std::length_error" if run is length_error else "int (-1)") if native else \
                "Terminating due to uncaught exception"
            if not aborted or said not in text or (not native and "libc.prx raised 0xa0020008" not in text):
                raise AssertionError(f"{run.__name__} with {'the native' if native else 'libc.prx'}'s runtime: aborted {aborted}, wrote {text!r}")
            if native and run is across_host and f"{base + 0xf92010 + 0x58:#x}" not in text:
                raise AssertionError(f"the log does not name the throwing frame: {text!r}")
    print("C++ runtime: 4 exceptions nothing catches end the process with either runtime", flush=True)


def main(eboot):
    exe_elf, libc_elf = Elf(eboot), Elf(replay.libc_path(eboot))
    with replay.tempdir() as tmp:
        lib = replay.build("cxx_runtime_probe.cpp", tmp, ["../native/src/pc_cxx_runtime.cpp"])
        lib.probe_function.restype = lib.probe_native.restype = lib.probe_heap.restype = C.c_uint64
        lib.probe_call.restype = lib.probe_events.restype = lib.probe_arena.restype = C.c_uint64
        lib.probe_call.argtypes = [C.c_uint64] * 4 + [C.c_void_p]
        lib.probe_module.argtypes = [C.c_int] + [C.c_uint64] * 4
        lib.probe_runtime.argtypes = [C.c_uint64] * 3
        lib.probe_tls_image.argtypes = [C.c_uint64] * 2
        lib.probe_fail.argtypes = [C.c_int64, C.c_int]
        lib.probe_allocations.restype = lib.probe_rows.restype = C.c_int64
        lib.probe_rows.argtypes = [C.c_void_p, C.c_int64, C.c_uint64]
        with replay.map_image(eboot) as exe, replay.map_libc(eboot) as libc:
            images = Images(lib, eboot, exe, libc, exe_elf, libc_elf)
            check_table(lib, exe_elf, tmp)
            compare(images)
            check_stops(images)


if __name__ == "__main__":
    main(sys.argv[1])
