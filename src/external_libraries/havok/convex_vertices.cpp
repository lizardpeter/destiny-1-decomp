// 00c693e0, hkpConvexVerticesShape slot +0x48. Return xyz and the unmodified integer ID bits in w.
#include "external_libraries/havok/convex_vertices.h"

namespace d1::havok::collision {

__attribute__((target("avx"))) D1_GAME_ABI void supporting_vertex(
        const ConvexVertices* shape, const __m128* direction, __m128* out) {
    using namespace support;
    // The original reads the first group unconditionally. The count is in groups of four.
    const auto& first = shape->groups[0];
    __m128i ids = image_global<__m128i>(0x0160adc0);
    Four best{project(*direction, first), first.x, first.y, first.z, _mm_castsi128_ps(ids)};
    for (int32_t i = 1; i < shape->count; ++i) {
        const auto& g = shape->groups[i];
        const V dots = project(*direction, g);
        ids = _mm_add_epi32(ids, image_global<__m128i>(0x0169fcf0));
        best.update(_mm_cmplt_ps(best.dots, dots), {dots, g.x, g.y, g.z, _mm_castsi128_ps(ids)});
    }
    *out = best.winner();
}
D1_FAITHFUL(00c693e0, supporting_vertex);

}  // namespace d1::havok::collision
