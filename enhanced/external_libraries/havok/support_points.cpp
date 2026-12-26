// P0159. Prepare the common transform once, then rotate and scale two points per iteration.
#include "external_libraries/havok/support_points.h"
#include <cstring>

namespace d1::havok::collision {
namespace {
#define WIDE __attribute__((target("avx2")))
WIDE inline __m256 twice(__m128 x) {
    return _mm256_insertf128_ps(_mm256_castps128_ps256(x), x, 1);
}
struct PairTransform {
    __m256 translation, scale, extra, origin, q, w, factor, shuffled;
    WIDE explicit PairTransform(const ConvexTransform& s) {
        const auto qw = _mm_permute_ps(s.rotation, 0xff);
        translation = twice(s.translation);
        scale = twice(s.scale);
        extra = twice(s.extra);
        origin = twice(reference_point(s));
        q = twice(s.rotation);
        w = twice(qw);
        factor = twice(rotation_factor(qw));
        shuffled = twice(_mm_permute_ps(s.rotation, 0xc9));
    }
    template<bool spheres, bool single = false>
    WIDE void apply(const __m128* points, __m128* out, __m128 radius) const {
        __m256 p;
        if constexpr (single) p = twice(*points);
        else std::memcpy(&p, points, sizeof p);
        const auto v = add(mul(scale, p), mul(extra, _mm256_sub_ps(p, origin)));
        const auto along = mul(q, _mm256_dp_ps(q, v, 0x7f));
        const auto cross = _mm256_sub_ps(mul(q, _mm256_permute_ps(v, 0xc9)), mul(shuffled, v));
        const auto half = add(add(along, mul(v, factor)), mul(w, _mm256_permute_ps(cross, 0xc9)));
        const auto result = _mm256_blend_ps(add(translation, add(half, half)), spheres ? twice(radius) : p, 0x88);
        if constexpr (single) *out = _mm256_castps256_ps128(result);
        else std::memcpy(out, &result, sizeof result);
    }
};
}  // namespace

WIDE D1_GAME_ABI void transform_vertices_paired(
        const ConvexTransform* s, const uint16_t* ids, int32_t n, __m128* out) {
    child_vertices(*s, ids, n, out);
    if (n <= 0) return;
    const PairTransform transform(*s);
    if (n & 1) {
        transform.apply<false, true>(out, out, _mm_setzero_ps());
        ++out;
    }
    for (; n >= 2; n -= 2, out += 2) transform.apply<false>(out, out, _mm_setzero_ps());
}
D1_ENHANCED(00c826a0, transform_vertices_paired);

WIDE D1_GAME_ABI __m128* transform_spheres_paired(const ConvexTransform* s, __m128* out) {
    int32_t n;
    const auto* points = child_spheres(*s, out, n);
    if (n <= 0) return out;
    const auto radius = _mm_set1_ps(s->radius);
    // Descending order matters if a write feeds the very next read.
    if (n >= 2 && points != out + 1) {
        const PairTransform transform(*s);
        while (n >= 2) {
            n -= 2;
            transform.apply<true>(points + n, out + n, radius);
        }
        if (n) transform.apply<true, true>(points, out, radius);
        return out;
    }
    while (n > 0) {
        --n;
        out[n] = _mm_blend_ps(transform_point(*s, points[n]), radius, 8);
    }
    return out;
}
D1_ENHANCED(00c829b0, transform_spheres_paired);

}  // namespace d1::havok::collision
