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
PY
"${CXX:-g++}" -std=c++20 -Wall -Wextra -Werror -O2 "${@}" native/tests/dx12_package.cpp native/gfx/tiling.cpp -o "$work/test"
"$work/test" "$work/test.d1tx"
