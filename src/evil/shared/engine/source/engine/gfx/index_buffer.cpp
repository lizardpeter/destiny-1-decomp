// Index buffers the engine's code creates (include/engine/gfx/index_buffer.h). The file path is a proposal
// (docs/source-tree.md); the names are made up (records/names.tsv).
#include "engine/gfx/index_buffer.h"

#include <cstring>

namespace d1::engine::gfx {

namespace {
// The object a tag names: the tag table (*01a238a0) block, element and generation mask (as
// device_context.cpp's resolve_tag, which the original inlines here too).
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
}  // namespace

D1_GAME_ABI uint32_t index_buffer_create(int32_t kind, int32_t usage, int32_t index_size, int32_t count,
                                         const void* data, uint32_t flags) {
    uint32_t tag = 0xFFFFFFFF;
    if (count == 0) return tag;
    if (!game_function<D1_GAME_ABI bool(int32_t)>(0x007d26f0)(usage) && usage != 0x30) return tag;
    tag = game_function<D1_GAME_ABI uint32_t(int32_t, int32_t, int32_t, int32_t, int32_t, int32_t)>(0x000cdf40)(6, 0, 0, 0, 1, 1);
    if (tag == 0xFFFFFFFF) return tag;
    uint8_t* ib = tag_object(tag);
    game_function<D1_GAME_ABI void(void*, int32_t, uint32_t, int32_t, const void*, int32_t, int32_t)>(0x007d2730)(
        ib, kind, flags, 0, data, count, index_size);
    const bool ok = game_function<D1_GAME_ABI bool(int32_t, int32_t, int32_t, const void*, void*)>(0x007e57a0)(
        kind, index_size, count, data, ib);
    if (kind == 1 && data != nullptr) {
        void* to = game_function<D1_GAME_ABI void*(void*, int32_t, int32_t)>(0x007d2800)(ib, 3, 0);
        game_function<D1_GAME_ABI void*(void*, const void*, uint64_t)>(0x012aa7c0)(to, data, uint32_t(count) * uint32_t(index_size));
        game_function<D1_GAME_ABI void(void*)>(0x007d2870)(ib);
    }
    if (ok) game_function<D1_GAME_ABI void(uint32_t)>(0x000ce4b0)(tag);
    else game_function<D1_GAME_ABI void(uint32_t*)>(0x000ce550)(&tag);
    return tag;
}
D1_FAITHFUL(007d4150, index_buffer_create);

}  // namespace d1::engine::gfx
