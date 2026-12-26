// PS4 01.33 hkpConvexVerticesShape +30 and GSK support.
#include "external_libraries/havok/hull_ray.h"

namespace d1::havok::collision {
namespace {
__attribute__((target("avx"))) __m128 distances(__m128 point, const __m128* p) {
    return _mm_or_ps(_mm_or_ps(_mm_dp_ps(point, p[0], 0xf1), _mm_dp_ps(point, p[1], 0xf2)),
                     _mm_or_ps(_mm_dp_ps(point, p[2], 0xf4), _mm_dp_ps(point, p[3], 0xf8)));
}
}  // namespace

__attribute__((target("avx"))) D1_GAME_ABI
uint8_t cast_hull_ray(const ConvexVertices* hull, const HullRay* ray, RayHit* out) {
    const bool planes = hull->plane_count != 0;
    hull_ray::Timer timer(planes);
    if (!planes) return hull_ray::gsk(hull, ray, out);
    const auto count = hull->plane_count;
    const float limit = out->fraction;
    const auto points = hull_ray::segment(*ray, limit);
    hull_ray::Clip clip;
    // 00c69683: visit the final four planes first, even for an exact multiple of four.
    for (int i = -4; i < (count & ~3); i += 4) {
        const auto base = i < 0 ? count - 4 : i;
        const auto* p = hull->planes + base;
        if (!clip.update(distances(points.from, p), distances(points.to, p), hull_ray::plane_ids(base)))
            return 0;
    }
    return clip.finish(hull->planes, limit, out);
}
D1_FAITHFUL(00c69610, cast_hull_ray);

__attribute__((target("avx"))) D1_GAME_ABI
void gsk_ray_support(void*, const GskPoints* shape, const __m128* direction, void*, void*,
                     __m128* out, __m128* zero_a, __m128* zero_b) {
    *zero_a = _mm_setzero_ps();
    *zero_b = _mm_setzero_ps();
    const __m128* p = shape->data;
    __m128 best[4], score[4];
    for (int j = 0; j < 4; ++j) {
        best[j] = p[j];
        score[j] = _mm_dp_ps(*direction, p[j], 0x7f);
    }
    for (int i = 4; i < shape->count; i += 4) {
        for (int j = 0; j < 4; ++j) {
            const auto d = _mm_dp_ps(*direction, p[i + j], 0x7f);
            const auto better = _mm_cmplt_ps(score[j], d);
            best[j] = _mm_blendv_ps(best[j], p[i + j], better);
            score[j] = _mm_blendv_ps(score[j], d, better);
        }
    }
    const int a = score[0][0] < score[1][0] ? 1 : 0;
    const int b = score[2][0] < score[3][0] ? 3 : 2;
    *out = best[score[b][0] < score[a][0] ? a : b];
}
D1_FAITHFUL(011e1a40, gsk_ray_support);
}  // namespace d1::havok::collision
