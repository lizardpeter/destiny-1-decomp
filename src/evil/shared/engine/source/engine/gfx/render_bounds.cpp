// 00832a00, checked by tests/replay/verify_render_bounds.py.
#include "engine/gfx/render_bounds.h"

namespace d1::engine::gfx {

D1_GAME_ABI bool render_bounds_visible(const RenderPlanes* view, const RenderBounds* bounds) {
    const __m128 zero = _mm_setzero_ps();
    const __m128 sphere = bounds->sphere;
    const __m128 radius = _mm_shuffle_ps(sphere, sphere, 0xff);
    const __m128 center = _mm_or_ps(_mm_and_ps(sphere, image_global<__m128>(0x016633b0)), image_global<__m128>(0x016633c0));
    for (const __m128 plane : view->planes) {
        const __m128 p = _mm_mul_ps(center, plane);
        const __m128 pairs = _mm_add_ps(p, _mm_shuffle_ps(p, p, 0x4e));
        const __m128 distance = _mm_add_ps(pairs, _mm_shuffle_ps(pairs, pairs, 0x93));
        const __m128 e = _mm_mul_ps(_mm_max_ps(_mm_sub_ps(zero, plane), plane), bounds->extents);
        const __m128 xy = _mm_add_ps(_mm_shuffle_ps(e, e, 0), _mm_shuffle_ps(e, e, 0x55));
        const __m128 extent = _mm_add_ps(_mm_shuffle_ps(e, e, 0xaa), xy);
        if (_mm_movemask_ps(_mm_cmplt_ps(_mm_min_ps(extent, radius), _mm_sub_ps(zero, distance))) == 15) return false;
    }
    return true;
}
D1_FAITHFUL(00832a00, render_bounds_visible);
}  // namespace d1::engine::gfx
