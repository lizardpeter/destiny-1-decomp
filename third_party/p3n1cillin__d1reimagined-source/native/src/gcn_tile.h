// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <stdint.h>
typedef uint8_t u8;
typedef uint32_t u32;
typedef uint64_t u64;

typedef struct {
    u32 pitch, height;  // padded, in elements
    u64 bytes;          // one slice
    int micro;          // micro tiled (1D modes, and small levels of macro tiled surfaces)
} GcnLevel;

int gcn_tile_supported(u32 tile);
// the pitch (elements) of a level or slice of a linear aligned (tile index 8) surface w elements wide
u32 gcn_linear_pitch(u32 w, u32 h, u32 bpe);
int gcn_tile_macro_extent(u32 tile, u32 bpe, u32* w, u32* h);
int gcn_tile_level(u32 tile, u32 bpe, u32 ew, u32 eh, u32 level, GcnLevel* out);
u64 gcn_tile_addr_macro(u32 tile, u32 bpe, u32 x, u32 y, u32 slice, u32 pitch, u32 height, u32 bank_swizzle);
u64 gcn_tile_addr_micro(u32 tile, u32 bpe, u32 x, u32 y, u32 pitch);
// scratch: 4 * w words
void gcn_untile(u8* dst, const u8* src, u64 src_len, u32 w, u32 h, const GcnLevel* lv, u32 tile, u32 bpe, u32 slice,
                u32 bank_swizzle, u32* scratch);
