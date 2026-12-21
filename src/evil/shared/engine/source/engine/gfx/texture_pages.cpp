// The texture pages' size and create callbacks (include/engine/gfx/texture_pages.h). The file path is a
// proposal (docs/source-tree.md); the names are made up (records/names.tsv).
#include "engine/gfx/texture_pages.h"

#include <cstring>

namespace d1::engine::gfx {

namespace {
// The object a tag names (as device_context.cpp's resolve_tag, which the original inlines here too).
uint8_t* tag_object(uint32_t tag) {
    const int32_t hi = int32_t(tag) >> 13;
    const uint64_t block = uint64_t((uint32_t(hi) >> 18 | 0x3FF) & uint32_t(hi)) << 6;
    const uint8_t* table = *image_global<const uint8_t* const*>(0x01a238a0);
    uint8_t* base;
    int32_t size, mask;
    std::memcpy(&base, table + block + 0x10, 8);
    std::memcpy(&size, table + block + 0x30, 4);
    std::memcpy(&mask, table + block + 0x34, 4);
    const uint64_t at = uint64_t(uint32_t((tag & 0x1FFF) * uint32_t(size)));
    uint64_t gen;
    std::memcpy(&gen, base + at + 8, 8);
    return base + at - (uint64_t(int64_t(mask)) & gen);
}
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
    return tag_texture_size(0, 8, 3, page_format(kind), 0, mips, w, h);
}
D1_FAITHFUL(007d3350, texture_page_size);

D1_GAME_ABI uint32_t texture_page_create(int32_t kind, uint16_t w, uint16_t h, uint8_t mips, uint64_t memory) {
    return tag_texture_create(0, 8, 3, page_format(kind), 0, mips, w, h, memory);
}
D1_FAITHFUL(007d32b0, texture_page_create);

}  // namespace d1::engine::gfx
