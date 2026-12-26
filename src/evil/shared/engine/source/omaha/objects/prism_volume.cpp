// Point and distance queries for extruded triangle lists. See docs/prism-volume.md.
#include "omaha/objects/prism_volume.h"

namespace d1::omaha::prism {
namespace {
V sum3(V v) {
    return _mm_add_ps(_mm_shuffle_ps(v, v, 0xaa),
                      _mm_add_ps(_mm_shuffle_ps(v, v, 0), _mm_shuffle_ps(v, v, 0x55)));
}
V normalize(V v, bool reverse = false) {
    const auto n = sum3(_mm_mul_ps(v, v)), half = _mm_set1_ps(.5f), estimate = _mm_rsqrt_ps(n);
    const auto a = _mm_mul_ps(estimate, estimate), b = _mm_mul_ps(n, half);
    const auto correction = _mm_sub_ps(half, reverse ? _mm_mul_ps(b, a) : _mm_mul_ps(a, b));
    const auto next = _mm_add_ps(estimate, _mm_mul_ps(estimate, correction));
    const auto inv = choose(_mm_cmpeq_ps(next, next), next, estimate);
    return _mm_andnot_ps(_mm_cmpeq_ps(inv, _mm_set1_ps(__builtin_inff())), _mm_mul_ps(v, inv));
}
V plane_distance(const V* p, V point, bool raised) {
    const V a = normalize(_mm_sub_ps(p[1], p[0]), raised);
    const V b = normalize(_mm_sub_ps(p[2], p[0]), raised);
    const V normal = normalize(_mm_sub_ps(
        _mm_mul_ps(_mm_shuffle_ps(a, a, 0xc9), _mm_shuffle_ps(b, b, 0xd2)),
        _mm_mul_ps(_mm_shuffle_ps(a, a, 0xd2), _mm_shuffle_ps(b, b, 0xc9))));
    const V offset = _mm_sub_ps(_mm_setzero_ps(), sum3(_mm_mul_ps(p[0], normal)));
    const V products = _mm_mul_ps(point, choose(table(0x01ac62b0), offset, normal));
    const V halves = _mm_add_ps(products, _mm_shuffle_ps(products, products, 0x4e));
    return _mm_add_ps(halves, _mm_shuffle_ps(halves, halves, 0x93));
}
D1_GAME_ABI __attribute__((target("avx"))) V volume_contains(const Volume* v, const V* point) {
    V result = _mm_setzero_ps();
    if (!eligible(v, point)) return result;
    const auto delta = extrusion(v->height);
    const auto tolerance = _mm_set1_ps(.01f);
    for (int64_t i = 0; i < v->triangles.count; ++i) {
        Cell cell;
        cell.load(*v, i);
        if (!all(game_function<Winding>(0x000a3e40)(point, cell.p, 3, &tolerance))) continue;
        cell.raise(delta);
        const auto top = plane_distance(cell.p + 3, *point, true);
        const auto base = plane_distance(cell.p, *point, false);
        result = _mm_and_ps(_mm_cmple_ps(top, tolerance), _mm_cmple_ps(_mm_set1_ps(-.01f), base));
        if (all(result)) break;
    }
    return result;
}
D1_FAITHFUL(00235bc0, volume_contains);

D1_GAME_ABI bool volume_box(const Volume* v, const V* bounds) {
    using Overlap = D1_GAME_ABI bool(const V*, const V*, int, const V*);
    const int n = int(v->vertices.count);
    if (n <= 0 || int(v->triangles.count) <= 0) return false;
    const auto h = _mm_set1_ps(v->height);
    return game_function<Overlap>(0x000a4020)(bounds, v->vertices.displacement ? v->vertices.data<V>() : nullptr, n, &h);
}
D1_FAITHFUL(00236120, volume_box);

D1_GAME_ABI V triangle_distance(const V* point, const V* corners, V* result) {
    return surface(point, corners, result);
}
D1_FAITHFUL(00090b20, triangle_distance);

struct Original {
    static V measure(const V* point, const V* corners, V* result) {
        return game_function<Surface>(0x00090b20)(point, corners, result);
    }
};
V lower_bound(const Cell& cell, V point) {
    const auto w = _mm_castsi128_ps(_mm_setr_epi32(0, 0, 0, -1));
    const auto one = _mm_setr_ps(0, 0, 0, 1);
    V lo = choose(w, one, table(0x01ac6340)), hi = choose(w, one, table(0x01ac6350));
    for (auto vertex : cell.p) {
        lo = _mm_min_ps(lo, vertex);
        hi = _mm_max_ps(hi, vertex);
    }
    const auto mid = _mm_add_ps(hi, _mm_mul_ps(_mm_sub_ps(lo, hi), table(0x01ac63c0)));
    const auto edge = choose(_mm_cmplt_ps(mid, point), hi, lo);
    const auto inside = _mm_and_ps(_mm_cmple_ps(lo, point), _mm_cmple_ps(point, hi));
    const auto d = _mm_sub_ps(point, choose(w, one, choose(inside, point, edge)));
    return _mm_sqrt_ps(sum3(_mm_mul_ps(d, d)));
}
D1_GAME_ABI __attribute__((target("avx"))) V volume_nearest(const Volume* v, const V* point, V* distance, V* result) {
    const auto initial = *distance;
    if (all(game_function<Contains>(0x00235bc0)(v, point))) {
        *result = *point;
        *distance = _mm_setzero_ps();
    } else {
        for (int64_t i = 0; i < v->triangles.count; ++i) {
            Cell cell;
            cell.load(*v, i);
            cell.raise(extrusion(v->height));
            if (all(_mm_cmplt_ps(lower_bound(cell, *point), *distance)))
                visit<Original>(cell, point, distance, result);
        }
    }
    return _mm_cmplt_ps(*distance, initial);
}
D1_FAITHFUL(002361f0, volume_nearest);

D1_GAME_ABI V volume_distance(const Volume* v, const V* point) {
    V limit = table(0x01ac6340), closest = _mm_setr_ps(0, 0, 0, 1);
    game_function<Closest>(0x002361f0)(v, point, &limit, &closest);
    return limit;
}
D1_FAITHFUL(00236770, volume_distance);
}  // namespace
}  // namespace d1::omaha::prism
