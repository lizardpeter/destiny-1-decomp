#!/usr/bin/env python3
"""Tests of tools/scripts (CI: .github/workflows/tools.yml).

    python3 -I tools/scripts/test_scripts.py [eboot]

1. hks.py on chunks written here field by field: every field read back, the disassembly text exact, and
   damaged chunks (truncated, a wrong trailer, an unknown opcode, an unknown constant type) refused.
2. With the 01.33 executable (for Oodle): the alpha's script packages are fetched from R2 (sha256 pinned in
   target.toml), extracted again, and every file must equal the committed analysis/x360-alpha/scripts/. The
   .es scripts of 360_hostonly_venus must also give the census the lost v46 research reported for them
   (analysis/research, recovery addendum §327.3: 27 trees, 252 prototypes, 10,304 instruction words), which
   this reader was not written from.
"""
import struct
import sys
import tempfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import hks  # noqa: E402

TYPES = ["TNIL", "TBOOLEAN", "TLIGHTUSERDATA", "TNUMBER", "TSTRING", "TTABLE", "TFUNCTION", "TUSERDATA",
         "TTHREAD", "TIFUNCTION", "TCFUNCTION", "TUI64", "TSTRUCT"]


def s(text):
    if text is None:
        return struct.pack(">I", 0)
    b = text.encode() + b"\0"
    return struct.pack(">I", len(b)) + b


def ins(op, a=0, b=0, c=0):
    return (op << 25) | (b << 17) | (c << 8) | a


def function(out, code, constants, debug=None, children=(), params=0, vararg=0, ups=0, stack=2, base=0):
    out += struct.pack(">IIBII", ups, params, vararg, stack, len(code))
    while (len(out) - base) % 4:
        out += b"\x5f"
    out += b"".join(struct.pack(">I", w) for w in code)
    out += struct.pack(">I", len(constants))
    for kind, value in constants:
        out += bytes([kind])
        if kind == 1:
            out += bytes([value])
        elif kind == 3:
            out += struct.pack(">f", value)
        elif kind == 4:
            out += s(value)
        elif kind == 11:
            out += value.to_bytes(8, "big")
    if debug is None:
        out += struct.pack(">I", 0)
    else:
        first, last, source, name, lines, locals_, upnames = debug
        out += struct.pack(">IIIIII", 1, len(lines), len(locals_), len(upnames), first, last)
        out += s(source) + s(name) + b"".join(struct.pack(">I", n) for n in lines)
        out += b"".join(s(n) + struct.pack(">II", a, b) for n, a, b in locals_)
        out += b"".join(s(n) for n in upnames)
    out += struct.pack(">I", len(children))
    for child in children:
        child(out, base)
    return out


GETFIELD, RETURN, SETFIELD, LOADK, JMP, NEWTABLE, LT_BK, CLOSURE, DATA, GETGLOBAL_MEM = (
    hks.NAMES.index(n) for n in ("GETFIELD", "RETURN", "SETFIELD", "LOADK", "JMP", "NEWTABLE", "LT_BK",
                                 "CLOSURE", "DATA", "GETGLOBAL_MEM"))


def chunk(prefix=b""):
    out = bytearray(prefix)
    out += b"\x1bLua" + bytes([0x51, 14]) + hks.HEADER_FLAGS + struct.pack(">I", len(TYPES))
    for i, t in enumerate(TYPES):
        out += struct.pack(">I", i) + s(t)

    def child(out, base):
        function(out, [ins(LT_BK, 1, 2, 256 + 1), ins(JMP, 0, 0x7F, 0x1FE), ins(RETURN, 0, 1)],
                 [(3, 2.5), (11, 0x1122334455667788)], params=2, vararg=0, ups=1, stack=3, base=base)
    function(out, [ins(NEWTABLE, 0), ins(SETFIELD, 0, 0, 256 + 1), ins(GETGLOBAL_MEM, 1) | (2 << 8),
                   (DATA << 25) | (3 << 8), ins(GETFIELD, 2, 0, 256 + 0), ins(LOADK, 3) | (4 << 8),
                   ins(CLOSURE, 4) | (0 << 8), ins(RETURN, 0, 2)],
             [(4, "decl_name"), (4, 'say "hi"\n'), (4, "print"), (0, None), (1, 1)],
             debug=(1, 9, "@es\\test.es", "(main chunk)", [1, 2, 3, 3, 4, 5, 6, 9], [("_M", 1, 8), ("print", 3, 8)],
                    ["up"]),
             children=[child], vararg=2, stack=5, base=len(prefix))
    out += hks.TRAILER
    return bytes(out)


