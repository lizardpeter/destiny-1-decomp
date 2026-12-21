// The glyph cache, enhanced (P0058, P0078): its two textures are native textures described where the engine
// makes them (glyph_cache_create: no T# is built), and each upload hands the new rows to the native image at
// the write (native_engine_texture_write). No texture memory is written, watched or read back, and draws
// name the textures by id.
#include "engine/gfx/glyph_cache.h"

#include <atomic>
#include <cstring>
#include <type_traits>

#include "device_lists.h"

namespace d1::engine::gfx {

// As the faithful glyph_cache_create, but each texture is described to the native renderer where the original
// builds its T# (00f83530) and binds memory to it (000b4a60, 00f841b0): no T# is built and no texture memory
// is allocated, the contents coming only from the uploads (P0078). The object stays the engine's 0x28 bytes
// (the native id in its first words, its +0x20 size and alignment as a linear layout's).
D1_GAME_ABI bool glyph_cache_create_enhanced(int32_t width, int32_t height, uint32_t entries, GlyphCache* cache) {
    auto alloc = [](uint64_t bytes) { return game_function<D1_GAME_ABI void*(uint64_t, uint32_t)>(0x000b4bd0)(bytes, 0x15); };
    static std::atomic<uint32_t> made{0};  // (a handle of its own for each texture: the engine gives them none)
    auto texture = [&](uint32_t w, uint32_t h, auto format, uint32_t bytes_per_texel) {
        auto* t = static_cast<uint64_t*>(alloc(0x28));
        t[4] = t[3] = t[2] = t[1] = t[0] = 0;
        const uint32_t f = format();
        uint64_t* kept = t;
        if (native_engine_texture_create(t, 0xD1C00000u | (made++ & 0xFFFFF), f, w, h, 1))  // P0078
            t[4] = uint64_t(256) << 32 | uint64_t(w) * h * bytes_per_texel;
        else
            game_function<D1_GAME_ABI void(void*)>(0x000b4c00)(t), kept = nullptr;
        game_function<D1_GAME_ABI uint64_t(uint64_t)>(0x007e3a00)(image_global<uint64_t>(0x026e2be8));
        return reinterpret_cast<uint32_t*>(kept);
    };
    struct {
        int32_t width, height;
        uint32_t entries, unknown_0c;
        void *atlas_source, *table_source;
        uint32_t *atlas_texture, *table_texture;
        uint32_t unknown_30;
        int32_t index;
    } mine{width, height, entries, 0, nullptr, nullptr, nullptr, nullptr, 0, -1};
    void* const atlas_source = mine.atlas_source = alloc(uint32_t(height * width));
    void* const table_source = mine.table_source = alloc(uint64_t(entries) << 3);
    uint32_t* const atlas = mine.atlas_texture = texture(uint32_t(width), uint32_t(height), [] { return 0x800001u; }, 1);
    // (16_16_16_16 float, selects x y z w: the data format 00f7d320(0xC, 7, 4, 5, 6, 7) makes, a pure function of them)
    uint32_t* const table = mine.table_texture = texture(entries, 1, [] { return 0xFAC70Cu; }, 8);
    bool installed = false;
    if (atlas_source && table_source && atlas && table) {
        auto* c = reinterpret_cast<uint8_t*>(cache);
        auto swap = [&](auto& v, size_t at) {
            std::remove_reference_t<decltype(v)> theirs;
            std::memcpy(&theirs, c + at, sizeof theirs);
            std::memcpy(c + at, &v, sizeof v);
            v = theirs;
        };
        swap(mine.width, 0x00), swap(mine.height, 0x04), swap(mine.entries, 0x08);
        swap(mine.atlas_source, 0x10), swap(mine.table_source, 0x18);
        swap(mine.atlas_texture, 0x20), swap(mine.table_texture, 0x28);
        installed = true;
    }
    game_function<D1_GAME_ABI void(void*)>(0x008bdfb0)(&mine);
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
