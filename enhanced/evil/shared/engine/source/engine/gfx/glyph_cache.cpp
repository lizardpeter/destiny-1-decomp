// The glyph cache, enhanced (P0058): its two textures are native textures from where the engine makes them
// (glyph_cache_create: the faithful function makes them, then the backend converts each once and marks its
// object with the native id, as assets are), and each upload hands the new rows to the native image at
// the write (native_engine_texture_write). No texture memory is written, watched or read back, and draws
// name the textures by id.
#include "engine/gfx/glyph_cache.h"

#include <atomic>
#include <cstring>

#include "device_lists.h"

namespace d1::engine::gfx {

D1_GAME_ABI bool glyph_cache_create_enhanced(int32_t width, int32_t height, uint32_t entries, GlyphCache* cache) {
    const bool installed = glyph_cache_create(width, height, entries, cache);
    if (installed) {
        static std::atomic<uint32_t> made{0};  // (a handle of its own for each texture: the engine gives them none)
        native_engine_texture_made(cache->atlas_texture, 0xD1C00000u | (made++ & 0xFFFFF));
        native_engine_texture_made(cache->table_texture, 0xD1C00000u | (made++ & 0xFFFFF));
    }
    return installed;
}
D1_ENHANCED(008bdc10, glyph_cache_create_enhanced);

// (the textures as the faithful upload picks them, by the index at +0x34; the atlas's rows of atlas_width
// bytes from the staging copy, the table's first row of 8-byte entries)
D1_GAME_ABI void glyph_cache_upload_enhanced(GlyphCache* const* self) {
    const GlyphCache* c = *self;
    const int32_t index = c->index;
    const uint32_t *atlas, *table;
    std::memcpy(&atlas, reinterpret_cast<const uint8_t*>(c) + 0x20 + int64_t(index) * 8, sizeof atlas);
    std::memcpy(&table, reinterpret_cast<const uint8_t*>(c) + 0x28 + int64_t(index) * 8, sizeof table);
    if (c->atlas_width && c->atlas_height)
        native_engine_texture_write(atlas, c->atlas_source, c->atlas_width, c->atlas_width, c->atlas_height);
    if (const uint32_t row = c->table_entries << 3) native_engine_texture_write(table, c->table_source, row, row, 1);
}
D1_ENHANCED(008be050, glyph_cache_upload_enhanced);

}  // namespace d1::engine::gfx