EXPECTED = """function F (main chunk) lines 1-9 params=0 vararg=2 upvalues=0 maxstack=5
  source @es\\test.es
  K0 = "decl_name"
  K1 = "say \\"hi\\"\\n"
  K2 = "print"
  K3 = nil
  K4 = true
  local _M 1-8
  local print 3-8
  upvalue 0 up
     0 [   1]  NEWTABLE                 A=0 B=0 C=0
     1 [   2]  SETFIELD                 A=0 B=K0("decl_name") C=K1("say \\"hi\\"\\n")
     2 [   3]  GETGLOBAL_MEM            A=1 Bx=K2("print")
     3 [   3]  DATA                     Bx=3
     4 [   4]  GETFIELD                 A=2 B=R0 C=K0("decl_name")
     5 [   5]  LOADK                    A=3 Bx=K4(true)
     6 [   6]  CLOSURE                  A=4 F0
     7 [   9]  RETURN                   A=0 B=2

function F0 params=2 vararg=0 upvalues=1 maxstack=3
  K0 = 2.5
  K1 = ui64:0x1122334455667788
     0  LT_BK                    A=1 B=K2(?) C=K1(ui64:0x1122334455667788)
     1  JMP                      A=0 sBx=-1 -> 1
     2  RETURN                   A=0 B=1"""


def test_synthetic():
    for prefix in (b"", b"xyz"):   # the code's padding counts from the chunk's start, not the buffer's
        data = chunk(prefix)
        c = hks.read_chunk(data, len(prefix))
        assert c.size == len(data) - len(prefix)
        assert [n for _, n in c.types] == TYPES and [i for i, _ in c.types] == list(range(13))
        m = c.main
        assert (m.upvalues, m.parameters, m.vararg, m.max_stack) == (0, 0, 2, 5)
        assert m.constants == ["decl_name", 'say "hi"\n', "print", None, True]
        assert (m.first_line, m.last_line, m.source, m.name) == (1, 9, "@es\\test.es", "(main chunk)")
        assert m.locals == [("_M", 1, 8), ("print", 3, 8)] and m.upvalue_names == ["up"]
        (f,) = m.children
        assert (f.upvalues, f.parameters, f.max_stack, f.debug) == (1, 2, 3, False)
        assert f.constants == [2.5, ("ui64", 0x1122334455667788)]
        text = "\n".join(hks.disassemble(m))
        assert text == EXPECTED, text
    good = chunk()
    for name, bad in [("truncated", good[:-9]), ("trailer", good[:-8] + struct.pack(">II", 0, 0)),
                      ("signature", b"\x1bLub" + good[4:])]:
        try:
            hks.read_chunk(bad)
        except hks.FormatError:
            continue
        raise AssertionError(f"{name}: accepted")
    at = good.index(struct.pack(">I", ins(NEWTABLE, 0)))
    for name, bad in [("opcode", good[:at] + struct.pack(">I", 92 << 25) + good[at + 4:]),
                      ("constant", good.replace(b"\x04\x00\x00\x00\x0adecl_name", b"\x07\x00\x00\x00\x0adecl_name", 1))]:
        try:
            hks.read_chunk(bad)
        except hks.FormatError:
            continue
        raise AssertionError(f"{name}: accepted")
    print("hks: synthetic chunks ok")


def test_real(eboot):
    import alpha_scripts
    committed = alpha_scripts.DEFAULT_OUT
    with tempfile.TemporaryDirectory() as tmp:
        alpha_scripts.fetch(Path(tmp) / "pkg")
        out = Path(tmp) / "out"
        rows = alpha_scripts.extract(Path(tmp) / "pkg", eboot, out)
        mine = sorted(p.relative_to(out) for p in out.rglob("*") if p.is_file())
        theirs = sorted(p.relative_to(committed) for p in committed.rglob("*") if p.is_file())
        assert mine == theirs, set(mine) ^ set(theirs)
        for p in mine:
            assert (out / p).read_bytes() == (committed / p).read_bytes(), f"{p} differs"
    es = [r for r in rows if r[0] == "360_hostonly_venus" and r[5].endswith(".es")]
    assert (len(es), sum(r[8] for r in es), sum(r[9] for r in es)) == (27, 252, 10304), \
        (len(es), sum(r[8] for r in es), sum(r[9] for r in es))
    print(f"alpha scripts: {len(rows)} script tags extracted again, identical to the committed listings")


if __name__ == "__main__":
    test_synthetic()
    if len(sys.argv) > 1:
        test_real(sys.argv[1])
