#include "engine/gfx/visibility_append.h"

namespace d1::engine::gfx::visibility {
namespace {
D1_GAME_ABI float visibility_eye_distance(const uint8_t* camera, const uint8_t* sphere) {
    return camera_distance(camera, sphere);
}
D1_FAITHFUL(00813000, visibility_eye_distance);

// Both tail calls target the selected implementation of 00837380.
// The chooser inspects just the low byte of its final stack argument.
D1_GAME_ABI void visibility_choose_list(uint8_t* state, uint32_t id, const uint8_t* view,
                                        const uint8_t* sphere, uint32_t flags, uint32_t, uint32_t, uint32_t first) {
    auto* list = reinterpret_cast<List*>(state + (uint8_t(first) ? 0 : sizeof(List)));
    game_function<Append>(0x00837380)(state, sphere, view, flags, id, list);
}
D1_FAITHFUL(00837530, visibility_choose_list);

D1_GAME_ABI void visibility_secondary(uint8_t* state, uint32_t id, const uint8_t* sphere,
                                      const uint8_t* view, uint32_t flags) {
    game_function<Append>(0x00837380)(state, sphere, view, flags, id, reinterpret_cast<List*>(state + sizeof(List)));
}
D1_FAITHFUL(00837360, visibility_secondary);

D1_GAME_ABI void visibility_store_item(uint8_t* item, const uint32_t* id, const uint8_t* object,
                                       const uint8_t* sphere, uint32_t, float distance) {
    store_item(item, id, object, sphere, distance);
}
D1_FAITHFUL(0083eb90, visibility_store_item);

void store_and_add(uint8_t* counters, uint8_t* item, const uint32_t* id, const uint8_t* object,
                   const uint8_t* sphere, uint32_t flags, float distance) {
    visibility_store_item(item, id, object, sphere, flags, distance);
    accumulate(counters, item + 29, 0);
}

D1_GAME_ABI void visibility_append(uint8_t* state, const uint8_t* sphere, const uint8_t* view,
                                   uint32_t flags, uint32_t id, List* list) {
    append<store_and_add>(state, sphere, view, flags, id, list);
}
D1_FAITHFUL(00837380, visibility_append);
}  // namespace
}  // namespace d1::engine::gfx::visibility
