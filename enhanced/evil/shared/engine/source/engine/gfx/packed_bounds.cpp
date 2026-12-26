// P0179. The input is already transposed in two groups of four planes.
#include "packed_plane_test.h"
#include "engine/math/ordered.h"
#include <immintrin.h>
#include <cfloat>

namespace d1::engine::gfx {
using wide::pair;

D1_GAME_ABI __attribute__((target("avx2"))) bool packed_bounds_visible_enhanced(
    const PackedRenderPlanes* view, const RenderBounds* bounds) {
    return !wide::Planes(*view).test(*bounds).rejected;
}
D1_ENHANCED(00832ab0, packed_bounds_visible_enhanced);

// P0186. Process all six bounds planes together. The two unused lanes
// carry distances needed by the second volume if the bounds survive.
D1_GAME_ABI __attribute__((target("avx2"))) bool clipped_bounds_visible_enhanced(
    const ClippedRenderPlanes* view, const RenderBounds* bounds) {
    const auto [distance, rejected] = wide::Planes(view->planes).test<true>(*bounds);
    if (rejected & 0x3f) return false;
    const __m256 zero = _mm256_setzero_ps();
    const auto* c = reinterpret_cast<const float*>(&bounds->sphere);
    const auto radius = _mm256_broadcast_ss(c + 3);
    const auto& p = view->remaining;
    const __m128 px = ordered::mul(_mm_set1_ps(c[0]), p.x);
    const __m128 py = ordered::mul(_mm_set1_ps(c[1]), p.y);
    const __m128 pz = ordered::mul(_mm_set1_ps(c[2]), p.z);
    const __m128 tail = ordered::add(pz, ordered::add(py, ordered::add(px, p.offset)));
    const __m128 first = _mm_permute_ps(_mm256_extractf128_ps(distance, 1), 0xea);
    const __m256 gap = ordered::add(radius, pair(first, tail));
    const __m256 inv = pair(view->inverse[0], view->inverse[1]);
    const __m256 parallel = pair(view->parallel[0], view->parallel[1]);
    // 00832e12 and 00832de5 have opposite NaN operand priority.
    const __m256 t = ordered::mul(_mm256_blend_ps(inv, gap, 0xf0), _mm256_blend_ps(gap, inv, 0xf0));
    const __m256 enter = _mm256_andnot_ps(parallel, _mm256_cmp_ps(inv, zero, _CMP_LT_OS));
    const __m256 leave = _mm256_andnot_ps(parallel, _mm256_cmp_ps(zero, inv, _CMP_LT_OS));
    const __m256 lower = _mm256_or_ps(_mm256_and_ps(t, enter), _mm256_andnot_ps(enter, _mm256_set1_ps(-FLT_MAX)));
    const __m256 upper = _mm256_or_ps(_mm256_and_ps(t, leave), _mm256_andnot_ps(leave, _mm256_set1_ps(FLT_MAX)));
    const __m256 fail = _mm256_and_ps(parallel, _mm256_cmp_ps(gap, zero, _CMP_LE_OS));

    // Keep the reduction tree and compare all lanes. With NaNs different
    // lanes can retain different endpoints after the horizontal reduction.
    __m128 lo = _mm_max_ps(_mm256_castps256_ps128(lower), _mm256_extractf128_ps(lower, 1));
    __m128 hi = _mm_min_ps(_mm256_castps256_ps128(upper), _mm256_extractf128_ps(upper, 1));
    lo = _mm_max_ps(lo, _mm_permute_ps(lo, 0x4e));
    hi = _mm_min_ps(hi, _mm_permute_ps(hi, 0x4e));
    lo = _mm_max_ps(lo, _mm_permute_ps(lo, 0x1b));
    hi = _mm_min_ps(hi, _mm_permute_ps(hi, 0x1b));
    // Fold the parallel failures independently. The writer uses full
    // masks, but preserve the original bit test for partial masks too.
    __m128 outside = _mm_or_ps(_mm256_castps256_ps128(fail), _mm256_extractf128_ps(fail, 1));
    outside = _mm_or_ps(outside, _mm_permute_ps(outside, 0x4e));
    outside = _mm_or_ps(outside, _mm_permute_ps(outside, 0x11));
    const auto zero4 = _mm_setzero_ps();
    const auto parallel_fail = clipped_rejection_mask(outside);
    const auto invalid = _mm_or_ps(_mm_cmple_ps(hi, lo), _mm_cmple_ps(hi, zero4));
    return _mm_movemask_ps(_mm_or_ps(invalid, parallel_fail)) == 0;
}
D1_ENHANCED(00832c10, clipped_bounds_visible_enhanced);
}  // namespace d1::engine::gfx
