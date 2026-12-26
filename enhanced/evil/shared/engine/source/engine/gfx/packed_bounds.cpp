// P0179. The input is already transposed in two groups of four planes.
#include "engine/gfx/packed_bounds.h"
#include <immintrin.h>

namespace d1::engine::gfx {
namespace {
__attribute__((target("avx2"))) inline __m256 pair(__m128 lo, __m128 hi) {
    return _mm256_insertf128_ps(_mm256_castps128_ps256(lo), hi, 1);
}
}  // namespace

D1_GAME_ABI __attribute__((target("avx2"))) bool packed_bounds_visible_enhanced(
    const PackedRenderPlanes* view, const RenderBounds* bounds) {
    const auto& a = view->groups[0];
    const auto& b = view->groups[1];
    const __m256 x = pair(a.x, b.x), y = pair(a.y, b.y), z = pair(a.z, b.z);
    const __m256 zero = _mm256_setzero_ps();
    // The original mask changes only W, which is unused in the center.
    const float* c = reinterpret_cast<const float*>(&bounds->sphere);
    const float* e = reinterpret_cast<const float*>(&bounds->extents);
    const __m256 dx = _mm256_mul_ps(x, _mm256_broadcast_ss(c));
    const __m256 dy = _mm256_mul_ps(y, _mm256_broadcast_ss(c + 1));
    const __m256 dz = _mm256_mul_ps(z, _mm256_broadcast_ss(c + 2));
    const __m256 distance = _mm256_add_ps(dz, _mm256_add_ps(dy, _mm256_add_ps(dx, pair(a.offset, b.offset))));
    const __m256 ex = _mm256_mul_ps(_mm256_broadcast_ss(e), _mm256_max_ps(_mm256_sub_ps(zero, x), x));
    const __m256 ey = _mm256_mul_ps(_mm256_broadcast_ss(e + 1), _mm256_max_ps(_mm256_sub_ps(zero, y), y));
    const __m256 ez = _mm256_mul_ps(_mm256_broadcast_ss(e + 2), _mm256_max_ps(_mm256_sub_ps(zero, z), z));
    const __m256 extent = _mm256_add_ps(_mm256_add_ps(ex, ey), ez);
    const __m256 reach = _mm256_min_ps(extent, _mm256_broadcast_ss(c + 3));
    return _mm256_movemask_ps(_mm256_cmp_ps(reach, _mm256_sub_ps(zero, distance), _CMP_LT_OS)) == 0;
}
D1_ENHANCED(00832ab0, packed_bounds_visible_enhanced);
}  // namespace d1::engine::gfx
