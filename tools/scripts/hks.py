#!/usr/bin/env python3
"""Reader and disassembler for Destiny's compiled scripts: Havok Script bytecode, Lua 5.1 format 14.

A chunk (as the X360 internal alpha stores it, big-endian):

    header   "\\x1bLua", 0x51, 14, then 8 bytes: endianness (0 big), sizeof int, size_t, Instruction and
             number (4 each), integral flag (0: float numbers), 7, 0
    types    u32 count, then {u32 id, string name} per type (13: TNIL .. TSTRUCT)
    function the main function, then a trailer u32 1, u32 0

A function: u32 upvalues, u32 parameters, u8 vararg flags, u32 max stack, u32 instruction count, padding to a
4-byte boundary of the chunk (filled with 0x5f), the instructions; u32 constant count, each a type byte and
its value (0 nil, 1 boolean byte, 3 number f32, 4 string, 2 light userdata and 11 ui64: 8 bytes); u32 debug
flag, and when it is set: u32 line count, u32 local count, u32 upvalue name count, u32 first line, u32 last
line, string source, string name, a u32 line per instruction, each local {string, u32 start pc, u32 end pc},
the upvalue names; then u32 child function count and the children. A string is a u32 length that counts its
NUL (0 = no string) and the bytes.

An instruction is A (8 bits at 0), C (9 bits at 8), B (8 bits at 17) and the opcode (7 bits at 25); Bx is C and
B together (17 bits), sBx = Bx - 65535. C at or above 256 names constant C - 256. These sizes and the opcode
numbering are Havok Script's, as the open-source hksc compiler (github.com/Jake-NotTheMuss/hksc,
src/lopcodes.h and lopcodes.def) gives them, without the bit-operation opcodes it adds only for Black Ops III:
the alpha's code uses opcodes up to GETGLOBAL_MEM (91), and with that table every DATA word follows an
instruction that takes one and the code reads as the constants say (docs/mission-scripts.md).
"""
import struct
from dataclasses import dataclass, field

SIGNATURE = b"\x1bLua"
VERSION, FORMAT = 0x51, 14
HEADER_FLAGS = bytes([0, 4, 4, 4, 4, 0, 7, 0])
TRAILER = struct.pack(">II", 1, 0)
BITRK = 256
MAXARG_SBX = (1 << 17) - 1 >> 1

