#!/usr/bin/env python3
"""lock_sites.py [--check]: every call that middleware compiled into the executable makes to the console's mutexes and
condition variables, for the loader to make a direct call of the PC's (native/src/lock_sites.cpp, P0123). Writes
native/src/lock_sites.inc from analysis/ps4-0133/disasm; --check only compares. It stops at anything it doesn't
understand: a stub named in another way than by a call or a jump, a mutex whose kind isn't plain in the code before it, an
attribute used for anything else.
Both also stop at a function whose C++ in src/ holds such a call and that has no PC version in enhanced/: the C++ runs in
the game in place of the code the loader changed, and would call the console's mutex, which is gone.
--results follows what each call answers: whoever reads it other than to see whether it is zero.
"""
import collections
import glob
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
A = ROOT / "analysis/ps4-0133"
WHAT = {"scePthreadMutexLock": "Enter", "scePthreadMutexUnlock": "Leave", "pthread_mutex_lock": "Enter", "pthread_mutex_unlock": "Leave",
        "scePthreadMutexTrylock": "Try", "pthread_mutex_trylock": "Try", "scePthreadMutexDestroy": "End", "pthread_mutex_destroy": "End",
        "scePthreadMutexInit": "Make", "pthread_mutex_init": "Make", "scePthreadMutexattrInit": "attr", "pthread_mutexattr_init": "attr",
        "scePthreadMutexattrSettype": "type", "pthread_mutexattr_settype": "type", "scePthreadMutexattrDestroy": "attr",
        "scePthreadCondInit": "ConditionMake", "scePthreadCondDestroy": "ConditionEnd", "scePthreadCondBroadcast": "ConditionWakeAll"}
# Calls the listing hasn't (code after a call that the disassembler took for one that never returns). The replay test
# (verify_lock_sites.py) searches the executable's bytes, so that none is missing here.
UNLISTED = [(0x00c40b25, "CALL", 0x012ab510, "Leave", "pthread_mutex_unlock")]
KIND = {1: "Checked", 2: "Recursive", 3: "Plain", 4: "Plain"}  # (the console's types)


def stop(*why):
    sys.exit("lock_sites: " + " ".join(str(w) for w in why))


