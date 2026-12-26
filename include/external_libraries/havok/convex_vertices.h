// hkpConvexVerticesShape. Field and method names are proposals (docs/havok-convex-vertices.md).
#pragma once

#include <cstddef>
#include <immintrin.h>

#include "d1/image.h"

namespace d1::havok::collision {

struct VertexGroup {
    __m128 x, y, z;
};
struct ConvexVertices {
    uint8_t unknown_00[0x18];
    float radius;
    uint8_t unknown_1c[0x24];
    const VertexGroup* groups;
    int32_t count;  // groups, including a partially filled last group
    uint8_t unknown_4c[4];
    int32_t vertex_count;
    uint8_t unknown_54[4];
    const __m128* planes;
    int32_t plane_count;
};
static_assert(sizeof(VertexGroup) == 0x30 && offsetof(VertexGroup, y) == 16 && offsetof(VertexGroup, z) == 32);
static_assert(offsetof(ConvexVertices, groups) == 0x40 && offsetof(ConvexVertices, count) == 0x48);
static_assert(offsetof(ConvexVertices, radius) == 0x18 && offsetof(ConvexVertices, vertex_count) == 0x50);

static_assert(offsetof(ConvexVertices, planes) == 0x58 && offsetof(ConvexVertices, plane_count) == 0x60);

// Signatures shared with the +0x50 and +0x68 dispatches in support_points.h.
using HullVertices = D1_GAME_ABI void(void*, const uint16_t*, int32_t, __m128*);
using HullSpheres = D1_GAME_ABI const __m128*(void*, __m128*);
HullVertices hull_vertices;
HullVertices hull_vertices_indexed;
HullSpheres hull_spheres;
HullSpheres hull_spheres_paired;

using SupportQuery = D1_GAME_ABI void(const ConvexVertices*, const __m128*, __m128*);
SupportQuery supporting_vertex;
SupportQuery supporting_vertex_paired;

namespace support {
using V = __m128;
template<int order> inline V shuffle(V x) { return _mm_shuffle_ps(x, x, order); }
inline V project(V direction, const VertexGroup& group) {
    const V x = _mm_mul_ps(shuffle<0>(direction), group.x);
    const V y = _mm_mul_ps(shuffle<0x55>(direction), group.y);
    const V z = _mm_mul_ps(shuffle<0xaa>(direction), group.z);
    return _mm_add_ps(_mm_add_ps(x, y), z);
}

struct Four {
    V dots, x, y, z, ids;
    __attribute__((target("avx"))) void update(V mask, Four v) {
        dots = _mm_blendv_ps(dots, v.dots, mask);
        x = _mm_blendv_ps(x, v.x, mask);
        y = _mm_blendv_ps(y, v.y, mask);
        z = _mm_blendv_ps(z, v.z, mask);
        ids = _mm_blendv_ps(ids, v.ids, mask);
    }

    // Strict comparison at each node. Lane 0 competes with 1, lane 2 with 3,
    // then the left winner competes with the right. This is significant on ties and NaNs.
    __attribute__((target("avx"))) V winner() const {
        V a = x, b = y, c = z, d = ids;
        _MM_TRANSPOSE4_PS(a, b, c, d);
        const V p = shuffle<0>(dots), q = shuffle<0x55>(dots), r = shuffle<0xaa>(dots), s = shuffle<0xff>(dots);
        const V ab = _mm_cmplt_ps(p, q), cd = _mm_cmplt_ps(r, s);
        const V right = _mm_cmplt_ps(_mm_blendv_ps(p, q, ab), _mm_blendv_ps(r, s, cd));
        return _mm_blendv_ps(_mm_blendv_ps(a, b, ab), _mm_blendv_ps(c, d, cd), right);
    }
};
}  // namespace support
}  // namespace d1::havok::collision
