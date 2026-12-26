// hkpConvexVerticesShape virtuals called by the transform methods in support_points.cpp.
#include "external_libraries/havok/convex_vertices.h"
#include <cstring>

namespace d1::havok::collision {

namespace {
#define HULL_POINTS_AVX2 __attribute__((target("avx2")))
HULL_POINTS_AVX2 inline __m256 pair(__m128 low, __m128 high) {
    return _mm256_insertf128_ps(_mm256_castps128_ps256(low), high, 1);
}

HULL_POINTS_AVX2 inline __m128 point_by_id(const VertexGroup* groups, uint32_t id) {
    const auto& group = groups[id >> 2];
    const uint32_t lane = id & 3;
    auto p = _mm_load_ss(reinterpret_cast<const float*>(&group.x) + lane);
    p = _mm_insert_ps(p, _mm_load_ss(reinterpret_cast<const float*>(&group.y) + lane), 0x10);
    p = _mm_insert_ps(p, _mm_load_ss(reinterpret_cast<const float*>(&group.z) + lane), 0x20);
    return _mm_castsi128_ps(_mm_insert_epi32(_mm_castps_si128(p), 0x3f000000 | id, 3));
}

HULL_POINTS_AVX2 inline __m256 points(__m256 xy_zr) {
    // x0 y0 x1 y1 z0 r z1 r -> x0 y0 z0 r x1 y1 z1 r
    return _mm256_castpd_ps(_mm256_permute4x64_pd(_mm256_castps_pd(xy_zr), 0xd8));
}

bool overlaps(const void* a, size_t na, const void* b, size_t nb) {
    const auto x = reinterpret_cast<uintptr_t>(a), y = reinterpret_cast<uintptr_t>(b);
    return x - y < nb || y - x < na;
}
}  // namespace

// P0184. Load just one lane per coordinate and store whole tagged pairs.
// Match the caller's odd-first order so its reloads cover entire stores.
HULL_POINTS_AVX2 D1_GAME_ABI void hull_vertices_indexed(
        void* self, const uint16_t* ids, int32_t n, __m128* out) {
    if (n <= 0) return;
    const auto& shape = *static_cast<const ConvexVertices*>(self);
    const auto* groups = shape.groups;
    if (n & 1) {
        *out++ = point_by_id(groups, *ids++);
        --n;
        if (!n) return;
    }
    // A store can supply a later ID or coordinate. Keep one-at-a-time
    // ordering in that case, including a read after the odd first store.
    const auto bytes = sizeof(*out) * n;
    if (overlaps(out, bytes, groups, sizeof(*groups) * shape.count) ||
        overlaps(out, bytes, ids, sizeof(*ids) * n)) {
        for (int32_t i = 0; i < n; ++i) out[i] = point_by_id(groups, ids[i]);
        return;
    }
    for (int32_t i = 0; i < n; i += 2) {
        const auto both = pair(point_by_id(groups, ids[i]), point_by_id(groups, ids[i + 1]));
        std::memcpy(out + i, &both, sizeof both);
    }
}
D1_ENHANCED(00c69520, hull_vertices_indexed);

// P0191. Consume one x/y/z group before either store so overlapping
// buffers see exactly the original forward order between groups.
HULL_POINTS_AVX2 D1_GAME_ABI const __m128* hull_spheres_paired(void* self, __m128* out) {
    const auto& shape = *static_cast<const ConvexVertices*>(self);
    const auto radius = _mm_set1_ps(shape.radius);
    auto* group = shape.groups;
    auto* dst = out;
    int32_t left = shape.vertex_count;
    for (; left >= 4; ++group, dst += 4, left -= 4) {
        const auto xz = pair(group->x, group->z), yr = pair(group->y, radius);
        const auto low = points(_mm256_unpacklo_ps(xz, yr));
        const auto high = points(_mm256_unpackhi_ps(xz, yr));
        std::memcpy(dst, &low, sizeof low);
        std::memcpy(dst + 2, &high, sizeof high);
    }
    if (left > 0) {
        const auto xz = pair(group->x, group->z), yr = pair(group->y, radius);
        const auto low = points(_mm256_unpacklo_ps(xz, yr));
        if (left == 3) dst[2] = _mm256_castps256_ps128(points(_mm256_unpackhi_ps(xz, yr)));
        if (left >= 2) std::memcpy(dst, &low, sizeof low);
        else dst[0] = _mm256_castps256_ps128(low);
    }
    return out;
}
D1_ENHANCED(00c69220, hull_spheres_paired);

}  // namespace d1::havok::collision