class Code:
    def __init__(self):
        self.at, self.function, self.start = {}, {}, []  # address: (mnemonic, operands); address: function
        slots = {}
        for l in open(A / "imports.tsv"):
            f = l.rstrip("\n").split("\t")
            if f[0].startswith("0"): slots[int(f[0], 16)] = f[4]
        cur = None
        for p in sorted(glob.glob(str(A / "disasm/*.asm"))):
            for l in open(p):
                if m := re.match(r"; ([0-9a-f]{8})\b", l): cur = int(m[1], 16); self.start.append(cur); continue
                if m := re.match(r"  ([0-9a-f]{8})  ([0-9a-f]+)\s+(\S+)\s*(.*)", l):
                    a = int(m[1], 16)
                    self.at[a] = (m[3], m[4].strip(), len(m[2]) // 2, m[2]); self.function[a] = cur
        self.stub = {}
        for f in self.start:
            op = self.at.get(f)
            if op and op[0] == "JMP" and (m := re.search(r"\[0x([0-9a-f]+)\]", op[1])) and int(m[1], 16) in slots:
                self.stub[f] = slots[int(m[1], 16)]
        self.slots = slots
        self.order = sorted(self.at)


def target(op):
    m = re.fullmatch(r"0x([0-9a-f]+)", op[1])
    return int(m[1], 16) if m else None


def sites(c):
    wanted = {a: n for a, n in c.stub.items() if n in WHAT}
    gots = {s for s, n in c.slots.items() if n in WHAT}
    out, state = [], {}
    esi = {}
    for a in c.order:
        op, f = c.at[a], c.function[a]
        if f in c.stub: continue
        t = target(op)
        for m in re.finditer(r"0x([0-9a-f]{6,8})\b", op[1]):
            v = int(m[1], 16)
            if v in gots or (v in wanted and op[0] not in ("CALL", "JMP")): stop("%08x" % a, "names a stub otherwise:", *op[:2])
        if op[0] == "MOV" and (m := re.fullmatch(r"(?:ESI|RSI),0x([0-9a-f]+)", op[1])): esi[f] = int(m[1], 16)
        elif op[0] == "XOR" and op[1] == "ESI,ESI": esi[f] = 0
        elif re.match(r"(E|R)?SI\b", op[1]) and op[0] not in ("CMP", "TEST"): esi[f] = None
        if op[0] not in ("CALL", "JMP") or t not in wanted: continue
        if op[2] != 5: stop("%08x" % a, "isn't five bytes")
        name, what = wanted[t], WHAT[wanted[t]]
        if what == "type":
            if esi.get(f) not in KIND: stop("%08x" % a, "sets a type that isn't plain:", esi.get(f))
            if op[0] == "JMP": stop("%08x" % a, "ends in a type set")
            state[f] = KIND[esi[f]]; what = "Nothing"
        elif what == "attr":
            if op[0] == "JMP": stop("%08x" % a, "ends in an attribute call")
            if name.lower().endswith("init"): state[f] = "Checked"
            what = "Nothing"
        elif what == "Make":
            if esi.get(f) == 0: kind = "Checked"  # (no attribute)
            elif f in state: kind = state[f]
            else: stop("%08x" % a, "makes a mutex of a kind that isn't known")
            what = "Make" + kind
        out.append((a, op[0], t, what, name))
        esi[f] = None if op[0] == "CALL" else esi.get(f)
    return sorted(out + UNLISTED)


def text(c, all_sites):
    s = ["// Generated by tools/lock_sites.py from the disassembly: don't edit. Where, a jump (1) or a call (0), the stub it goes to,",
         "// and what it is on the PC."]
    s += [f"{{0x{a:08x}, {int(op == 'JMP')}, 0x{t:08x}, uint8_t(Lock::{w})}}," for a, op, t, w, _ in all_sites]
    return "\n".join(s) + "\n"


def results(c, all_sites):
    """The instructions that read a call's answer (EAX) before anything else writes it."""
    reg = re.compile(r"\b(RAX|EAX|AX|AL|AH)\b")
    callers = collections.defaultdict(list)
    for a, op in c.at.items():
        if op[0] in ("CALL", "JMP") and (t := target(op)) is not None and c.function[a] != t: callers[t].append(a)
    def after(a):  # -> readers, returned
        todo, seen, readers, returned = [a], set(), [], False
        while todo:
            x = todo.pop()
            if x in seen or x not in c.at: continue
            seen.add(x); op = c.at[x]; nxt = x + op[2]
            if op[0] == "RET": returned = True; continue
            if op[0] == "CALL": continue
            if op[0] == "JMP":
                t = target(op)
                if t is None: readers.append(x)
                elif c.function.get(t) == c.function[x]: todo.append(t)
                continue
            if op[0].startswith("J"): todo += [target(op), nxt]; continue
            if reg.search(op[1]) and op[0] != "NOP":
                first = op[1].split(",")[0]
                writes = op[0] in ("MOV", "LEA", "MOVZX", "MOVSX", "MOVSXD", "POP", "MOVD", "MOVQ") and reg.fullmatch(first) and not reg.search(",".join(op[1].split(",")[1:]))
                clears = op[0] == "XOR" and op[1] in ("EAX,EAX", "RAX,RAX", "AL,AL")
                writes = bool(writes) or op[0] == "IMUL" and op[1].count(",") == 2 and not reg.search(op[1].split(",", 1)[1])
                if not writes and not clears and op[:2] != ("TEST", "EAX,EAX") and not op[0].startswith("SET"): readers.append(x)
                continue
            todo.append(nxt)
        return readers, returned
    found, unknown, done = [], set(), set()
    def returns(f):
        if f in done: return
        done.add(f)
        if not callers[f]: unknown.add(f)
        for a in callers[f]:
            if c.at[a][0] == "JMP": returns(c.function[a]); continue
            r, back = after(a + c.at[a][2])
            found.extend((x, "through %08x" % f) for x in r)
            if back: returns(c.function[a])
    for a, op, _, w, n in all_sites:
        if a not in c.at: continue
        if op == "JMP": returns(c.function[a]); continue
        r, back = after(a + 5)
        found.extend((x, "%s at %08x" % (w, a)) for x in r)
        if back: returns(c.function[a])
    return found, unknown


def without_pc_version(c, all_sites):
    """The functions with such a call that src/ replaces and enhanced/ doesn't."""
    def named(where, macro):
        return {int(m, 16) for p in (ROOT / where).rglob("*.cpp") for m in re.findall(r"^\s*%s\w*\((?:0x)?([0-9a-f]{8})" % macro, p.read_text(), re.M)}
    calling = {c.function[a] for a, *_ in all_sites if a in c.function}
    return sorted((calling & named("src", "D1_FAITHFUL")) - named("enhanced", "D1_ENHANCED"))


if __name__ == "__main__":
    c = Code(); all_sites = sites(c); out = ROOT / "native/src/lock_sites.inc"; t = text(c, all_sites)
    bare = without_pc_version(c, all_sites)
    if bare: stop("no PC version in enhanced/ of", *("%08x" % f for f in bare), "(their C++ calls the console's mutexes: P0123)")
    if "--results" in sys.argv:
        found, unknown = results(c, all_sites)
        for x, w in sorted(set(found)): print("%08x in %08x takes the answer of %s for more than zero or not: %s %s" % (x, c.function[x], w, *c.at[x][:2]))
        print("functions that end in such a call and are named by tables only:", *("%08x" % f for f in sorted(unknown)))
    elif "--check" in sys.argv:
        if out.read_text() != t: stop(out, "is out of date")
    else: out.write_text(t)
    n = collections.Counter(s[3] for s in all_sites); print("lock_sites:", len(all_sites), "sites,", ", ".join(f"{v} {k}" for k, v in sorted(n.items())))
