// The UI glyph cache's upload (include/engine/gfx/glyph_cache.h). The file path is a proposal
// (docs/source-tree.md); the names are made up (records/names.tsv).
#include "engine/gfx/glyph_cache.h"

#include <cstring>
#include <type_traits>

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

D1_GAME_ABI bool glyph_cache_create(int32_t width, int32_t height, uint32_t entries, GlyphCache* cache) {
    auto alloc = [](uint64_t bytes) { return game_function<D1_GAME_ABI void*(uint64_t, uint32_t)>(0x000b4bd0)(bytes, 0x15); };
    auto texture = [&](uint32_t w, uint32_t h, auto format) {  // (format: made after the object, as the original)
        auto* t = static_cast<uint64_t*>(alloc(0x28));
        t[4] = t[3] = t[2] = t[1] = t[0] = 0;
        t[4] = game_function<D1_GAME_ABI uint64_t(void*, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t,
                                                  uint32_t)>(0x00f83530)(t, w, h, 1, 1, format(), 8, 0, 0);
        uint64_t* kept = t;
        if (uint32_t(t[4]) == 0 && (t[4] >> 32) == 0) game_function<D1_GAME_ABI void(void*)>(0x000b4c00)(t), kept = nullptr;
        game_function<D1_GAME_ABI uint64_t(uint64_t)>(0x007e3a00)(image_global<uint64_t>(0x026e2be8));
        const uint64_t memory = game_function<D1_GAME_ABI uint64_t(uint32_t, uint32_t)>(0x000b4a60)(uint32_t(t[4]), 0x15);
        game_function<D1_GAME_ABI void(void*, uint32_t)>(0x00f841b0)(kept, uint32_t(memory >> 8));
        return reinterpret_cast<uint32_t*>(kept);
    };
    // (the new cache, laid out as a GlyphCache: what is not installed is freed from here)
    struct {
        int32_t width, height;
        uint32_t entries, unknown_0c;
        void *atlas_source, *table_source;
        uint32_t *atlas_texture, *table_texture;
        uint32_t unknown_30;
        int32_t index;
    } made{width, height, entries, 0, nullptr, nullptr, nullptr, nullptr, 0, -1};
    void* const atlas_source = made.atlas_source = alloc(uint32_t(height * width));
    void* const table_source = made.table_source = alloc(uint64_t(entries) << 3);
    uint32_t* const atlas = made.atlas_texture = texture(uint32_t(width), uint32_t(height), [] { return 0x800001u; });
    uint32_t* const table = made.table_texture = texture(entries, 1, [] {  // (16_16_16_16 float)
        return game_function<D1_GAME_ABI uint32_t(uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t)>(0x00f7d320)(0xC, 7, 4, 5, 6, 7);
    });
    bool installed = false;
    if (atlas_source && table_source && atlas && table) {
        auto* c = reinterpret_cast<uint8_t*>(cache);
        auto swap = [&](auto& mine, size_t at) {
            std::remove_reference_t<decltype(mine)> theirs;
            std::memcpy(&theirs, c + at, sizeof theirs);
            std::memcpy(c + at, &mine, sizeof mine);
            mine = theirs;
        };
        swap(made.width, 0x00), swap(made.height, 0x04), swap(made.entries, 0x08);
        swap(made.atlas_source, 0x10), swap(made.table_source, 0x18);
        swap(made.atlas_texture, 0x20), swap(made.table_texture, 0x28);
        installed = true;
    }
    game_function<D1_GAME_ABI void(void*)>(0x008bdfb0)(&made);
    return installed;
}
D1_FAITHFUL(008bdc10, glyph_cache_create);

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