# (name, mode, B argument, C argument). Argument kinds: N unused, U used, R register, K constant,
# RK register or constant, UK constant or jump offset.
OPCODES = [
    ("GETFIELD", "ABC", "R", "K"),
    ("TEST", "ABC", "N", "U"),
    ("CALL_I", "ABC", "U", "U"),
    ("CALL_C", "ABC", "U", "U"),
    ("EQ", "ABC", "RK", "RK"),
    ("EQ_BK", "ABC", "RK", "RK"),
    ("GETGLOBAL", "ABx", "K", "N"),
    ("MOVE", "ABC", "R", "N"),
    ("SELF", "ABC", "R", "RK"),
    ("RETURN", "ABC", "U", "N"),
    ("GETTABLE_S", "ABC", "R", "RK"),
    ("GETTABLE_N", "ABC", "R", "RK"),
    ("GETTABLE", "ABC", "R", "RK"),
    ("LOADBOOL", "ABC", "U", "U"),
    ("TFORLOOP", "ABC", "N", "U"),
    ("SETFIELD", "ABC", "K", "RK"),
    ("SETTABLE_S", "ABC", "RK", "RK"),
    ("SETTABLE_S_BK", "ABC", "RK", "RK"),
    ("SETTABLE_N", "ABC", "RK", "RK"),
    ("SETTABLE_N_BK", "ABC", "RK", "RK"),
    ("SETTABLE", "ABC", "RK", "RK"),
    ("SETTABLE_BK", "ABC", "RK", "RK"),
    ("TAILCALL_I", "ABC", "U", "U"),
    ("TAILCALL_C", "ABC", "U", "U"),
    ("TAILCALL_M", "ABC", "U", "U"),
    ("LOADK", "ABx", "K", "N"),
    ("LOADNIL", "ABC", "R", "N"),
    ("SETGLOBAL", "ABx", "K", "N"),
    ("JMP", "AsBx", "UK", "N"),
    ("CALL_M", "ABC", "U", "U"),
    ("CALL", "ABC", "U", "U"),
    ("INTRINSIC_INDEX", "ABC", "U", "U"),
    ("INTRINSIC_NEWINDEX", "ABC", "U", "U"),
    ("INTRINSIC_SELF", "ABC", "U", "U"),
    ("INTRINSIC_INDEX_LITERAL", "ABC", "U", "U"),
    ("INTRINSIC_NEWINDEX_LITERAL", "ABC", "U", "U"),
    ("INTRINSIC_SELF_LITERAL", "ABC", "U", "U"),
    ("TAILCALL", "ABC", "U", "U"),
    ("GETUPVAL", "ABC", "U", "N"),
    ("SETUPVAL", "ABC", "U", "N"),
    ("ADD", "ABC", "RK", "RK"),
    ("ADD_BK", "ABC", "RK", "RK"),
    ("SUB", "ABC", "RK", "RK"),
    ("SUB_BK", "ABC", "RK", "RK"),
    ("MUL", "ABC", "RK", "RK"),
    ("MUL_BK", "ABC", "RK", "RK"),
    ("DIV", "ABC", "RK", "RK"),
    ("DIV_BK", "ABC", "RK", "RK"),
    ("MOD", "ABC", "RK", "RK"),
    ("MOD_BK", "ABC", "RK", "RK"),
    ("POW", "ABC", "RK", "RK"),
    ("POW_BK", "ABC", "RK", "RK"),
    ("NEWTABLE", "ABC", "U", "U"),
    ("UNM", "ABC", "R", "N"),
    ("NOT", "ABC", "R", "N"),
    ("LEN", "ABC", "R", "N"),
    ("LT", "ABC", "RK", "RK"),
    ("LT_BK", "ABC", "RK", "RK"),
    ("LE", "ABC", "RK", "RK"),
    ("LE_BK", "ABC", "RK", "RK"),
    ("CONCAT", "ABC", "U", "U"),
    ("TESTSET", "ABC", "R", "U"),
    ("FORPREP", "AsBx", "UK", "N"),
    ("FORLOOP", "AsBx", "UK", "N"),
    ("SETLIST", "ABC", "U", "UK"),
    ("CLOSE", "ABC", "N", "N"),
    ("CLOSURE", "ABx", "U", "N"),
    ("VARARG", "ABC", "U", "N"),
    ("TAILCALL_I_R1", "ABC", "U", "U"),
    ("CALL_I_R1", "ABC", "U", "U"),
    ("SETUPVAL_R1", "ABC", "U", "N"),
    ("TEST_R1", "ABC", "N", "U"),
    ("NOT_R1", "ABC", "R", "N"),
    ("GETFIELD_R1", "ABC", "R", "K"),
    ("SETFIELD_R1", "ABC", "K", "RK"),
    ("NEWSTRUCT", "ABC", "U", "U"),
    ("DATA", "ABx", "UK", "N"),
    ("SETSLOTN", "ABC", "N", "U"),
    ("SETSLOTI", "ABC", "U", "RK"),
    ("SETSLOT", "ABC", "U", "RK"),
    ("SETSLOTS", "ABC", "U", "R"),
    ("SETSLOTMT", "ABC", "U", "RK"),
    ("CHECKTYPE", "ABx", "U", "N"),
    ("CHECKTYPES", "ABx", "U", "N"),
    ("GETSLOT", "ABC", "R", "U"),
    ("GETSLOTMT", "ABC", "R", "U"),
    ("SELFSLOT", "ABC", "R", "U"),
    ("SELFSLOTMT", "ABC", "R", "U"),
    ("GETFIELD_MM", "ABC", "R", "K"),
    ("CHECKTYPE_D", "ABx", "U", "N"),
    ("GETSLOT_D", "ABC", "R", "U"),
    ("GETGLOBAL_MEM", "ABx", "K", "N")
]
NAMES = [o[0] for o in OPCODES]


