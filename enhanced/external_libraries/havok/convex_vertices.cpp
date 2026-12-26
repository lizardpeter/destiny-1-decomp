// P0167. Compare the projections of two groups of four vertices per iteration.
#include "external_libraries/havok/convex_vertices.h"

namespace d1::havok::collision {
namespace {
using namespace support;
#define HULL_AVX2 __attribute__((target("avx2")))
HULL_AVX2 inline __m256 pair(V a, V b) {
    return _mm256_insertf128_ps(_mm256_castps128_ps256(a), b, 1);
}

struct Best {
    V dots, ids;
};
HULL_AVX2 inline Best scan(const VertexGroup* groups, int32_t count, V d, Best best) {
    const __m256 dx = _mm256_set1_ps(d[0]), dy = _mm256_set1_ps(d[1]), dz = _mm256_set1_ps(d[2]);
    // Seed both streams with group 0. A NaN there blocks all replacements for that lane.
    __m256 scores = pair(best.dots, best.dots), ids = pair(best.ids, best.ids);

    // Revisit the seed for an even group count. The equal score cannot displace it.
    const int32_t start = count & 1;
    __m256i index = _mm256_add_epi32(_mm256_setr_epi32(0, 1, 2, 3, 4, 5, 6, 7), _mm256_set1_epi32(4 * start));
    for (int32_t i = start; i < count; i += 2) {
        const auto& a = groups[i];
        const auto& b = groups[i + 1];
        const auto vx = pair(a.x, b.x), vy = pair(a.y, b.y), vz = pair(a.z, b.z);
        const auto xy = _mm256_add_ps(_mm256_mul_ps(dx, vx), _mm256_mul_ps(dy, vy));
        const auto dots = _mm256_add_ps(xy, _mm256_mul_ps(dz, vz));
        const auto better = _mm256_cmp_ps(scores, dots, _CMP_LT_OQ);
        // MAXPS selects its second operand on unordered or equal input, like the strict comparison.
        scores = _mm256_max_ps(dots, scores);
        ids = _mm256_blendv_ps(ids, _mm256_castsi256_ps(index), better);
        index = _mm256_add_epi32(index, _mm256_set1_epi32(8));
    }
    const Best a{_mm256_castps256_ps128(scores), _mm256_castps256_ps128(ids)};
    const Best b{_mm256_extractf128_ps(scores, 1), _mm256_extractf128_ps(ids, 1)};
    // A tie goes to the first vertex visited in this lane, even when the second stream found it.
    const auto earlier = _mm_castsi128_ps(_mm_cmpgt_epi32(_mm_castps_si128(a.ids), _mm_castps_si128(b.ids)));
    const V mask = _mm_or_ps(_mm_cmplt_ps(a.dots, b.dots), _mm_and_ps(_mm_cmpeq_ps(a.dots, b.dots), earlier));
    return {_mm_blendv_ps(a.dots, b.dots, mask), _mm_blendv_ps(a.ids, b.ids, mask)};
}
}  // namespace

HULL_AVX2 D1_GAME_ABI void supporting_vertex_paired(
        const ConvexVertices* shape, const __m128* direction, __m128* out) {
    using namespace support;
    const auto* groups = shape->groups;
    const auto& first = groups[0];
    const auto d = *direction;
    const int32_t n = shape->count;
    // Very short hulls avoid a second load of the winning coordinates.
    // Large counts need the coordinates too: IDs wrap and scan uses a signed comparison.
    if (n <= 9 || n > 0x20000000) {
        Four best{project(d, first), first.x, first.y, first.z, _mm_castsi128_ps(_mm_setr_epi32(0, 1, 2, 3))};
        auto index = _mm_setr_epi32(0, 1, 2, 3);
        for (int32_t i = 1; i < n; ++i) {
            const auto& g = groups[i];
            const auto dots = project(d, g);
            const auto better = _mm_cmplt_ps(best.dots, dots);
            index = _mm_add_epi32(index, _mm_set1_epi32(4));
            best.x = _mm_blendv_ps(best.x, g.x, better);
            best.y = _mm_blendv_ps(best.y, g.y, better);
            best.z = _mm_blendv_ps(best.z, g.z, better);
            best.ids = _mm_blendv_ps(best.ids, _mm_castsi128_ps(index), better);
            best.dots = _mm_max_ps(dots, best.dots);
        }
        V a = best.x, b = best.y, c = best.z, e = best.ids;
        _MM_TRANSPOSE4_PS(a, b, c, e);
        const auto adjacent = shuffle<0xb1>(best.dots);
        const auto chosen = _mm_cmplt_ps(best.dots, adjacent);
        const auto scores = _mm_max_ps(adjacent, best.dots);
        const auto left = _mm_blendv_ps(a, b, shuffle<0>(chosen));
        const auto right = _mm_blendv_ps(c, e, shuffle<0xaa>(chosen));
        *out = _mm_blendv_ps(left, right, _mm_cmplt_ps(shuffle<0>(scores), shuffle<0xaa>(scores)));
        return;
    }
    Best best{project(d, first), _mm_castsi128_ps(_mm_setr_epi32(0, 1, 2, 3))};
    // P0181. Short hulls save three coordinate blends per group and avoid the
    // two-stream merge. Both scans read back just the winning vertex.
    if (n <= 12) {
        auto index = _mm_castps_si128(best.ids);
        #pragma GCC unroll 2
        for (int32_t i = 1; i < n; ++i) {
            const auto dots = project(d, groups[i]);
            const auto better = _mm_cmplt_ps(best.dots, dots);
            index = _mm_add_epi32(index, _mm_set1_epi32(4));
            best.ids = _mm_blendv_ps(best.ids, _mm_castsi128_ps(index), better);
            best.dots = _mm_max_ps(dots, best.dots);
        }
    } else {
        best = scan(groups, n, d, best);
    }
    const auto other = shuffle<0xb1>(best.dots);
    const auto diff = _mm_cmplt_ps(best.dots, other);
    const auto which = _mm_blendv_ps(best.ids, shuffle<0xb1>(best.ids), diff);
    const auto winner = _mm_max_ps(other, best.dots);
    const auto selected = _mm_blendv_ps(which, shuffle<0xaa>(which), _mm_cmplt_ps(winner, shuffle<0xaa>(winner)));
    const uint32_t id = _mm_cvtsi128_si32(_mm_castps_si128(selected));
    const auto& block = groups[id >> 2];
    const auto lane = id & 3;
    *out = _mm_setr_ps(block.x[lane], block.y[lane], block.z[lane], selected[0]);
}
D1_ENHANCED(00c693e0, supporting_vertex_paired);

}  // namespace d1::havok::collision
