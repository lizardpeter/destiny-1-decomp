#!/usr/bin/env bash
set -euo pipefail
root=$(cd "$(dirname "$0")/../.." && pwd)
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
cd "$root"
PYTHONPATH=tools/packages python3 -B - "$work/test.d1tx" <<'PY'
import struct
import sys
from dx12_textures import record
data = bytearray(80)
struct.pack_into("<6I", data, 0, 0, 10 << 20, 7 | (7 << 14), 0x90d30fac, 7 << 13, 0)
struct.pack_into("<HH", data, 0x28, 8, 8)
data[0x31], data[0x34] = 4, 1
with open(sys.argv[1], "wb") as out:
    out.write(struct.pack("<4sII", b"D1TX", 1, 1))
    out.write(record(0x80800001, data))
data[15] = 0xb0
assert record(1, data) is None
struct.pack_into("<I", data, 20, 5 << 13)
assert struct.unpack("<12I", record(1, data))[-1] & 8
struct.pack_into("<I", data, 20, 4 << 13)
assert record(1, data) is None

from pathlib import Path
import hashlib
import io
import tiger
from dx12_shaders import emit, material_record
from dx12_raster import technique, base_shader

class Tags:
    def has(self, h):
        return h in (8, 9, 11, 12)
    def entry(self, h):
        return type("Entry", (), {"type": 32, "subtype": h})

def classify(tag, *stages):
    return technique(Tags(), tag, bytes(40) + struct.pack("<I156xI156xI156xI156xI", *stages))[0]

empty = 0xffffffff
assert classify(0x80800001, 9, empty, empty, empty, 8) == "raster"
assert classify(0x80800001, 11, 12, 9, empty, empty) == "tessellation"
assert classify(0x80b004e5, 4, empty, empty, empty, 8) == "unresolved"
try:
    classify(0x80800001, 11, empty, 9, empty, 8)
except ValueError:
    pass
else:
    raise AssertionError("accepted a missing hull shader")

directory = Path(sys.argv[1]).parent
path = directory / "ps4_ui_bootflow_unp4_0.pkg"
raw = bytes(range(80))
b = bytearray(0x180)
struct.pack_into("<HHH", b, 0, 24, 0, 0x49)
struct.pack_into("<II", b, 0xb4, 2, 0x140)
struct.pack_into("<II", b, 0xd0, 1, 0x160)
struct.pack_into("<IIQ", b, 0x140, tiger.file_hash(73, 1), 32 | 8 << 24, 64 << 28)
struct.pack_into("<IIQ", b, 0x150, 0, 1 | 8 << 24, (4 << 14) | (16 << 28))
struct.pack_into("<IIHH20s", b, 0x160, 0x180, len(raw), 0, 0, hashlib.sha1(raw).digest())
path.write_bytes(b + raw)
assert not tiger.Packages(directory).ids()
packages = tiger.Packages(directory, include_startup=True)
assert packages.ids() == [73]
# Null PS is a valid vertex-only technique. A shader from the wrong
# stage and a truncated tag must fail.
technique = bytearray(684)
struct.pack_into("<I636xI", technique, 40, tiger.file_hash(73, 0), 0xffffffff)
for bad in (technique, technique[:683]):
    try:
        material_record(packages, 1, bad)
    except ValueError:
        pass
    else:
        raise AssertionError("accepted an invalid material")
stream = io.BytesIO()
emit(packages, stream)
assert stream.getvalue() == (struct.pack("<4I", tiger.file_hash(73, 0), 8, 64, 16)
                             + raw + struct.pack("<4I", 0, 0, 1, 0))
path.write_bytes(b + raw[:-1] + b"x")
try:
    emit(packages, io.BytesIO())
except ValueError as exc:
    assert "SHA-1" in str(exc)
else:
    raise AssertionError("accepted corrupted shader block")

# A current non-shader can occupy the old tag. A different current shader
# cannot share the same key in the shader library.
from test_packages import build_package
pid = 0x13a
tag = tiger.file_hash(pid, 0)
entries = [(tiger.file_hash(pid, 1), 32 | 8 << 24, 0, 0, 64),
           (0, 1 | 8 << 24, 0, 64, 16)]
build_package(directory / "ps4_test_013a_0.pkg", pid, 0, entries, [(0, raw, None)])
latest = directory / "ps4_test_013a_1.pkg"
for current, data, mode in (([(0, 16, 0, 0, 64)], raw, "recover"),
                            (entries, raw, "reuse"), (entries, raw[:-1] + b"x", "collision")):
    build_package(latest, pid, 1, current, [(1, data, None)])
    packages, tables = tiger.Packages(directory), {}
    try:
        row = base_shader(packages, tables, tag, 8)
    except ValueError as exc:
        assert mode == "collision" and "shader collision" in str(exc)
    else:
        assert mode != "collision"
        assert row == ((tag, 8, raw[:64], raw[64:]) if mode == "recover" else None)
    finally:
        packages.release_all()
        for base in tables.values():
            base.close()
PY
"${CXX:-g++}" -std=c++20 -Wall -Wextra -Werror -O2 "${@}" native/tests/dx12_package.cpp native/gfx/assets/tiling.cpp -o "$work/test"
"$work/test" "$work/test.d1tx"