class FormatError(ValueError):
    pass


@dataclass
class Function:
    upvalues: int
    parameters: int
    vararg: int
    max_stack: int
    code: list
    constants: list
    debug: bool = False
    first_line: int = 0
    last_line: int = 0
    source: str = None
    name: str = None
    lines: list = field(default_factory=list)
    locals: list = field(default_factory=list)       # (name, start pc, end pc)
    upvalue_names: list = field(default_factory=list)
    children: list = field(default_factory=list)

    def walk(self):
        yield self
        for c in self.children:
            yield from c.walk()


@dataclass
class Chunk:
    types: list
    main: Function
    size: int


class Reader:
    def __init__(self, data, start):
        self.data, self.at, self.start = data, start, start

    def need(self, n):
        if self.at + n > len(self.data):
            raise FormatError(f"truncated at {self.at - self.start:#x}")

    def u8(self):
        self.need(1)
        v = self.data[self.at]
        self.at += 1
        return v

    def u32(self):
        self.need(4)
        v = struct.unpack_from(">I", self.data, self.at)[0]
        self.at += 4
        return v

    def raw(self, n):
        self.need(n)
        v = self.data[self.at:self.at + n]
        self.at += n
        return v

    def string(self):
        n = self.u32()
        if n == 0:
            return None
        b = self.raw(n)
        if b[-1] != 0:
            raise FormatError(f"string without NUL at {self.at - self.start:#x}")
        return b[:-1].decode("latin1")

    def count(self, limit=1 << 20):
        n = self.u32()
        if n > limit:
            raise FormatError(f"count {n} at {self.at - 4 - self.start:#x}")
        return n


def read_function(r, depth=0):
    if depth > 200:
        raise FormatError("functions nested too deep")
    upvalues, parameters, vararg, max_stack = r.u32(), r.u32(), r.u8(), r.u32()
    n = r.count()
    while (r.at - r.start) % 4:
        r.u8()
    code = [r.u32() for _ in range(n)]
    for w in code:
        if w >> 25 >= len(OPCODES):
            raise FormatError(f"opcode {w >> 25}")
    constants = []
    for _ in range(r.count()):
        t = r.u8()
        if t == 0:
            constants.append(None)
        elif t == 1:
            constants.append(bool(r.u8()))
        elif t == 3:
            constants.append(struct.unpack(">f", r.raw(4))[0])
        elif t == 4:
            constants.append(r.string())
        elif t in (2, 11):
            constants.append(("ui64" if t == 11 else "lightuserdata", int.from_bytes(r.raw(8), "big")))
        else:
            raise FormatError(f"constant type {t} at {r.at - 1 - r.start:#x}")
    f = Function(upvalues, parameters, vararg, max_stack, code, constants)
    flag = r.u32()
    if flag not in (0, 1):
        raise FormatError(f"debug flag {flag}")
    if flag:
        f.debug = True
        nlines, nlocals, nups = r.count(), r.count(), r.count()
        f.first_line, f.last_line = r.u32(), r.u32()
        f.source, f.name = r.string(), r.string()
        f.lines = [r.u32() for _ in range(nlines)]
        f.locals = [(r.string(), r.u32(), r.u32()) for _ in range(nlocals)]
        f.upvalue_names = [r.string() for _ in range(nups)]
    f.children = [read_function(r, depth + 1) for _ in range(r.count())]
    return f


