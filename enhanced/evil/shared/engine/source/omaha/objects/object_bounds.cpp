// P0162. Finish the object's sphere directly when the intermediate box
// cannot be observed. Eight distances per vector, then pairs and a final single.
#include "omaha/objects/object_bounds.h"

#include <cstring>

namespace d1::omaha {
namespace {
using namespace bounds;
#define BOUNDS_AVX2 __attribute__((target("avx2")))
using Wide = __m256;
BOUNDS_AVX2 Wide repeat(V v) {
    return _mm256_insertf128_ps(_mm256_castps128_ps256(v), v, 1);
}
BOUNDS_AVX2 Wide lengths(Wide d2) {
    const Wide half = repeat(table(0x0162af90)), estimate = _mm256_rsqrt_ps(d2);
    const Wide correction = _mm256_sub_ps(half, mul(mul(estimate, estimate), mul(d2, half)));
    const Wide step = add(estimate, mul(estimate, correction));
    const Wide inverse = _mm256_blendv_ps(estimate, step, _mm256_cmp_ps(step, step, _CMP_ORD_Q));
    const Wide infinite = _mm256_cmp_ps(inverse, repeat(table(0x0162afa0)), _CMP_EQ_OQ);
    return _mm256_andnot_ps(infinite, mul(d2, inverse));
}

// Transpose four pairs of spheres to get x, y, z, radius for lanes 0,2,4,6 | 1,3,5,7.
BOUNDS_AVX2 Wide reaches(const V* spheres, V middle) {
    Wide s[4];
    std::memcpy(s, spheres, sizeof s);
    const Wide a = _mm256_unpacklo_ps(s[0], s[1]), b = _mm256_unpacklo_ps(s[2], s[3]);
    const Wide c = _mm256_unpackhi_ps(s[0], s[1]), d = _mm256_unpackhi_ps(s[2], s[3]);
    const Wide x = _mm256_sub_ps(_mm256_shuffle_ps(a, b, 0x44), repeat(copy_lane<0>(middle)));
    const Wide y = _mm256_sub_ps(_mm256_shuffle_ps(a, b, 0xee), repeat(copy_lane<1>(middle)));
    const Wide z = _mm256_sub_ps(_mm256_shuffle_ps(c, d, 0x44), repeat(copy_lane<2>(middle)));
    const Wide r = _mm256_shuffle_ps(c, d, 0xee);
    return add(r, lengths(add(mul(z, z), add(mul(x, x), mul(y, y)))));
}
}  // namespace

BOUNDS_AVX2 D1_GAME_ABI void bound_object_enhanced(const ObjectBounds* list, int32_t first, V* out) {
    const int end = list->count;
    if (first >= end || uintptr_t(out) - uintptr_t(list) < sizeof(ObjectBounds))
        return bound_object(list, first, out);
    // No bit of the temporary radius may enter the center or the final output.
    const V w = table(0x01ac62b0), keep = table(0x01ac62f0);
    if (!_mm_testz_si128(_mm_castps_si128(w), _mm_castps_si128(_mm_or_ps(keep, table(0x0162af70)))))
        return bound_object(list, first, out);

    const auto [hi, lo] = extents(list, first, end);
    const V middle = add(hi, mul(_mm_sub_ps(lo, hi), table(0x01ac63c0)));
    V radius = table(0x01ac6350);
    int i = first;
    for (; i + 7 < end; i += 8) {
        const Wide r = reaches(list->spheres + i, middle);
        // MAXPS selects the second operand on ties and unordered inputs.
        // Keep later ties. A NaN resets the running maximum, so take that
        // block and everything after it in original order below.
        if (_mm256_movemask_ps(_mm256_cmp_ps(r, r, _CMP_UNORD_Q))) break;
        const V pairs = _mm_max_ps(_mm256_castps256_ps128(r), _mm256_extractf128_ps(r, 1));
        const V groups = _mm_max_ps(pairs, _mm_movehdup_ps(pairs));
        radius = _mm_max_ps(radius, _mm_max_ps(copy_lane<0>(groups), copy_lane<2>(groups)));
    }
    for (; i + 1 < end; i += 2) {
        Wide pair;
        std::memcpy(&pair, list->spheres + i, sizeof pair);
        const Wide d = _mm256_sub_ps(pair, repeat(middle)), p = mul(d, d);
        const Wide d2 = add(_mm256_permute_ps(p, 0xaa), add(_mm256_permute_ps(p, 0), _mm256_permute_ps(p, 0x55)));
        const Wide r = add(_mm256_permute_ps(pair, 0xff), lengths(d2));
        radius = _mm_max_ps(radius, _mm256_castps256_ps128(r));
        radius = _mm_max_ps(radius, _mm256_extractf128_ps(r, 1));
    }
    if (i < end) {
        const V s = list->spheres[i];
        radius = _mm_max_ps(radius, add(copy_lane<3>(s), length(_mm_sub_ps(s, middle))));
    }
    *out = choose(keep, middle, radius);
}
#undef BOUNDS_AVX2
D1_ENHANCED(00334a40, bound_object_enhanced);

}  // namespace d1::omaha
