// P0210 and P0211. Work on pairs of indexed triangles, keeping the original
// order for plane hits, nearest-point updates and equal-distance ties.
#include "omaha/objects/prism_volume.h"

namespace d1::omaha::prism {
namespace {
#define AVX2 __attribute__((target("avx2")))
using W = __m256;
using engine::ordered::add;
using engine::ordered::mul;
AVX2 inline W pair(V a, V b) { return _mm256_insertf128_ps(_mm256_castps128_ps256(a), b, 1); }
AVX2 inline W repeat(V a) { return pair(a, a); }
AVX2 inline W select(W mask, W a, W b) {
    return _mm256_or_ps(_mm256_and_ps(mask, a), _mm256_andnot_ps(mask, b));
}
AVX2 inline W sum3(W v) {
    return add(_mm256_permute_ps(v, 0xaa), add(_mm256_permute_ps(v, 0), _mm256_permute_ps(v, 0x55)));
}
AVX2 inline W unit(W v) {
    const auto n = sum3(mul(v, v)), half = _mm256_set1_ps(.5f);
    const auto estimate = _mm256_rsqrt_ps(n);
    const auto correction = _mm256_sub_ps(half, mul(mul(estimate, estimate), mul(n, half)));
    const auto next = add(estimate, mul(estimate, correction));
    const auto inv = select(_mm256_cmp_ps(next, next, _CMP_EQ_OQ), next, estimate);
    return _mm256_andnot_ps(_mm256_cmp_ps(inv, _mm256_set1_ps(__builtin_inff()), _CMP_EQ_OQ), mul(v, inv));
}
AVX2 inline V between(const Cell& cell, V delta, V point) {
    const auto a = pair(cell.p[0], add(delta, cell.p[0]));
    const auto b = pair(cell.p[1], add(delta, cell.p[1]));
    const auto c = pair(cell.p[2], add(delta, cell.p[2]));
    const auto u = unit(_mm256_sub_ps(b, a)), v = unit(_mm256_sub_ps(c, a));
    const auto normal = unit(_mm256_sub_ps(mul(_mm256_permute_ps(u, 0xc9), _mm256_permute_ps(v, 0xd2)),
                                           mul(_mm256_permute_ps(u, 0xd2), _mm256_permute_ps(v, 0xc9))));
    const auto offset = _mm256_sub_ps(_mm256_setzero_ps(), sum3(mul(a, normal)));
    const auto plane = select(repeat(table(0x01ac62b0)), offset, normal);
    const auto p = mul(repeat(point), plane);
    const auto halves = add(p, _mm256_permute_ps(p, 0x4e));
    const auto d = add(halves, _mm256_permute_ps(halves, 0x93));
    return _mm_and_ps(_mm_cmple_ps(_mm_set1_ps(-.01f), _mm256_castps256_ps128(d)),
                      _mm_cmple_ps(_mm256_extractf128_ps(d, 1), _mm_set1_ps(.01f)));
}

// Replicate each squared edge length against all four comparison lanes.
// The original suppresses the division only if all four are small.
template<int Lane>
AVX2 inline W small(W n, W sign, W limit) {
    const auto neg = _mm256_sub_ps(_mm256_setzero_ps(), _mm256_permute_ps(n, Lane * 0x55));
    const auto cmp = _mm256_cmp_ps(_mm256_max_ps(neg, mul(sign, neg)), limit, _CMP_LE_OS);
    const auto two = _mm256_and_ps(cmp, _mm256_permute_ps(cmp, 0x4e));
    return _mm256_and_ps(two, _mm256_permute_ps(two, 0xb1));
}

AVX2 inline int winding_pair(const Cell& first, const Cell& second, V point) {
    // Each half has a,b,c,a. Rotate the first three lanes to form edges.
    const auto a = pair(first.p[0], second.p[0]);
    const auto b = pair(first.p[1], second.p[1]);
    const auto c = pair(first.p[2], second.p[2]);
    const auto ab = _mm256_unpacklo_ps(a, b), ca = _mm256_unpacklo_ps(c, a);
    const auto x = _mm256_shuffle_ps(ab, ca, 0x44), y = _mm256_shuffle_ps(ab, ca, 0xee);
    const auto end = _mm256_permute_ps(y, 0xc9);
    const auto dx = _mm256_sub_ps(_mm256_permute_ps(x, 0xc9), x), dy = _mm256_sub_ps(end, y);
    const auto px = _mm256_set1_ps(point[0]), py = _mm256_set1_ps(point[1]);
    const auto margin = _mm256_set1_ps(.01f), zero = _mm256_setzero_ps();
    const auto start = _mm256_cmp_ps(y, add(py, margin), _CMP_LE_OS);
    const auto finish = _mm256_cmp_ps(_mm256_sub_ps(py, margin), end, _CMP_LT_OS);
    const auto epsilon = repeat(table(0x01ac6320));
    // A crossing needs both conditions true (up) or both false (down).
    // If neither triangle can contribute, the winding sum is zero.
    if (_mm256_movemask_ps(_mm256_xor_ps(start, finish)) == 255)
        return _mm256_movemask_ps(_mm256_cmp_ps(epsilon, zero, _CMP_LT_OS));
    const auto cross = _mm256_sub_ps(mul(dx, _mm256_sub_ps(py, y)), mul(dy, _mm256_sub_ps(px, x)));
    const auto n = _mm256_add_ps(zero, add(mul(dx, dx), mul(dy, dy)));
    const auto sign = repeat(table(0x01ac6380)), limit = repeat(table(0x01ac6330));
    auto skip = _mm256_blend_ps(small<0>(n, sign, limit), small<1>(n, sign, limit), 0x22);
    skip = _mm256_blend_ps(skip, small<2>(n, sign, limit), 0x44);
    const auto one = _mm256_set1_ps(1);
    const auto numerator = _mm256_andnot_ps(skip, cross);
    const auto d = _mm256_div_ps(mul(numerator, numerator), _mm256_blendv_ps(n, one, skip));
    const auto side = _mm256_or_ps(_mm256_cmp_ps(zero, cross, _CMP_LE_OS),
                                   _mm256_cmp_ps(d, mul(margin, margin), _CMP_LE_OS));
    const auto up = _mm256_and_ps(side, _mm256_and_ps(start, finish));
    const auto down = _mm256_andnot_ps(_mm256_or_ps(side, _mm256_or_ps(start, finish)), one);
    const auto sum = sum3(_mm256_sub_ps(_mm256_and_ps(up, one), down));
    return _mm256_movemask_ps(_mm256_or_ps(_mm256_cmp_ps(epsilon, sum, _CMP_LT_OS),
                                            _mm256_cmp_ps(sum, _mm256_sub_ps(zero, epsilon), _CMP_LT_OS)));
}
D1_GAME_ABI AVX2 V volume_contains_paired(const Volume* v, const V* point) {
    auto result = _mm_setzero_ps();
    if (!eligible(v, point)) return result;
    const V delta = extrusion(v->height);
    for (int64_t i = 0; i < v->triangles.count; i += 2) {
        Cell first, second;
        first.load(*v, i);
        const bool both = i + 1 < v->triangles.count;
        second.load(*v, both ? i + 1 : i);
        const auto mask = winding_pair(first, second, *point);
        if ((mask & 15) == 15) {
            result = between(first, delta, *point);
            if (all(result)) return result;
        }
        if (both && (mask & 240) == 240) {
            result = between(second, delta, *point);
            if (all(result)) return result;
        }
    }
    return result;
}
D1_ENHANCED(00235bc0, volume_contains_paired);

struct Direct {
    static V measure(const V* point, const V* corners, V* result) {
        return surface(point, corners, result);
    }
};
AVX2 inline W bounds_distance(const Cell& a, const Cell& b, V point) {
    auto lo = repeat(table(0x01ac6340)), hi = repeat(table(0x01ac6350));
    for (int j = 0; j < 6; ++j) {
        const auto p = pair(a.p[j], b.p[j]);
        lo = _mm256_min_ps(lo, p);
        hi = _mm256_max_ps(hi, p);
    }
    const auto q = repeat(point);
    const auto mid = add(hi, mul(_mm256_sub_ps(lo, hi), repeat(table(0x01ac63c0))));
    const auto near = select(_mm256_cmp_ps(mid, q, _CMP_LT_OS), hi, lo);
    const auto inside = _mm256_and_ps(_mm256_cmp_ps(lo, q, _CMP_LE_OS), _mm256_cmp_ps(q, hi, _CMP_LE_OS));
    const auto d = _mm256_sub_ps(q, select(inside, q, near));
    return _mm256_sqrt_ps(sum3(mul(d, d)));
}
D1_GAME_ABI AVX2 V volume_nearest_paired(const Volume* v, const V* point, V* distance, V* result) {
    const auto initial = *distance;
    if (all(volume_contains_paired(v, point))) {
        *result = *point;
        *distance = _mm_setzero_ps();
    } else {
        const auto delta = extrusion(v->height);
        for (int64_t i = 0; i < v->triangles.count; i += 2) {
            Cell a, b;
            const bool both = i + 1 < v->triangles.count;
            a.load(*v, i);
            b.load(*v, both ? i + 1 : i);
            a.raise(delta);
            b.raise(delta);
            const auto bounds = bounds_distance(a, b, *point);
            auto second = _mm256_extractf128_ps(bounds, 1);
            if (all(_mm_cmplt_ps(_mm256_castps256_ps128(bounds), *distance))) {
                visit<Direct>(a, point, distance, result);
                if (point == result || point == distance)
                    second = _mm256_extractf128_ps(bounds_distance(b, b, *point), 1);
            }
            // A hit in the first cell can tighten the bound for the second.
            if (both && all(_mm_cmplt_ps(second, *distance))) visit<Direct>(b, point, distance, result);
        }
    }
    return _mm_cmplt_ps(*distance, initial);
}
D1_ENHANCED(002361f0, volume_nearest_paired);
#undef AVX2
}  // namespace
}  // namespace d1::omaha::prism