def read_chunk(data, start=0):
    """Parse the chunk at data[start:]; Chunk.size is the number of bytes it takes."""
    r = Reader(data, start)
    if r.raw(4) != SIGNATURE or r.u8() != VERSION or r.u8() != FORMAT:
        raise FormatError("not a format 14 chunk")
    flags = r.raw(8)
    if flags != HEADER_FLAGS:
        raise FormatError(f"header {flags.hex()}")
    types = [(r.u32(), r.string()) for _ in range(r.count(64))]
    main = read_function(r)
    if r.raw(8) != TRAILER:
        raise FormatError("trailer")
    return Chunk(types, main, r.at - start)


def fields(w):
    return w >> 25, w & 0xFF, (w >> 17) & 0xFF, (w >> 8) & 0x1FF


def quote(v):
    if v is None:
        return "nil"
    if isinstance(v, bool):
        return "true" if v else "false"
    if isinstance(v, float):
        return repr(v)
    if isinstance(v, tuple):
        return f"{v[0]}:{v[1]:#x}"
    return '"' + v.replace("\\", "\\\\").replace('"', '\\"').replace("\n", "\\n") + '"'


def operand(f, kind, v, b_is_k=False):
    """One operand as text, or None when unused."""
    def k(i):
        return f"K{i}({quote(f.constants[i])})" if i < len(f.constants) else f"K{i}(?)"
    if kind == "N":
        return None
    if kind == "R":
        return f"R{v}"
    if kind == "K":
        return k(v & ~BITRK if v >= BITRK else v)
    if kind == "RK":
        if b_is_k:
            return k(v)
        return k(v - BITRK) if v >= BITRK else f"R{v}"
    return str(v)


def instruction(f, pc):
    """One instruction as text: pc, line, name and operands (constants shown with their values)."""
    w = f.code[pc]
    op, a, b, c = fields(w)
    name, mode, bk, ck = OPCODES[op]
    line = f"{pc:4d}"
    if f.lines:
        line += f" [{f.lines[pc]:4d}]"
    args = []
    if mode == "ABC":
        args.append(f"A={a}")
        for label, kind, v in (("B", bk, b), ("C", ck, c)):
            text = operand(f, kind, v, b_is_k=name.endswith("_BK") and label == "B")
            if text is not None:
                args.append(f"{label}={text}")
    elif mode == "ABx":
        bx = (w >> 8) & 0x1FFFF
        if name != "DATA":
            args.append(f"A={a}")
        if name == "CLOSURE":
            args.append(f"F{bx}")
        elif bk == "K":
            args.append(f"Bx={operand(f, 'K', bx)}")
        else:
            args.append(f"Bx={bx}")
    else:  # AsBx
        sbx = ((w >> 8) & 0x1FFFF) - MAXARG_SBX
        args.append(f"A={a}")
        args.append(f"sBx={sbx} -> {pc + 1 + sbx}")
    return f"{line}  {name:<24} {' '.join(args)}".rstrip()


def disassemble(f, path="F"):
    """A function and its children as text, children named F0, F0.1, ... after their position."""
    out = [f"function {path}" + (f" {f.name}" if f.name else "")
           + (f" lines {f.first_line}-{f.last_line}" if f.debug else "")
           + f" params={f.parameters} vararg={f.vararg} upvalues={f.upvalues} maxstack={f.max_stack}"]
    if f.source:
        out.append(f"  source {f.source}")
    for i, v in enumerate(f.constants):
        out.append(f"  K{i} = {quote(v)}")
    for name, start, end in f.locals:
        out.append(f"  local {name} {start}-{end}")
    for i, name in enumerate(f.upvalue_names):
        out.append(f"  upvalue {i} {name}")
    for pc in range(len(f.code)):
        out.append("  " + instruction(f, pc))
    for i, c in enumerate(f.children):
        out.append("")
        out.extend(disassemble(c, f"{path}.{i}" if path != "F" else f"F{i}"))
    return out
