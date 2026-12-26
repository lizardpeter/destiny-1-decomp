// hkpConvexVerticesShape, PS4 01.33. Each group stores four points as x, y and z columns.
#include "external_libraries/havok/convex_vertices.h"

namespace d1::havok::collision {

D1_GAME_ABI void hull_vertices(void* self, const uint16_t* ids, int32_t n, __m128* out) {
    const auto* shape = static_cast<const ConvexVertices*>(self);
    for (int32_t i = 0; i < n; ++i) {
        const auto id = ids[i];
        const auto& group = shape->groups[id >> 2];
        __m128 rows[] = {group.x, group.y, group.z, _mm_setzero_ps()};
        _MM_TRANSPOSE4_PS(rows[0], rows[1], rows[2], rows[3]);
        // 00c695ad tags the ID, unlike the raw ID returned by supporting_vertex.
        out[i] = rows[id & 3];
        out[i][3] = _mm_castsi128_ps(_mm_cvtsi32_si128(0x3f000000 | id))[0];
    }
}
D1_FAITHFUL(00c69520, hull_vertices);

D1_GAME_ABI const __m128* hull_spheres(void* self, __m128* out) {
    const auto& shape = *static_cast<const ConvexVertices*>(self);
    const auto radius = _mm_set1_ps(shape.radius);
    auto* group = shape.groups;
    auto* dst = out;
    int32_t left = shape.vertex_count;
    while (left > 0) {
        auto a = group->x, b = group->y, c = group->z, d = radius;
        _MM_TRANSPOSE4_PS(a, b, c, d);
        if (left < 4) {
            if (left == 3) dst[2] = c;
            if (left >= 2) dst[1] = b;
            dst[0] = a;
            break;
        }
        dst[0] = a;
        dst[1] = b;
        dst[2] = c;
        dst[3] = d;
        ++group;
        dst += 4;
        left -= 4;
    }
    return out;
}
D1_FAITHFUL(00c69220, hull_spheres);

}  // namespace d1::havok::collision
