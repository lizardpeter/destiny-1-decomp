#include "engine/gfx/visibility_append.h"

namespace d1::engine::gfx::visibility {
namespace {
void add_counts(uint8_t* counters, const uint8_t* increments, const uint8_t*) {
    accumulate(counters, increments, 0);
}

D1_GAME_ABI void visibility_append(uint8_t* state, const uint8_t* sphere, const uint8_t* view,
                                   uint32_t flags, uint32_t id, List* list) {
    append<add_counts>(state, sphere, view, flags, id, list);
}
D1_FAITHFUL(00837380, visibility_append);
}  // namespace
}  // namespace d1::engine::gfx::visibility
