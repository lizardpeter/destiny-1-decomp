// The glyph cache's upload, enhanced (P0043): the faithful copies into the textures' memory, then each
// texture's GPU image is updated at this write (native_texture_written). The text shaders' glyph atlas and
// table are written only here, so their images need no watching of the memory, no comparison and no copy at
// a later draw or submission.
#include "engine/gfx/glyph_cache.h"

#include <cstring>

#include "device_lists.h"

namespace d1::engine::gfx {

D1_GAME_ABI void glyph_cache_upload_enhanced(GlyphCache* const* self) {
    const GlyphCache* c = *self;
    const int32_t index = *reinterpret_cast<const int32_t*>(reinterpret_cast<const uint8_t*>(c) + 0x34);
    const uint32_t *atlas, *table;
    std::memcpy(&atlas, reinterpret_cast<const uint8_t*>(c) + 0x20 + int64_t(index) * 8, sizeof atlas);
    std::memcpy(&table, reinterpret_cast<const uint8_t*>(c) + 0x28 + int64_t(index) * 8, sizeof table);
    const uint32_t width = c->atlas_width, height = c->atlas_height;
    uint8_t* dst = reinterpret_cast<uint8_t*>(uint64_t(atlas[0]) << 8);
    const uint32_t pitch = (atlas[4] >> 13 & 0x3FFF) + 1;
    for (uint32_t y = 0; y < height && width; ++y) std::memcpy(dst + uint64_t(y) * pitch, c->atlas_source + uint64_t(y) * width, width);
    if (const uint32_t row = c->table_entries << 3)
        std::memcpy(reinterpret_cast<uint8_t*>(uint64_t(table[0]) << 8), c->table_source, row);  // (one row)
    native_texture_written(atlas);
    native_texture_written(table);
}
D1_ENHANCED(008be050, glyph_cache_upload_enhanced);

}  // namespace d1::engine::gfx
