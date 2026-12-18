// The UI's glyph cache upload: new glyphs from the CPU-side staging copy into the textures the text shaders
// sample (a 1-byte-per-texel atlas and a table of 8-byte glyph entries). Names made up (records/names.tsv).
#pragma once
#include <cstdint>

#include "d1/image.h"

namespace d1::engine::gfx {

struct GlyphCache {
    uint32_t atlas_width;        // +0x00 bytes per atlas row in the staging copy
    uint32_t atlas_height;       // +0x04 rows
    uint32_t table_entries;      // +0x08 8-byte glyph table entries
    uint32_t unknown_0c;
    const uint8_t* atlas_source; // +0x10
    const uint8_t* table_source; // +0x18
    // +0x20: pointers to the T#s of the textures written, by the index at +0x34: the atlas's at +0x20 + 8 *
    // index, the table's at +0x28 + 8 * index (glyph_cache_create makes the index-0 pair)
    uint32_t* atlas_texture;     // +0x20 a 0x28-byte object: the T#, then its size and alignment (Gnm's)
    uint32_t* table_texture;     // +0x28
    uint32_t unknown_30;
    int32_t index;               // +0x34 (008bdf60 sets -1)
};

// glyph_cache_create (008bdc10): a cache of width x height atlas bytes and `entries` 8-byte table entries:
// the staging copies (000b4bd0), a width x height 8-bit atlas texture and an entries x 1 16_16_16_16 float
// table texture (each a 0x28-byte object from 000b4bd0, its memory from 000b4a60), and, when all four were
// made, installs them in *cache (width, height, entries, staging, textures; not +0x30/+0x34). What is not
// installed (the old cache's, or the new one's on failure) is freed (008bdfb0). Returns whether it
// installed. (A texture object whose descriptor init returned no size is freed, then its size read and its
// memory bound anyway, through a null pointer: as the original.) From 008b67b0, the UI's 512 x 512 x 512.
D1_GAME_ABI bool glyph_cache_create(int32_t width, int32_t height, uint32_t entries, GlyphCache* cache);

// glyph_cache_upload (008be050): copies the staging atlas row by row into the atlas texture (its base from
// the T#, rows (pitch + 1) bytes apart), then the first row of the glyph table into the table texture
// (rows (pitch + 1) * 8 bytes apart). self points at the cache. From 008be560.
D1_GAME_ABI void glyph_cache_upload(GlyphCache* const* self);

}  // namespace d1::engine::gfx
