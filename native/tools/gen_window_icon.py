#!/usr/bin/env python3
"""Embed the 128 px Windows icon as top-down SDL ARGB8888 pixels for X11."""
from pathlib import Path
import struct
import sys

source, output = map(Path, sys.argv[1:])
data = source.read_bytes()
reserved, kind, count = struct.unpack_from("<HHH", data)
if (reserved, kind) != (0, 1):
    raise ValueError(f"{source}: expected an ICO file")
for i in range(count):
    w, h, _, _, _, bits, size, offset = struct.unpack_from("<4B2H2I", data, 6 + 16 * i)
    if (w, h, bits) == (128, 128, 32):
        break
else:
    raise ValueError(f"{source}: missing 128x128 RGBA icon")

# A Windows icon DIB counts the XOR bitmap and its AND mask in the height.
dib = struct.unpack_from("<IiiHHI", data, offset)
if dib != (40, w, 2 * h, 1, 32, 0) or size < 40 + 4 * w * h or offset + size > len(data):
    raise ValueError(f"{source}: expected an uncompressed 32-bit 128x128 DIB")
with output.open("w") as out:
    for y in reversed(range(h)):
        row = struct.unpack_from(f"<{w}I", data, offset + 40 + y * w * 4)
        out.write("".join(f"0x{pixel:08x}," for pixel in row) + "\n")
