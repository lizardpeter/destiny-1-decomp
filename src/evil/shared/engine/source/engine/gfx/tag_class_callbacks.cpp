// The graphics layer's tag class callbacks (include/engine/gfx/tag_class_callbacks.h).
#include "engine/gfx/tag_class_callbacks.h"

namespace d1::engine::gfx {

D1_GAME_ABI void graphics_tag_classes_register() {
    struct { uint32_t id, mask; } const classes[] = {{0x01947f48, 0x60}, {0x01947f38, 0x24}, {0x01947f28, 0xE0}, {0x01947f18, 0x40}};
    for (const auto& c : classes) {
        const uint32_t* id = image_global<const uint32_t*>(c.id);
        const uint32_t mask = c.mask;
        game_function<D1_GAME_ABI void(uint32_t, const uint32_t*, uint32_t, TagClassCallback*)>(0x000e7b00)(
            id ? *id : 0xFFFFFFFFu, &mask, 0, game_function<TagClassCallback>(0x00001df0));
    }
}
D1_FAITHFUL(007e7b40, graphics_tag_classes_register);

}  // namespace d1::engine::gfx
