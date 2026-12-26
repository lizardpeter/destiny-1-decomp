// 00832ab0. Each group contains four planes, one per lane. Names are proposed.
#pragma once
#include "engine/gfx/render_bounds.h"

namespace d1::engine::gfx {
struct PackedRenderPlanes {
    struct Group { __m128 x, y, z, offset; } groups[2];
};
static_assert(sizeof(PackedRenderPlanes) == 0x80);
D1_GAME_ABI bool packed_bounds_visible(const PackedRenderPlanes*, const RenderBounds*);
extern decltype(packed_bounds_visible) packed_bounds_visible_enhanced;

// 00832c10. The last two lanes of the second group start a second
// volume. Its first two planes repeat to fill the low four clip lanes.
struct ClippedRenderPlanes {
    PackedRenderPlanes planes;
    PackedRenderPlanes::Group remaining;
    __m128 inverse[2];    // reciprocal of plane normal dot direction
    __m128 parallel[2];   // all bits set for a near-zero dot product
};
static_assert(offsetof(ClippedRenderPlanes, remaining) == 0x80);
static_assert(offsetof(ClippedRenderPlanes, inverse) == 0xc0);
static_assert(offsetof(ClippedRenderPlanes, parallel) == 0xe0);
static_assert(sizeof(ClippedRenderPlanes) == 0x100);
D1_GAME_ABI bool clipped_bounds_visible(const ClippedRenderPlanes*, const RenderBounds*);
extern decltype(clipped_bounds_visible) clipped_bounds_visible_enhanced;

// Keep 00832ead as a floating comparison. An integer equality test
// misses a subnormal complement when DAZ is enabled on partial masks.
inline __m128 clipped_rejection_mask(__m128 failures) {
    auto zero = _mm_setzero_ps();
    const auto inverted = _mm_xor_ps(failures, _mm_cmpeq_ps(zero, zero));
    __asm__("" : "+x"(zero));
    return _mm_cmpeq_ps(inverted, zero);
}
}  // namespace d1::engine::gfx
