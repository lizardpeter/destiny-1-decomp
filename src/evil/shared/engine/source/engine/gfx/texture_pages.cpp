// The texture pages' size and create callbacks (include/engine/gfx/texture_pages.h). The file path is a
// proposal (docs/source-tree.md); the names are made up (records/names.tsv).
#include "engine/gfx/texture_pages.h"
#include "engine/tag/tag_object.h"

#include <cstring>

namespace d1::engine::gfx {

namespace {
uint32_t page_format(int32_t kind) { return kind == 2 ? 0x47 : kind == 1 ? 0x53 : kind == 0 ? 0x48 : 0; }
// The console library: the engine format's data format (007e3c40), whether it is one (00f7dab0), the tile mode
// for it (00f859b0), and the texture's description built (00f83530, returning bytes | alignment << 32).
bool data_format(uint32_t format, uint32_t& df) {
    df = game_function<D1_GAME_ABI uint32_t(uint32_t)>(0x007e3c40)(format);
    return game_function<D1_GAME_ABI bool(const uint32_t*)>(0x00f7dab0)(&df);
}
uint32_t tile_mode(int32_t dim, uint32_t df) {
    uint32_t tile;
    game_function<D1_GAME_ABI void(uint32_t*, uint32_t, uint32_t, uint32_t)>(0x00f859b0)(&tile, dim == 1 ? 10 : 7, df, 1);
    return dim == 1 ? 8 : tile;
}
uint64_t build(void* t, uint16_t w, uint16_t h, uint8_t mips, uint32_t df, uint32_t tile) {
    return game_function<D1_GAME_ABI uint64_t(void*, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t,
                                              uint32_t)>(0x00f83530)(t, w, h, 1, mips, df, tile, 0, 0);
}
}  // namespace

D1_GAME_ABI uint64_t tag_texture_size(int32_t dim, uint64_t flags, uint64_t, uint32_t format, uint64_t, uint8_t mips,
                                      uint16_t w, uint16_t h) {
    uint32_t df;
    if (w == 0 || h == 0 || !(flags & 8) || !data_format(format, df)) return 0;
    uint8_t t[32];
    const uint64_t r = build(t, w, h, mips, df, tile_mode(dim, df));
    return uint32_t(uint32_t(r >> 32) + uint32_t(r));
}
D1_FAITHFUL(007d3ba0, tag_texture_size);

D1_GAME_ABI uint32_t tag_texture_create(int32_t dim, uint64_t flags, uint64_t, uint32_t format, uint64_t, uint8_t mips,
                                        uint16_t w, uint16_t h, uint64_t memory) {
    uint32_t df;
    if (w == 0 || h == 0 || !(flags & 8) || !data_format(format, df)) return 0xFFFFFFFF;
    const uint32_t tile = tile_mode(dim, df);
    auto alloc = game_function<D1_GAME_ABI uint32_t(int32_t, int32_t, uint64_t*, int32_t, int32_t, int32_t)>(0x000cdf40);
    uint32_t tag;
    if (memory == 0) {
        uint64_t at = 0;
        uint8_t t[32];
        const uint64_t r = build(t, w, h, mips, df, tile);
        tag = alloc(1, int32_t(uint32_t(r >> 32) + uint32_t(r)), &at, 0, 1, 1);
        memory = -(r >> 32) & ((r >> 32) - 1 + at);  // (at, aligned up to the footprint's alignment)
    } else {
        tag = alloc(1, 0, nullptr, 0, 1, 1);
    }
    if (tag == 0xFFFFFFFF) return tag;
    uint8_t* texture = tag_object(tag);
    build(texture, w, h, mips, df, tile);
    game_function<D1_GAME_ABI void(void*, uint32_t)>(0x00f841b0)(texture, uint32_t(memory >> 8));
    game_function<D1_GAME_ABI void(uint32_t)>(0x000ce4b0)(tag);
    return tag;
}
D1_FAITHFUL(007d3cb0, tag_texture_create);

D1_GAME_ABI uint64_t texture_page_size(int32_t kind, uint16_t w, uint16_t h, uint8_t mips) {
    return game_function<decltype(tag_texture_size)>(0x007d3ba0)(0, 8, 3, page_format(kind), 0, mips, w, h);
}
D1_FAITHFUL(007d3350, texture_page_size);

D1_GAME_ABI uint32_t texture_page_create(int32_t kind, uint16_t w, uint16_t h, uint8_t mips, uint64_t memory) {
    return game_function<decltype(tag_texture_create)>(0x007d3cb0)(0, 8, 3, page_format(kind), 0, mips, w, h, memory);
}
D1_FAITHFUL(007d32b0, texture_page_create);

// 007e5990: a linear 3072 x 32 single-channel texture (its channel read as alpha) from a file's bytes, 0x80 of header
// first, in memory of its own.
D1_GAME_ABI bool strip_texture_build(const uint8_t* file, int32_t bytes, const uint32_t* tag) {
    uint8_t* texture = tag_object(*tag);
    const uint32_t size = uint32_t(build(texture, 0xC00, 0x20, 1, 0x800001, 8));
    auto* memory = game_function<D1_GAME_ABI uint8_t*(uint64_t, uint32_t)>(0x000b4a60)(size, 0xE);
    game_function<D1_GAME_ABI void*(void*, const void*, uint64_t)>(0x012aa7c0)(memory, file + 0x80, uint32_t(bytes) - 0x80);  // (memcpy)
    game_function<D1_GAME_ABI void(void*, uint32_t)>(0x00f841b0)(texture, uint32_t(uint64_t(memory) >> 8));
    game_function<D1_GAME_ABI void(void*, uint32_t)>(0x00f839a0)(texture, 0x10);
    return true;
}
D1_FAITHFUL(007e5990, strip_texture_build);

}  // namespace d1::engine::gfx
