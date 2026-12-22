// tag_texture_create, enhanced (P0086): a texture the tag system makes (the pages texture_build composes the
// gear into) is described to the native renderer where the engine makes it, with the size, mips and format it
// gives. The object is only the console description: past it is whatever the object there before left, so the
// native texture cannot take its size from the fields a package's texture has there (+0x28..0x34). It ends when
// the engine frees the object (tag_object_free). The tag isn't out until this returns, so nothing binds it before.
#include "engine/gfx/texture_pages.h"
#include "engine/tag/tag_object.h"

#include "device_lists.h"

namespace d1::engine::gfx {

D1_GAME_ABI uint32_t tag_texture_create_enhanced(int32_t dim, uint64_t flags, uint64_t a3, uint32_t format, uint64_t a5,
                                                 uint8_t mips, uint16_t w, uint16_t h, uint64_t memory) {
    const uint32_t tag = tag_texture_create(dim, flags, a3, format, a5, mips, w, h, memory);
    if (tag == 0xFFFFFFFF) return tag;
    const uint32_t data_format = game_function<D1_GAME_ABI uint32_t(uint32_t)>(0x007e3c40)(format);
    native_engine_texture_create(tag_object(tag), tag, data_format, w, h, mips);
    return tag;
}
D1_ENHANCED(007d3cb0, tag_texture_create_enhanced);

}  // namespace d1::engine::gfx
