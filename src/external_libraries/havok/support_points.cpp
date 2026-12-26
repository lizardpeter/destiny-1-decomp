// Two virtuals of hkpConvexTransformShape. The vertex conversion keeps the ID in w.
// The sphere conversion reads the child array from the end and sets w to the parent's radius.
#include "external_libraries/havok/support_points.h"

namespace d1::havok::collision {

__attribute__((target("avx"))) D1_GAME_ABI void transform_vertices(
        const ConvexTransform* s, const uint16_t* ids, int32_t n, __m128* out) {
    child_vertices(*s, ids, n, out);
    for (int32_t i = 0; i < n; ++i)
        out[i] = _mm_blend_ps(transform_point(*s, out[i]), out[i], 8);
}
D1_FAITHFUL(00c826a0, transform_vertices);

__attribute__((target("avx"))) D1_GAME_ABI __m128* transform_spheres(const ConvexTransform* s, __m128* out) {
    int32_t n;
    const auto* points = child_spheres(*s, out, n);
    if (n > 0) {
        const auto radius = _mm_set1_ps(s->radius);
        while (n > 0) {
            --n;
            out[n] = _mm_blend_ps(transform_point(*s, points[n]), radius, 8);
        }
    }
    return out;
}
D1_FAITHFUL(00c829b0, transform_spheres);

}  // namespace d1::havok::collision
