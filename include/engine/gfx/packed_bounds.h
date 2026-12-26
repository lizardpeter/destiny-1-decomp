// 00832ab0. Each group contains four planes, one per lane. Names are proposed.
#pragma once
#include "engine/gfx/render_bounds.h"

namespace d1::engine::gfx {
struct PackedRenderPlanes {
    struct Group { __m128 x, y, z, offset; } groups[2];
};
static_assert(sizeof(PackedRenderPlanes) == 0x80);
D1_GAME_ABI bool packed_bounds_visible(const PackedRenderPlanes*, const RenderBounds*);
}  // namespace d1::engine::gfx
