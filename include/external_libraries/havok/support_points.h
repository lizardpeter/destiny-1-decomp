// The hkpConvexTransformShape and c_havok_transform_shape virtual methods at slots 0x50 and 0x68.
// Names and fields are proposals. These are distinct from the type-14 shape in transform_chain.h.
#pragma once

#include "external_libraries/havok/platform.h"
#include "engine/math/ordered.h"

namespace d1::havok::collision {

using engine::ordered::add;
using engine::ordered::mul;

struct ConvexTransform {
    uint8_t unknown_00[0x18];
    float radius;
    uint8_t unknown_1c[12];
    void* child;
    uint8_t unknown_30[16];
    __m128 translation, rotation, scale, extra;
};
static_assert(offsetof(ConvexTransform, radius) == 0x18 && offsetof(ConvexTransform, child) == 0x28 &&
              offsetof(ConvexTransform, translation) == 0x40 && offsetof(ConvexTransform, extra) == 0x70);

using Vertices = D1_GAME_ABI void(const ConvexTransform*, const uint16_t*, int32_t, __m128*);
using Spheres = D1_GAME_ABI __m128*(const ConvexTransform*, __m128*);
Vertices transform_vertices;
Vertices transform_vertices_paired;
Spheres transform_spheres;
Spheres transform_spheres_paired;

inline void child_vertices(const ConvexTransform& s, const uint16_t* ids, int32_t n, __m128* out) {
    method<D1_GAME_ABI void(void*, const uint16_t*, int32_t, __m128*)>(s.child, 0x50)(s.child, ids, n, out);
}
inline const __m128* child_spheres(const ConvexTransform& s, __m128* out, int32_t& n) {
    const auto* points = method<D1_GAME_ABI const __m128*(void*, __m128*)>(s.child, 0x68)(s.child, out);
    n = method<D1_GAME_ABI int32_t(void*)>(s.child, 0x60)(s.child);
    return points;
}

// The w components hold the reference point for the extra scale. The fourth coordinate
// participates in intermediate arithmetic but the result's w is replaced at the end.
__attribute__((target("avx"))) inline __m128 reference_point(const ConvexTransform& s) {
    return _mm_setr_ps(s.translation[3], s.scale[3], s.extra[3], image_global<float>(0x0291eb10));
}
__attribute__((target("avx"))) inline __m128 rotation_factor(__m128 w) {
    const auto minus = _mm_xor_ps(image_global<__m128>(0x0291ec10), _mm_set1_ps(-0.0f));
    return add(minus, mul(w, w));
}
__attribute__((target("avx"))) inline __m128 transform_point(const ConvexTransform& s, __m128 p) {
    const auto v = add(mul(s.scale, p), mul(s.extra, _mm_sub_ps(p, reference_point(s))));
    const auto q = s.rotation;
    const auto w = _mm_permute_ps(q, 0xff);
    const auto along = mul(q, _mm_dp_ps(q, v, 0x7f));
    const auto cross = _mm_sub_ps(mul(q, _mm_permute_ps(v, 0xc9)), mul(_mm_permute_ps(q, 0xc9), v));
    const auto half = add(add(along, mul(v, rotation_factor(w))), mul(w, _mm_permute_ps(cross, 0xc9)));
    return add(s.translation, add(half, half));
}

}  // namespace d1::havok::collision
