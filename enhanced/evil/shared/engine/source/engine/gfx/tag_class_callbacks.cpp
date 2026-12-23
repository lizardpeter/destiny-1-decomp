// The graphics layer's tag class callbacks (include/engine/gfx/tag_class_callbacks.h), enhanced (P0099): the faithful
// registrations, and one for the sampler class. The console sampled through the descriptor a sampler tag holds and had
// nothing to do when one loaded; here its native samplers are made then, and the tag's data names them.
#include "engine/gfx/tag_class_callbacks.h"

#include "device_lists.h"

namespace d1::engine::gfx {

namespace {
constexpr uint32_t kSamplerClass = 0x80801A42;  // (data: +0 its size, 0x18; +8 the console's sampler descriptor)

D1_GAME_ABI uint64_t sampler_tag_event(uint32_t event, uint32_t tag, uint8_t* data) {
    (void)tag;
    if (event == kTagLoaded) native_sampler_loaded(data + 8);
    return 0;
}
}  // namespace

D1_GAME_ABI void graphics_tag_classes_register_enhanced() {
    const auto add = game_function<D1_GAME_ABI void(uint32_t, const uint32_t*, uint32_t, TagClassCallback*)>(0x000e7b00);
    struct { uint32_t id, mask; } const classes[] = {{0x01947f48, 0x60}, {0x01947f38, 0x24}, {0x01947f28, 0xE0}, {0x01947f18, 0x40}};
    for (const auto& c : classes) {
        const uint32_t* id = image_global<const uint32_t*>(c.id);
        const uint32_t mask = c.mask;
        add(id ? *id : 0xFFFFFFFFu, &mask, 0, game_function<TagClassCallback>(0x00001df0));
    }
    const uint32_t mask = 1u << kTagLoaded;
    add(kSamplerClass, &mask, 0, sampler_tag_event);
}
D1_ENHANCED(007e7b40, graphics_tag_classes_register_enhanced);

}  // namespace d1::engine::gfx
