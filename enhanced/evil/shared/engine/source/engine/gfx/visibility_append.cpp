// P0177. Widen the first sixteen bytes of each accepted item's counters.
#include "visibility_store.h"

namespace d1::engine::gfx::visibility {
namespace {
D1_GAME_ABI __attribute__((target("avx2"))) void visibility_append_enhanced(
    uint8_t* state, const uint8_t* sphere, const uint8_t* view, uint32_t flags, uint32_t id, List* list) {
    append<store_and_add_wide>(state, sphere, view, flags, id, list);
}
D1_ENHANCED(00837380, visibility_append_enhanced);
}  // namespace
}  // namespace d1::engine::gfx::visibility
