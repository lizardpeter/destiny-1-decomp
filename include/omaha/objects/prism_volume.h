// Proposed layout and names from the point, box and closest-point queries.
#pragma once
#include "d1/image.h"
#include "omaha/relative_list.h"
#include "engine/math/ordered.h"
#include <cstddef>
#include <cstring>

namespace d1::omaha::prism {
using V = __m128;
struct Triangle { int8_t index[3]; };
static_assert(sizeof(Triangle) == 3);

struct alignas(16) Volume {
    V lower, upper;
    RelativeList vertices;
    RelativeList triangles;
    float height;
};
static_assert(offsetof(Volume, vertices) == 0x20 && offsetof(Volume, triangles) == 0x30);
static_assert(offsetof(Volume, height) == 0x40);
using Contains = D1_GAME_ABI V(const Volume*, const V*);
using Box = D1_GAME_ABI bool(const Volume*, const V*);
using Closest = D1_GAME_ABI V(const Volume*, const V*, V*, V*);
using Surface = D1_GAME_ABI V(const V*, const V*, V*);
using Winding = D1_GAME_ABI V(const V*, const V*, int, const V*);

inline V table(uint64_t va) { return image_global<V>(va); }
inline V choose(V mask, V a, V b) {
    return _mm_or_ps(_mm_and_ps(mask, a), _mm_andnot_ps(mask, b));
}
inline bool all(V value) {
    const V zero = _mm_setzero_ps();
    return _mm_movemask_ps(_mm_cmpeq_ps(_mm_xor_ps(value, _mm_cmpeq_ps(zero, zero)), zero)) == 15;
}
inline bool eligible(const Volume* v, const V* point) {
    if (!v->vertices.count || !v->triangles.count) return false;
    const auto pad = table(0x01ac6300);
    const auto in = _mm_and_ps(_mm_cmplt_ps(*point, _mm_add_ps(pad, v->upper)),
                               _mm_cmplt_ps(_mm_sub_ps(v->lower, pad), *point));
    return all(_mm_or_ps(in, table(0x01ac62b0))) && v->triangles.count > 0;
}
__attribute__((target("avx"))) inline V extrusion(float height) {
    return _mm_and_ps(engine::ordered::mul(_mm_set1_ps(height), _mm_setr_ps(0, 0, 1, 0)),
                      _mm_castsi128_ps(_mm_setr_epi32(-1, -1, -1, 0)));
}
struct Cell {
    V p[6];
    void load(const Volume& v, int64_t i) {
        const auto& tri = v.triangles.data<Triangle>()[i];
        for (int j = 0; j < 3; ++j) p[j] = v.vertices.data<V>()[tri.index[j]];
    }
    __attribute__((target("avx"))) void raise(V delta) {
        for (int j = 0; j < 3; ++j) p[j + 3] = engine::ordered::add(delta, p[j]);
    }
};

struct XYZ { float x, y, z; };
static_assert(sizeof(XYZ) == 12);
using PackedSurface = D1_GAME_ABI float(const XYZ*, const XYZ*, XYZ*);
inline V surface(const V* point, const V* corners, V* result) {
    XYZ p, tri[3], q;
    std::memcpy(&p, point, sizeof p);
    for (int j = 0; j < 3; ++j) std::memcpy(&tri[j], corners + j, sizeof(XYZ));
    const float d = game_function<PackedSurface>(0x000a9ca0)(&p, tri, &q);
    *result = _mm_setr_ps(q.x, q.y, q.z, 1);
    return _mm_set1_ps(d);
}

// Both end caps, then the two triangles of each side in winding order.
// The first equally close point wins. Distances and updates are per lane.
template<class Path>
inline void visit(const Cell& cell, const V* point, V* distance, V* result) {
    const auto update = [&](int i, int j, int k) {
        V face[] = {cell.p[i], cell.p[j], cell.p[k]}, candidate;
        const auto d = Path::measure(point, face, &candidate);
        const auto previous = *distance;
        *distance = _mm_min_ps(previous, d);
        *result = choose(_mm_cmplt_ps(*distance, previous), candidate, *result);
    };
    update(0, 1, 2);
    update(3, 4, 5);
    for (int i = 0; i < 3; ++i) {
        const int j = (i + 1) % 3;
        update(i, j, j + 3);
        // B0361: the original reuses the lower edge in both side triangles.
        update(i, j, i + 3);
    }
}
}  // namespace d1::omaha::prism
