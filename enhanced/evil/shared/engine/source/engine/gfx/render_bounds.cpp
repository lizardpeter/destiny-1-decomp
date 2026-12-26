// P0169. The six planes of 00832a00 tested together.
#include "engine/gfx/render_bounds.h"
#include <immintrin.h>

namespace d1::engine::gfx {

D1_GAME_ABI __attribute__((target("avx2"))) bool render_bounds_visible_enhanced(const RenderPlanes* view, const RenderBounds* bounds) {
    // The pinned masks at 016633b0 and 016633c0 make the center (x,y,z,1).
    const auto* sphere = reinterpret_cast<const float*>(&bounds->sphere);
    const auto* extent_xyz = reinterpret_cast<const float*>(&bounds->extents);
    // Transpose the three pairs. Each coordinate gets planes 0,2,4,4 and 1,3,5,5.
    const __m256 a = _mm256_loadu_ps(reinterpret_cast<const float*>(view->planes));
    const __m256 b = _mm256_loadu_ps(reinterpret_cast<const float*>(view->planes + 2));
    const __m256 c = _mm256_loadu_ps(reinterpret_cast<const float*>(view->planes + 4));
    const __m256 xy = _mm256_shuffle_ps(a, b, 0x44), zw = _mm256_shuffle_ps(a, b, 0xee);
    const __m256 x = _mm256_shuffle_ps(xy, c, 0x08), y = _mm256_shuffle_ps(xy, c, 0x5d);
    const __m256 z = _mm256_shuffle_ps(zw, c, 0xa8), w = _mm256_shuffle_ps(zw, c, 0xfd);
    const __m256 zero = _mm256_setzero_ps();
    // All four original distance lanes have the same comparison result.
    // Keep lane 0's (x + z) + (w + y), including the multiplication by 1
    // in case a subnormal w is flushed by the original multiplication.
    const __m256 one = _mm256_broadcast_ss(&image_global<const float>(0x016633cc));
    const __m256 xz = _mm256_add_ps(_mm256_mul_ps(x, _mm256_broadcast_ss(sphere + 0)), _mm256_mul_ps(z, _mm256_broadcast_ss(sphere + 2)));
    const __m256 wy = _mm256_add_ps(_mm256_mul_ps(w, one), _mm256_mul_ps(y, _mm256_broadcast_ss(sphere + 1)));
    const __m256 negative = _mm256_sub_ps(zero, _mm256_add_ps(xz, wy));
    const __m256 dx = _mm256_mul_ps(_mm256_max_ps(_mm256_sub_ps(zero, x), x), _mm256_broadcast_ss(extent_xyz + 0));
    const __m256 dy = _mm256_mul_ps(_mm256_max_ps(_mm256_sub_ps(zero, y), y), _mm256_broadcast_ss(extent_xyz + 1));
    const __m256 dz = _mm256_mul_ps(_mm256_max_ps(_mm256_sub_ps(zero, z), z), _mm256_broadcast_ss(extent_xyz + 2));
    const __m256 extent = _mm256_add_ps(dz, _mm256_add_ps(dx, dy));
    const __m256 radius = _mm256_broadcast_ss(sphere + 3);
    return !_mm256_movemask_ps(_mm256_cmp_ps(_mm256_min_ps(extent, radius), negative, _CMP_LT_OQ));
}
D1_ENHANCED(00832a00, render_bounds_visible_enhanced);
}  // namespace d1::engine::gfx
