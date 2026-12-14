// The UI glyph cache's upload (include/engine/gfx/glyph_cache.h). The file path is a proposal
// (docs/source-tree.md); the names are made up (records/names.tsv).
#include "engine/gfx/glyph_cache.h"

#include <cstring>

namespace d1::engine::gfx {

namespace {
const uint32_t* tsharp_at(const GlyphCache* c, uint32_t offset) {
    const int32_t index = *reinterpret_cast<const int32_t*>(reinterpret_cast<const uint8_t*>(c) + 0x34);
    const uint32_t* t;
    std::memcpy(&t, reinterpret_cast<const uint8_t*>(c) + offset + int64_t(index) * 8, sizeof t);
    return t;
}
uint32_t base_256(const uint32_t* t) { return game_function<D1_GAME_ABI uint32_t(const uint32_t*)>(0x00057e60)(t); }
uint32_t pitch_minus_1(const uint32_t* t) { return game_function<D1_GAME_ABI uint32_t(const uint32_t*)>(0x00f845e0)(t); }
void copy(void* d, const void* s, uint64_t n) { game_function<D1_GAME_ABI void*(void*, const void*, uint64_t)>(0x012aa7c0)(d, s, n); }  // memcpy
}  // namespace

D1_GAME_ABI void glyph_cache_upload(GlyphCache* const* self) {
    const GlyphCache* c = *self;
    const uint32_t* table = tsharp_at(c, 0x28);
    const uint32_t* atlas = tsharp_at(c, 0x20);
    const uint8_t* source = c->atlas_source;
    const uint32_t height = c->atlas_height, width = c->atlas_width;
    const uint32_t base = base_256(atlas);
    const uint32_t pitch = pitch_minus_1(atlas);
    if (width * height != 0) {
        const uint32_t total = height * width;
        uint64_t dst = uint64_t(base) << 8;
        uint64_t done = 0;
        do {
            copy(reinterpret_cast<void*>(dst), source + done, width);
            dst += uint64_t(pitch + 1);
            done += width;
        } while (total != done);
    }
    c = *self;
    const uint8_t* entries = c->table_source;
    const uint32_t count = c->table_entries;
    const uint32_t table_base = base_256(table);
    const uint32_t table_pitch = pitch_minus_1(table);
    const uint32_t row = count << 3;
    if (row != 0) {
        uint64_t dst = uint64_t(table_base) << 8;
        uint64_t off = 0;
        bool more;
        do {  // (the original's loop runs once: it tests the offset before advancing it)
            copy(reinterpret_cast<void*>(dst), entries + off, row);
            dst += uint64_t(table_pitch * 8 + 8);
            more = off != 0;
            off += row;
        } while (more);
    }
}
D1_FAITHFUL(008be050, glyph_cache_upload);

}  // namespace d1::engine::gfx
