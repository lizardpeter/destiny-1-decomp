// P0208, P0209. Pair ray endpoints and project eight GSK points at once.
#include "external_libraries/havok/hull_ray.h"

namespace d1::havok::collision {
namespace {
__attribute__((target("avx2"))) inline __m256 pair(__m128 a, __m128 b) {
    return _mm256_insertf128_ps(_mm256_castps128_ps256(a), b, 1);
}
}  // namespace

__attribute__((target("avx2"))) D1_GAME_ABI
uint8_t cast_hull_ray_paired(const ConvexVertices* hull, const HullRay* ray, RayHit* out) {
    const bool planes = hull->plane_count != 0;
    hull_ray::Timer timer(planes);
    if (!planes) return hull_ray::gsk(hull, ray, out);
    const auto count = hull->plane_count;
    const float limit = out->fraction;
    const auto points = hull_ray::segment(*ray, limit);
    const auto ends = pair(points.from, points.to);
    const auto x = _mm256_permute_ps(ends, 0), y = _mm256_permute_ps(ends, 0x55);
    const auto z = _mm256_permute_ps(ends, 0xaa), w = _mm256_permute_ps(ends, 0xff);
    hull_ray::Clip clip;
    // A full final group wins ties on the first visit. Strict updates make its repeat redundant.
    for (int i = -4; i < count - 4; i += 4) {
        const int base = i < 0 ? count - 4 : i;
        const auto* p = hull->planes + base;
        auto a = p[0], b = p[1], c = p[2], d = p[3];
        _MM_TRANSPOSE4_PS(a, b, c, d);
        // Match the DPPS pairwise sum, with the two endpoints in separate halves.
        const auto xy = _mm256_add_ps(_mm256_mul_ps(x, pair(a, a)), _mm256_mul_ps(y, pair(b, b)));
        const auto zw = _mm256_add_ps(_mm256_mul_ps(z, pair(c, c)), _mm256_mul_ps(w, pair(d, d)));
        const auto dots = _mm256_add_ps(xy, zw);
        if (!clip.update(_mm256_castps256_ps128(dots), _mm256_extractf128_ps(dots, 1), hull_ray::plane_ids(base)))
            return 0;
    }
    return clip.finish(hull->planes, limit, out);
}
D1_ENHANCED(00c69610, cast_hull_ray_paired);

__attribute__((target("avx2"))) D1_GAME_ABI
void gsk_ray_support_paired(void*, const GskPoints* shape, const __m128* direction, void*, void*,
                            __m128* out, __m128* zero_a, __m128* zero_b) {
    *zero_a = _mm_setzero_ps();
    *zero_b = _mm_setzero_ps();
    const __m128* p = shape->data;
    int left = shape->count;
    if (left <= 4) {
        // A single group needs neither index tracking nor a second half.
        auto x = p[0], y = p[1], z = p[2], w = p[3];
        _MM_TRANSPOSE4_PS(x, y, z, w);
        const auto xx = _mm_mul_ps(x, _mm_permute_ps(*direction, 0));
        const auto yy = _mm_mul_ps(y, _mm_permute_ps(*direction, 0x55));
        const auto zz = _mm_mul_ps(z, _mm_permute_ps(*direction, 0xaa));
        const auto score = _mm_add_ps(_mm_add_ps(xx, yy), zz);
        const auto swapped = _mm_permute_ps(score, 0xb1);
        const auto right = _mm_cmplt_ps(score, swapped);
        const auto winner = _mm_max_ps(swapped, score);
        const auto ab = _mm_blendv_ps(p[0], p[1], _mm_permute_ps(right, 0));
        const auto cd = _mm_blendv_ps(p[2], p[3], _mm_permute_ps(right, 0xaa));
        *out = _mm_blendv_ps(cd, ab, _mm_cmplt_ps(_mm_permute_ps(winner, 0xaa), _mm_permute_ps(winner, 0)));
        return;
    }
    const auto dir = pair(*direction, *direction);
    const auto dx = _mm256_permute_ps(dir, 0), dy = _mm256_permute_ps(dir, 0x55);
    const auto dz = _mm256_permute_ps(dir, 0xaa);
    __m128 best;
    __m128i indices = _mm_setr_epi32(0, 1, 2, 3);
    __m128 ids = _mm_castsi128_ps(indices);
    int i = 0;
    for (;;) {
        // Repeat an unpaired final group in the high half without reading past the padding.
        const int next = left > 4 ? i + 4 : i;
        const auto a = pair(p[i], p[next]), b = pair(p[i + 1], p[next + 1]);
        const auto c = pair(p[i + 2], p[next + 2]), d = pair(p[i + 3], p[next + 3]);
        const auto ab = _mm256_unpacklo_ps(a, b), cd = _mm256_unpacklo_ps(c, d);
        const auto x = _mm256_shuffle_ps(ab, cd, 0x44), y = _mm256_shuffle_ps(ab, cd, 0xee);
        const auto z = _mm256_shuffle_ps(_mm256_unpackhi_ps(a, b), _mm256_unpackhi_ps(c, d), 0x44);
        const auto xy = _mm256_add_ps(_mm256_mul_ps(x, dx), _mm256_mul_ps(y, dy));
        const auto dots = _mm256_add_ps(xy, _mm256_mul_ps(z, dz));
        // Apply the groups in order. An initial unordered score locks just that lane.
        const auto low = _mm256_castps256_ps128(dots);
        if (i == 0) best = low;
        else {
            ids = _mm_blendv_ps(ids, _mm_castsi128_ps(indices), _mm_cmplt_ps(best, low));
            best = _mm_max_ps(low, best);
        }
        if (left <= 4) break;
        const auto high = _mm256_extractf128_ps(dots, 1);
        const auto second = _mm_add_epi32(indices, _mm_set1_epi32(4));
        ids = _mm_blendv_ps(ids, _mm_castsi128_ps(second), _mm_cmplt_ps(best, high));
        indices = _mm_add_epi32(indices, _mm_set1_epi32(8));
        best = _mm_max_ps(high, best);
        if (left <= 8) break;
        i += 8;
        left -= 8;
    }
    // Strict tests give ties to 0 over 1, 2 over 3 and then the latter pair.
    const auto swapped = _mm_permute_ps(best, 0xb1);
    const auto finalists = _mm_blendv_ps(ids, _mm_permute_ps(ids, 0xb1), _mm_cmplt_ps(best, swapped));
    const auto scores = _mm_max_ps(swapped, best);
    const auto winner = _mm_blendv_ps(_mm_permute_ps(finalists, 0xaa), finalists,
                                     _mm_cmplt_ps(_mm_permute_ps(scores, 0xaa), scores));
    *out = p[_mm_cvtsi128_si32(_mm_castps_si128(winner))];
}
D1_ENHANCED(011e1a40, gsk_ray_support_paired);
}  // namespace d1::havok::collision
