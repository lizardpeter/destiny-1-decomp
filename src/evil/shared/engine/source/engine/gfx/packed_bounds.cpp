// 00832ab0, used by the visibility loops in 0083d2c0.
#include "engine/gfx/packed_bounds.h"

namespace d1::engine::gfx {
D1_GAME_ABI bool packed_bounds_visible(const PackedRenderPlanes* view, const RenderBounds* bounds) {
    const __m128 zero = _mm_setzero_ps();
    const __m128 sphere = bounds->sphere, e = bounds->extents;
    const __m128 center = _mm_or_ps(_mm_and_ps(sphere, image_global<__m128>(0x016633d0)), image_global<__m128>(0x016633e0));
    const __m128 radius = _mm_shuffle_ps(sphere, sphere, 0xff);
    __m128 rejected = zero;
    for (const auto& p : view->groups) {
        const __m128 x = _mm_mul_ps(p.x, _mm_shuffle_ps(center, center, 0));
        const __m128 y = _mm_mul_ps(p.y, _mm_shuffle_ps(center, center, 0x55));
        const __m128 z = _mm_mul_ps(p.z, _mm_shuffle_ps(center, center, 0xaa));
        const __m128 distance = _mm_add_ps(z, _mm_add_ps(y, _mm_add_ps(x, p.offset)));
        const __m128 ex = _mm_mul_ps(_mm_shuffle_ps(e, e, 0), _mm_max_ps(_mm_sub_ps(zero, p.x), p.x));
        const __m128 ey = _mm_mul_ps(_mm_shuffle_ps(e, e, 0x55), _mm_max_ps(_mm_sub_ps(zero, p.y), p.y));
        const __m128 ez = _mm_mul_ps(_mm_shuffle_ps(e, e, 0xaa), _mm_max_ps(_mm_sub_ps(zero, p.z), p.z));
        const __m128 extent = _mm_add_ps(_mm_add_ps(ex, ey), ez);
        rejected = _mm_or_ps(rejected, _mm_cmplt_ps(_mm_min_ps(extent, radius), _mm_sub_ps(zero, distance)));
    }
    return _mm_movemask_ps(rejected) == 0;
}
D1_FAITHFUL(00832ab0, packed_bounds_visible);
}  // namespace d1::engine::gfx
