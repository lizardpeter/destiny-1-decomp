// The texture pages the engine's texture builder composes into (texture_build, 007d4e20): the tag system's
// graphics callbacks that size and create them (slots 0254ee58 / 0254ee50 of the table register_gfx_resource_callbacks
// stores, filled by 007d3400), called by 000e3d90 (a page's streaming cost) and 000e3870 (a page made for a
// texture-build entry). Names made up (records/names.tsv).
#pragma once

#include <cstdint>

#include "d1/image.h"

namespace d1::engine::gfx {

// 007d3350 / 007d32b0: a page of kind 0, 1 or 2 (engine formats 0x48, 0x53, 0x47), w x h with `mips` mips;
// size: its footprint's bytes plus alignment; create: its tag (0xFFFFFFFF on failure), at `memory` if
// non-zero, else in memory the tag system allocates for it.
D1_GAME_ABI uint64_t texture_page_size(int32_t kind, uint16_t w, uint16_t h, uint8_t mips);
D1_GAME_ABI uint32_t texture_page_create(int32_t kind, uint16_t w, uint16_t h, uint8_t mips, uint64_t memory);

// 007d3ba0 / 007d3cb0: the same for any engine format; `dim` 1 is a linear texture (tile mode 8), anything
// else tiled as the console library chooses. Only flags bit 3 makes a texture; a3 and a5 are unused.
D1_GAME_ABI uint64_t tag_texture_size(int32_t dim, uint64_t flags, uint64_t a3, uint32_t format, uint64_t a5, uint8_t mips,
                                      uint16_t w, uint16_t h);
D1_GAME_ABI uint32_t tag_texture_create(int32_t dim, uint64_t flags, uint64_t a3, uint32_t format, uint64_t a5, uint8_t mips,
                                        uint16_t w, uint16_t h, uint64_t memory);

// 007e5990: the texture 007d3eb0 makes of a file (for 007ca770, at the device's setup).
D1_GAME_ABI bool strip_texture_build(const uint8_t* file, int32_t bytes, const uint32_t* tag);

}  // namespace d1::engine::gfx
