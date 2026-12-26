// Mesh instance flags. Verified by tests/replay/verify_mesh_visibility.py.
#include "engine/gfx/mesh_visibility.h"

#include <algorithm>
#include <cstring>

namespace d1::engine::gfx {
namespace {

template<bool occlusion>
void filter(int32_t count, const MeshVisibilityBit* state, const uint8_t* table, uint32_t mask, uint8_t* flags) {
    if (count <= 0) return;
    const auto update = [&](int32_t i) {
        const bool miss = !(table[state[i].index] & state[i].mask);
        const uint8_t keep = uint8_t(flags[i] & mask);
        if constexpr (occlusion) return std::max(keep, uint8_t(miss ? 8 : 0));
        return uint8_t(keep | (miss ? 0x80 : 0));
    };
    // Both originals read all four entries before writing the group. The tail is one at a time.
    int32_t i = 0;
    for (; i <= count - 4; i += 4) {
        const uint8_t next[] = {update(i), update(i + 1), update(i + 2), update(i + 3)};
        std::memcpy(flags + i, next, sizeof next);
    }
    for (; i < count; ++i) flags[i] = update(i);
}
}  // namespace

D1_GAME_ABI void mesh_visibility(const Mesh* mesh, const MeshVisibilityBit* state, const uint8_t* table, uint32_t mask, uint8_t* flags) {
    filter<false>(mesh->flag_count, state, table, mask, flags);
}
D1_FAITHFUL(00844d00, mesh_visibility);

D1_GAME_ABI void mesh_occlusion(const Mesh* mesh, const MeshVisibilityBit* state, const uint8_t* table, uint32_t mask, uint8_t* flags) {
    filter<true>(mesh->flag_count, state, table, mask, flags);
}
D1_FAITHFUL(00844e40, mesh_occlusion);

}  // namespace d1::engine::gfx
