// The tag system's resource event callback (include/engine/tag/tag_resource_event.h), enhanced (P0071): the
// faithful function, with the high mips' bind and the mip handles' apply that follows it declared to the native
// renderer as one change (native_texture_mips_pair_begin / _end), so a draw never sees the texture between the
// two and the bind is not prepared twice.
#include "engine/tag/tag_resource_event.h"

#include <cstring>

#include "device_lists.h"

namespace d1::engine::tag {

namespace {
// A tag's entry in its pool block (the tag table at *01a238a0, as include/engine/tag/tag_handle.h): the block's
// element base and the element's offset, without the header adjustment.
struct Entry {
    const uint8_t* block;
    uint64_t base;
    uint32_t offset;
};
Entry entry(uint32_t tag) {
    const int32_t hi = int32_t(tag) >> 13;
    const uint32_t pool = uint32_t(hi) & ((uint32_t(hi) >> 18) | 0x3FFu);
    const uint8_t* block = *image_global<const uint8_t* const*>(0x01a238a0) + uint64_t(pool) * 0x40;
    uint64_t base;
    uint32_t stride;
    std::memcpy(&base, block + 0x10, 8), std::memcpy(&stride, block + 0x30, 4);
    return {block, base, (tag & 0x1FFF) * stride};
}
// The data a tag names: the element's address less (the block's mask & the element's header).
uint64_t data(const Entry& e) {
    int32_t mask;
    uint64_t header;
    std::memcpy(&mask, e.block + 0x34, 4), std::memcpy(&header, reinterpret_cast<const uint8_t*>(e.base + e.offset + 8), 8);
    return e.base + e.offset - (uint64_t(int64_t(mask)) & header);
}
template <class T>
T field(const Entry& e, uint32_t at) {
    T v;
    std::memcpy(&v, reinterpret_cast<const uint8_t*>(e.base + e.offset + at), sizeof v);
    return v;
}
using Bind = D1_GAME_ABI bool(uint32_t, uint32_t, uint64_t);
}  // namespace

D1_GAME_ABI uint64_t tag_resource_event_enhanced(int32_t kind, uint32_t tag) {
    const Entry e = entry(tag);
    if (uint32_t(kind - 1) > 8) return 0;
    const uint16_t flags = field<uint16_t>(e, 4);
    if (kind == 1 || kind == 6) {
        const uint32_t resource = field<uint32_t>(e, 0x10);
        if ((flags & 0x20) && resource != 0xFFFFFFFF && image_global<uint8_t>(0x018dac11) == 0) {
            const uint32_t type = field<uint8_t>(e, 7);
            // (the resource's own memory, resolved before the high mips are looked up)
            const uint64_t memory = data(entry(resource));
            const uint32_t high = game_function<D1_GAME_ABI uint32_t(uint32_t)>(0x000de510)(resource);
            if (high != 0xFFFFFFFF && game_function<D1_GAME_ABI bool(uint32_t)>(0x000e0290)(high)) {
                game_function<D1_GAME_ABI void(uint32_t, uint32_t)>(0x000de3b0)(high, 0);
                native_texture_mips_pair_begin();  // P0071
                image_global<Bind*>(0x0254ee38)(type, tag, data(entry(high)));
                game_function<D1_GAME_ABI void(uint32_t, uint32_t, uint32_t)>(0x000e01e0)(tag, resource, high);
                native_texture_mips_pair_end();  // P0071
            } else {
                image_global<Bind*>(0x0254ee38)(type, tag, memory);
            }
            game_function<D1_GAME_ABI void(uint32_t, uint32_t)>(0x000de2a0)(resource, tag);
        }
        return 0;
    }
    if (kind != 5 && kind != 9) return 0;
    if (!(flags & 0x20) || image_global<uint8_t>(0x018dac11) != 0 || field<uint32_t>(e, 0x10) == 0xFFFFFFFF) return 0;
    const uint32_t low = game_function<D1_GAME_ABI uint32_t(uint32_t)>(0x000de470)(tag);
    game_function<D1_GAME_ABI void(uint32_t, uint32_t)>(0x000de960)(low, tag);
    return 0;
}
D1_ENHANCED(000cb940, tag_resource_event_enhanced);

}  // namespace d1::engine::tag
