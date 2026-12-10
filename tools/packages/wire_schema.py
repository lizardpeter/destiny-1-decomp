#!/usr/bin/env python3
"""The investment wire schema: every message the client and the investment ("world") server exchange, and the
layout of every engine type they are serialized from.

    python3 -I tools/packages/wire_schema.py <eboot.bin> [out.json]

Writes analysis/ps4-0133/investment/wire_schema.json (docs/investment.md, "The wire schema"):

messages  the investment message table: tag 80a5e37a (investment root +0x588, already extracted to
          analysis/ps4-0133/investment/tags/), a TagArray at +0x18 of 0x40-byte rows
          {u32 hash, 12 bytes, u32 message id, u32 request type, u32 response type, ...}
types     every engine type descriptor in the executable. A descriptor is the class word 0x8080010a, then a
          0x20-byte header {i64 member count, u32 type id, u32 size, u32, u32, u32 array length, u32} and its
          members, 0x28 bytes each: +0x00 i32 offset, +0x10 u8 kind, +0x11 u8 presence bit, +0x14 u32 nested type
          (0xffffffff none), +0x18 i32 bias (for a nested type (kind 1): 1 = its element count is variable, read
          from the struct's first member, `count_at` 0), +0x1c i32 bits, +0x20 i32 third parameter (`p2`).
          A type's hash is in the record that precedes the descriptor: a u64 length, then {u32 hash, u32, u32
          parent type, u32 size} whose size is the type's. A type that a member names but that has no descriptor
          is listed as {"opaque": true}: it has no members.

The field kinds and how each is written are in backend/src/invest.rs. Generated output: never edit it, re-run this.
"""
import json
import struct
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
INVESTMENT = ROOT / "analysis" / "ps4-0133" / "investment"
MESSAGE_TABLE = 0x80a5e37a
DESCRIPTOR_CLASS = 0x8080010a
TYPE_SPACE = 0x8080


def messages(table):
    count, offset = struct.unpack_from("<qq", table, 0x18)
    start = 0x20 + offset + 0x10
    out = {}
    for i in range(count):
        mid, req, res = struct.unpack_from("<III", table, start + 0x40 * i + 0x10)
        if f"{mid:#x}" in out:
            raise ValueError(f"message {mid:#x} twice")
        out[f"{mid:#x}"] = {"req": f"0x{req:08x}", "res": f"0x{res:08x}"}
    return out


def _member_ok(data, m, size):
    off, = struct.unpack_from("<i", data, m)
    kind, pres = data[m + 0x10], data[m + 0x11]
    ty, = struct.unpack_from("<I", data, m + 0x14)
    return kind <= 41 and pres <= 1 and (ty == 0xFFFFFFFF or ty >> 16 == TYPE_SPACE) and 0 <= off < max(size, 1)


def _hash(data, o, size):
    for rec in range(o - 0x40, o - 0x90, -8):
        h, _x, parent, sz = struct.unpack_from("<IIII", data, rec)
        length, = struct.unpack_from("<Q", data, rec - 8)
        if 0 < length < 0x1000 and sz == size and (parent >> 16 == TYPE_SPACE or parent == 0xFFFFFFFF) \
                and h not in (0, 0xFFFFFFFF):
            return f"0x{h:08x}"
    return None


def types(data):
    out = {}
    for o in range(8, len(data) - 0x20, 8):
        if struct.unpack_from("<I", data, o - 4)[0] != DESCRIPTOR_CLASS:
            continue
        count, tid, size, _a, _b, array, _c = struct.unpack_from("<qIIIIII", data, o)
        if tid >> 16 != TYPE_SPACE or not 0 <= count < 600 or o + 0x20 + 0x28 * count > len(data):
            continue
        members = [o + 0x20 + 0x28 * i for i in range(count)]
        if not all(_member_ok(data, m, size) for m in members):
            continue
        t = {}
        h = _hash(data, o, size)
        if h:
            t["hash"] = h
        t["members"] = []
        for m in members:
            off, = struct.unpack_from("<i", data, m)
            kind, pres = data[m + 0x10], data[m + 0x11]
            ty, bias, bits, p2 = struct.unpack_from("<Iiii", data, m + 0x14)
            e = {"kind": kind, "off": off}
            if pres:
                e["pres"] = pres
            if ty != 0xFFFFFFFF:
                e["type"] = f"0x{ty:08x}"
            if kind == 1 and bias == 1:
                e["count_at"] = 0
            elif bias:
                e["bias"] = bias
            if bits:
                e["bits"] = bits
            if p2:
                e["p2"] = p2
            t["members"].append(e)
        t["size"] = size
        if array:
            t["array"] = array
        key = f"0x{tid:08x}"
        if key in out:
            raise ValueError(f"type {key} described twice")
        out[key] = t
    # a type a member names that has no descriptor of its own (three in 01.33): listed as opaque, with no members,
    # so every type a layout names is in the schema
    for t in list(out.values()):
        for m in t["members"]:
            if "type" in m and m["type"] not in out:
                out[m["type"]] = {"opaque": True}
    return out


def schema(eboot_bytes, table):
    return {"messages": messages(table), "types": types(eboot_bytes)}


def write(s, out):
    Path(out).write_text(json.dumps(s, indent=0, sort_keys=True) + "\n")


def main():
    eboot = Path(sys.argv[1]).read_bytes()
    out = Path(sys.argv[2]) if len(sys.argv) > 2 else INVESTMENT / "wire_schema.json"
    table = (INVESTMENT / "tags" / f"{MESSAGE_TABLE:08x}.bin").read_bytes()
    s = schema(eboot, table)
    write(s, out)
    print(f"{len(s['messages'])} messages, {len(s['types'])} types -> {out}")


if __name__ == "__main__":
    main()
