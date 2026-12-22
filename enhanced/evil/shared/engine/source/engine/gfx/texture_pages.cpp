// The textures the tag system makes, enhanced (P0086, P0093): the pages texture_build composes the gear into. The
// native texture is made where the engine makes the tag's object, with the size, mips and format it gives, and no
// console description is built. Its texels come from the engine's writes (texture_build). It still takes its bytes of
// the engine's streaming pool, whose allocation is what the engine ages and evicts the texture by. It ends when the engine frees the object (tag_object_free). The tag isn't out until this
// returns, so nothing binds it before.
#include "engine/gfx/texture_pages.h"
#include "engine/tag/tag_object.h"

#include <cstring>

#include "device_lists.h"

namespace d1::engine::gfx {
namespace {
uint32_t data_format(uint32_t format) { return game_function<D1_GAME_ABI uint32_t(uint32_t)>(0x007e3c40)(format); }
}  // namespace

// A page's cost to the engine's streaming budget: its texels' bytes (0: no texture of that format or size).
D1_GAME_ABI uint64_t tag_texture_size_enhanced(int32_t, uint64_t flags, uint64_t, uint32_t format, uint64_t, uint8_t mips,
                                               uint16_t w, uint16_t h) {
    return w == 0 || h == 0 || !(flags & 8) ? 0 : native_texture_bytes(data_format(format), w, h, mips);
}
D1_ENHANCED(007d3ba0, tag_texture_size_enhanced);

D1_GAME_ABI uint32_t tag_texture_create_enhanced(int32_t, uint64_t flags, uint64_t, uint32_t format, uint64_t, uint8_t mips,
                                                 uint16_t w, uint16_t h, uint64_t memory) {
    if (w == 0 || h == 0 || !(flags & 8)) return 0xFFFFFFFF;
    const uint32_t df = data_format(format);
    const uint64_t bytes = native_texture_bytes(df, w, h, mips);
    if (bytes == 0) return 0xFFFFFFFF;
    uint64_t place = 0;
    const uint32_t tag = game_function<D1_GAME_ABI uint32_t(int32_t, int32_t, uint64_t*, int32_t, int32_t, int32_t)>(0x000cdf40)(
        1, memory ? 0 : int32_t(bytes), memory ? nullptr : &place, 0, 1, 1);
    if (tag == 0xFFFFFFFF) return tag;
    std::memset(tag_object(tag), 0, 32);
    native_engine_texture_create(tag_object(tag), tag, df, w, h, mips);
    game_function<D1_GAME_ABI void(uint32_t)>(0x000ce4b0)(tag);
    return tag;
}
D1_ENHANCED(007d3cb0, tag_texture_create_enhanced);

D1_GAME_ABI bool strip_texture_build_enhanced(const uint8_t* file, int32_t bytes, const uint32_t* tag) {
    constexpr uint32_t kWidth = 0xC00, kHeight = 0x20;
    uint8_t* texture = tag_object(*tag);
    std::memset(texture, 0, 32);
    const uint32_t rows = bytes > 0x80 ? (uint32_t(bytes) - 0x80) / kWidth : 0;
    if (native_engine_texture_create(texture, *tag, 0x800001, kWidth, kHeight, 1))
        native_engine_texture_write(texture, file + 0x80, kWidth, kWidth, rows < kHeight ? rows : kHeight);
    return true;
}
D1_ENHANCED(007e5990, strip_texture_build_enhanced);

}  // namespace d1::engine::gfx
