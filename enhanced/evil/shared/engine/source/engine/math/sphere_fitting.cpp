// P0171. Fit the nine points submitted at 0086363c. The other known caller
// (0086c008) submits one point. The faithful implementation handles every other size.
#include <immintrin.h>

#include "d1/image.h"
#include "engine/math/ordered.h"

namespace d1 {
D1_GAME_ABI void fit_bounding_sphere(__m128*, const __m128*, int);
namespace {
using V = __m128;
using engine::ordered::add;
using engine::ordered::mul;
V table(uint64_t va) { return image_global<V>(va); }
V select(V mask, V a, V b) { return _mm_or_ps(_mm_and_ps(mask, a), _mm_andnot_ps(mask, b)); }
V pad(V total) { return _mm_max_ps(mul(total, table(0x01612750)), table(0x01612760)); }

#define SPHERE_INLINE __attribute__((target("avx2"), always_inline)) inline
SPHERE_INLINE __m256 pair(V a, V b) {
    return _mm256_insertf128_ps(_mm256_castps128_ps256(a), b, 1);
}

SPHERE_INLINE V seed(const V* points) {
    // Columns for points 1 through 8. Retain the first ordered pair at the maximum.
    const __m256 a = pair(points[1], points[5]), b = pair(points[2], points[6]);
    const __m256 c = pair(points[3], points[7]), d = pair(points[4], points[8]);
    const __m256 ab = _mm256_unpacklo_ps(a, b), cd = _mm256_unpacklo_ps(c, d);
    const __m256 x = _mm256_shuffle_ps(ab, cd, 0x44), y = _mm256_shuffle_ps(ab, cd, 0xee);
    const __m256 z = _mm256_shuffle_ps(_mm256_unpackhi_ps(a, b), _mm256_unpackhi_ps(c, d), 0x44);
    const __m256i indices = _mm256_setr_epi32(1, 2, 3, 4, 5, 6, 7, 8);
    const __m256 negative = _mm256_set1_ps(-1);
    __m256 largest = negative, rows[8];
    for (int i = 0; i < 8; ++i) {
        const auto* p = reinterpret_cast<const float*>(points + i);
        const __m256 dx = _mm256_sub_ps(_mm256_broadcast_ss(p), x);
        const __m256 dy = _mm256_sub_ps(_mm256_broadcast_ss(p + 1), y);
        const __m256 dz = _mm256_sub_ps(_mm256_broadcast_ss(p + 2), z);
        const __m256 xy = _mm256_add_ps(_mm256_mul_ps(dx, dx), _mm256_mul_ps(dy, dy));
        const __m256 d2 = _mm256_add_ps(_mm256_mul_ps(dz, dz), xy);
        const __m256 valid = _mm256_castsi256_ps(_mm256_cmpgt_epi32(indices, _mm256_set1_epi32(i)));
        rows[i] = _mm256_blendv_ps(negative, d2, valid);
        largest = _mm256_max_ps(rows[i], largest);  // unordered candidates lose
    }
    V best = table(0x01ac6380);
    V first = points[0], second = first;
    V m = _mm_max_ps(_mm256_castps256_ps128(largest), _mm256_extractf128_ps(largest, 1));
    m = _mm_max_ps(m, _mm_shuffle_ps(m, m, 0x4e));
    m = _mm_max_ps(m, _mm_shuffle_ps(m, m, 0xb1));
    if (_mm_cvtss_f32(m) > _mm_cvtss_f32(best)) {
        const __m256 target = _mm256_broadcast_ps(&m);
        for (int i = 0; i < 8; ++i) {
            const unsigned hits = _mm256_movemask_ps(_mm256_cmp_ps(rows[i], target, _CMP_EQ_OQ));
            if (hits) {
                best = m;
                first = points[i];
                second = points[1 + __builtin_ctz(hits)];
                break;
            }
        }
    }
    const V half = table(0x01ac63c0), span = _mm_sqrt_ps(best);
    const V midpoint = add(second, mul(_mm_sub_ps(first, second), half));
    return select(table(0x01ac62b0), add(mul(half, span), pad(span)), midpoint);
}

D1_GAME_ABI __attribute__((target("avx2"))) void fit_bounding_sphere_enhanced(V* out, const V* points, int count) {
    if (count == 1) {
        *out = _mm_and_ps(points[0], table(0x01612770));
        return;
    }
    if (count != 9) return fit_bounding_sphere(out, points, count);
    V sphere = seed(points);
    *out = sphere;
    for (int i = 0; i < 9; ++i) {
        const V p = points[i], delta = _mm_sub_ps(sphere, p);
        const V sq = _mm_mul_ps(delta, delta);
        const V xy = _mm_add_ps(_mm_shuffle_ps(sq, sq, 0), _mm_shuffle_ps(sq, sq, 0x55));
        const V d2 = _mm_add_ps(_mm_shuffle_ps(sq, sq, 0xaa), xy);
        const V radius = _mm_shuffle_ps(sphere, sphere, 0xff);
        if (!(_mm_cvtss_f32(_mm_mul_ss(radius, radius)) < _mm_cvtss_f32(d2))) continue;
        const V distance = _mm_sqrt_ps(d2);
        const V total = add(radius, distance);
        const V half = mul(total, table(0x01ac63c0));
        const V center = add(p, _mm_div_ps(mul(delta, half), distance));
        sphere = select(table(0x01ac62b0), add(half, pad(total)), center);
        *out = sphere; // the output may be one of the remaining points
    }
}
D1_ENHANCED(000a5eb0, fit_bounding_sphere_enhanced);
}  // namespace
}  // namespace d1
