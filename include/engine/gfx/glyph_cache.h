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
    // index, the table's at +0x28 + 8 * index
};

// glyph_cache_upload (008be050): copies the staging atlas row by row into the atlas texture (its base from
// the T#, rows (pitch + 1) bytes apart), then the first row of the glyph table into the table texture
// (rows (pitch + 1) * 8 bytes apart). self points at the cache. From 008be560.
D1_GAME_ABI void glyph_cache_upload(GlyphCache* const* self);

}  // namespace d1::engine::gfx
