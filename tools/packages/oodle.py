"""Package block decompression with the game's own Oodle LZ decoder (in the mapped executable, eboot.py).

Same entry points and call pattern as d1-native (native/src/package_scan.cpp):
    0126c8c0 OodleLZDecoder_Create(compressor, raw length, memory or null)
    0126ca00 OodleLZDecoder_DecodeSome(decoder, buffer, position, buffer size, buffer free, compressed,
             compressed available, fuzz safe, check crc, out {decoded, compressed used, ...})
Unlike d1-native the tools decode fuzz-safe (a damaged stream is refused instead of read out of bounds); the
stored bytes are SHA-1 checked before this (tiger.py). The decoder's error reporting calls kernel imports that
eboot.py does not bind, so a stream that fails to decode ends the process instead of raising: only pass blocks
whose stored SHA-1 matched.
"""
import ctypes as C

from eboot import map_eboot

DECODER_CREATE, DECODER_DECODE_SOME = 0x0126C8C0, 0x0126CA00
BLOCK_SIZE = 0x40000

_create = _some = _mem = None


def init(eboot_path):
    global _create, _some, _mem
    base = map_eboot(eboot_path)
    _create = C.CFUNCTYPE(C.c_void_p, C.c_int, C.c_int64, C.c_void_p)(base + DECODER_CREATE)
    _some = C.CFUNCTYPE(C.c_int, C.c_void_p, C.c_void_p, C.c_int64, C.c_int64, C.c_int64, C.c_void_p, C.c_int64,
                        C.c_int, C.c_int, C.c_void_p)(base + DECODER_DECODE_SOME)
    _mem = C.create_string_buffer(1 << 20)


def decompress(comp, raw_len=BLOCK_SIZE):
    """One compressed block; returns the decoded bytes (at most raw_len), or raises ValueError."""
    if _create is None:
        raise RuntimeError("oodle.init(eboot) first")
    out = C.create_string_buffer(raw_len)
    src = C.create_string_buffer(bytes(comp), len(comp))
    dec = _create(0, raw_len, _mem)
    if not dec:
        raise ValueError("OodleLZDecoder_Create failed")
    pos = used = 0
    for _ in range(4096):
        if pos >= raw_len or used >= len(comp):
            break
        o = (C.c_int32 * 8)()
        if not _some(dec, out, pos, raw_len, raw_len - pos, C.addressof(src) + used, len(comp) - used, 1, 0, o):
            raise ValueError(f"OodleLZDecoder_DecodeSome failed at {pos:#x}/{used:#x}")
        if o[0] == 0 and o[1] == 0:
            break
        pos += o[0]
        used += o[1]
    if pos == 0:
        raise ValueError("no output")
    return out.raw[:pos]
