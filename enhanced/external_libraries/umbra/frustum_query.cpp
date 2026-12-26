// Umbra's frustum query, eight objects at a time (P0149). The original calls 01220cc0 for each object, with its box put
// together float by float. The results are the original's to the bit: every sum is added up in the same order.
#include "external_libraries/umbra/frustum_query.h"

#include <cstring>

#define UMBRA_AVX2 __attribute__((target("avx2")))
#define UMBRA_INLINE __attribute__((target("avx2"), always_inline)) inline

namespace umbra {
namespace {

constexpr int kWide = 8;

// A plane, with where in a group (Corners, in bytes) the farthest corner's coordinates along it are: the same for every
// box.
struct Side {
    float plane[4];
    uint32_t from[3];
};
// Eight boxes: the minima's x, y, z, then the maxima's.
struct Corners { __m256 v[6]; };

UMBRA_INLINE __m256 two(const float* a, const float* b) {
    return _mm256_insertf128_ps(_mm256_castps128_ps256(_mm_loadu_ps(a)), _mm_loadu_ps(b), 1);
}
UMBRA_INLINE __m256 lt(__m256 a, __m256 b) { return _mm256_cmp_ps(a, b, _CMP_LT_OQ); }

UMBRA_INLINE void load(const ObjectBox* b, Corners& c) {
    // (a box is 6 floats: its first four, and its last four)
    const __m256 a0 = two(b[0].min, b[4].min), a1 = two(b[1].min, b[5].min), a2 = two(b[2].min, b[6].min), a3 = two(b[3].min, b[7].min);
    const __m256 b0 = two(b[0].min + 2, b[4].min + 2), b1 = two(b[1].min + 2, b[5].min + 2);
    const __m256 b2 = two(b[2].min + 2, b[6].min + 2), b3 = two(b[3].min + 2, b[7].min + 2);
    const __m256 xy01 = _mm256_unpacklo_ps(a0, a1), xy23 = _mm256_unpacklo_ps(a2, a3);
    const __m256 zx01 = _mm256_unpackhi_ps(a0, a1), zx23 = _mm256_unpackhi_ps(a2, a3);
    const __m256 yz01 = _mm256_unpackhi_ps(b0, b1), yz23 = _mm256_unpackhi_ps(b2, b3);
    c.v[0] = _mm256_shuffle_ps(xy01, xy23, 0x44), c.v[1] = _mm256_shuffle_ps(xy01, xy23, 0xee);
    c.v[2] = _mm256_shuffle_ps(zx01, zx23, 0x44), c.v[3] = _mm256_shuffle_ps(zx01, zx23, 0xee);
    c.v[4] = _mm256_shuffle_ps(yz01, yz23, 0x44), c.v[5] = _mm256_shuffle_ps(yz01, yz23, 0xee);
}

UMBRA_INLINE __m256 distance_along(const Side& s, const Corners& c) {
    const auto along = [&](int k) __attribute__((target("avx2"), always_inline)) {
        const float* corner = reinterpret_cast<const float*>(reinterpret_cast<const uint8_t*>(&c) + s.from[k]);
        return _mm256_mul_ps(_mm256_broadcast_ss(&s.plane[k]), _mm256_load_ps(corner));
    };
    const __m256 x = along(0), y = along(1), z = along(2);
    return _mm256_add_ps(_mm256_add_ps(x, y), _mm256_add_ps(z, _mm256_broadcast_ss(&s.plane[3])));
}

// Which active boxes 01220cc0 accepts. It keeps the planes' least distance in four lanes: plane i in lane i % 4, but
// the last count % 4 in all. That shows with a NaN, which makes a lane forget the planes before it.
UMBRA_INLINE uint32_t inside(const CullCamera& camera, const Side* sides, int32_t count, const Corners& c, uint32_t active) {
    __m256 out = _mm256_setzero_ps();
    for (int i = 0; i < 3; ++i) {
        out = _mm256_or_ps(out, lt(c.v[3 + i], _mm256_broadcast_ss(&camera.bounds_min[i])));
        out = _mm256_or_ps(out, lt(_mm256_broadcast_ss(&camera.bounds_max[i]), c.v[i]));
    }
    // P0170. A NaN plane can clear earlier plane failures, but never a camera bounds failure.
    active &= ~uint32_t(_mm256_movemask_ps(out));
    if (!active) return 0;
    const __m256 zero = _mm256_setzero_ps();
    __m256 least[4] = {zero, zero, zero, zero}, behind = zero;
    const Side* const end = sides + count;
    for (; end - sides > 3; sides += 4)
        for (int i = 0; i < 4; ++i) least[i] = _mm256_min_ps(least[i], distance_along(sides[i], c));
    if (count > 3)
        behind = _mm256_or_ps(_mm256_or_ps(lt(least[0], zero), lt(least[1], zero)), _mm256_or_ps(lt(least[2], zero), lt(least[3], zero)));
    for (; sides < end; ++sides) {
        const __m256 d = distance_along(*sides, c);
        behind = _mm256_or_ps(_mm256_and_ps(behind, _mm256_cmp_ps(d, d, _CMP_ORD_Q)), lt(d, zero));
    }
    return active & ~uint32_t(_mm256_movemask_ps(behind));
}

// Whether an object is in its range of distances.
UMBRA_INLINE bool in_range(__m128 low, __m128 high, __m128 point, __m128 scale) {
    __m128 d = _mm_sub_ps(_mm_min_ps(high, _mm_max_ps(low, point)), point);
    d = _mm_blend_ps(d, _mm_setzero_ps(), 8);
    d = _mm_mul_ps(d, d);
    d = _mm_hadd_ps(d, d), d = _mm_mul_ss(scale, _mm_hadd_ps(d, d));
    return !_mm_ucomilt_ss(d, _mm_permute_ps(low, 0xff)) && !_mm_ucomile_ss(_mm_permute_ps(high, 0xff), d);
}

// P0155. Transpose four pairs of XYZ + squared limit, one object per lane. Keep the
// original operand order for MIN/MAX and ordered comparisons (including NaNs).
struct RangeColumns { __m256 x, y, z, limit; };
UMBRA_INLINE RangeColumns columns(const __m256 a, const __m256 b, const __m256 c, const __m256 d) {
    const __m256 ab = _mm256_unpacklo_ps(a, b), cd = _mm256_unpacklo_ps(c, d);
    const __m256 ef = _mm256_unpackhi_ps(a, b), gh = _mm256_unpackhi_ps(c, d);
    return {_mm256_shuffle_ps(ab, cd, 0x44), _mm256_shuffle_ps(ab, cd, 0xee),
            _mm256_shuffle_ps(ef, gh, 0x44), _mm256_shuffle_ps(ef, gh, 0xee)};
}

UMBRA_INLINE __m256 squared_gap(__m256 low, __m256 high, __m256 point) {
    const __m256 d = _mm256_sub_ps(_mm256_min_ps(high, _mm256_max_ps(low, point)), point);
    return _mm256_mul_ps(d, d);
}

UMBRA_INLINE uint32_t outside_ranges(const ObjectRange* r, const float* point, float scale_squared, uint32_t live) {
    auto low = columns(two(r[0].min, r[4].min), two(r[1].min, r[5].min),
                             two(r[2].min, r[6].min), two(r[3].min, r[7].min));
    auto high = columns(two(r[0].max, r[4].max), two(r[1].max, r[5].max),
                              two(r[2].max, r[6].max), two(r[3].max, r[7].max));
    // Do not feed a skipped object's signaling NaN into MIN/MAX or the limit comparisons.
    const auto bits = _mm256_setr_epi32(1, 2, 4, 8, 16, 32, 64, 128);
    const auto enabled = _mm256_castsi256_ps(_mm256_cmpeq_epi32(_mm256_and_si256(_mm256_set1_epi32(live), bits), bits));
    low.x = _mm256_and_ps(low.x, enabled);
    low.y = _mm256_and_ps(low.y, enabled);
    low.z = _mm256_and_ps(low.z, enabled);
    low.limit = _mm256_and_ps(low.limit, enabled);
    high.x = _mm256_and_ps(high.x, enabled);
    high.y = _mm256_and_ps(high.y, enabled);
    high.z = _mm256_and_ps(high.z, enabled);
    high.limit = _mm256_and_ps(high.limit, enabled);
    // P0172. Match the zeroed bounds with a zero point in disabled lanes.
    // Otherwise a large point can overflow or produce infinity times zero.
    const __m256 x = squared_gap(low.x, high.x, _mm256_and_ps(_mm256_broadcast_ss(point), enabled));
    const __m256 y = squared_gap(low.y, high.y, _mm256_and_ps(_mm256_broadcast_ss(point + 1), enabled));
    const __m256 z = squared_gap(low.z, high.z, _mm256_and_ps(_mm256_broadcast_ss(point + 2), enabled));
    const __m256 d = _mm256_mul_ps(_mm256_set1_ps(scale_squared), _mm256_add_ps(_mm256_add_ps(x, y), z));
    return _mm256_movemask_ps(_mm256_or_ps(lt(d, low.limit), _mm256_cmp_ps(high.limit, d, _CMP_LE_OQ)));
}

UMBRA_AVX2 void test_objects_wide(const ObjectTests& t, ObjectList* visible) {
    const CullCamera& camera = *t.camera;
    const int32_t planes = camera.plane_count;
    if (planes < 0 || planes > kMostPlanes) return test_objects(t, visible);  // (no camera has that)
    // (w is 1 in every box)
    if (planes && (1.0f < camera.bounds_min[3] || camera.bounds_max[3] < 1.0f)) return;
    Side sides[kMostPlanes];
    for (int32_t i = 0; i < planes; ++i) {
        const int32_t at = camera.order[i];
        std::memcpy(sides[i].plane, camera.test_planes[at], sizeof sides[i].plane);
        for (int k = 0; k < 3; ++k) sides[i].from[k] = uint32_t(sizeof(__m256)) * uint32_t(camera.farther[at][k] ? 3 + k : k);
    }
    const __m128 point = _mm_setr_ps(t.point[0], t.point[1], t.point[2], 1.0f), scale = _mm_set_ss(t.scale * t.scale);
    if (!t.ranges && !in_range(_mm_setzero_ps(), _mm_setr_ps(0, 0, 0, t.far_squared), point, scale)) return;

    int32_t found = visible->count;
    const int32_t capacity = visible->capacity;
    int32_t* const objects = visible->objects;
    for (int32_t first = 0; first < t.count; first += kWide) {
        const int32_t left = t.count - first;
        uint32_t in = ~(t.skip[first >> 5] >> (first & 31)) & 0xff;
        const ObjectBox* boxes = t.boxes + first;
        ObjectBox last[kWide];
        if (left < kWide) {
            in &= (1u << left) - 1;
            std::memset(last, 0, sizeof last);
            std::memcpy(last, boxes, size_t(left) * sizeof *boxes);
            boxes = last;
        }
        if (!in) continue;
        if (planes) {
            Corners c;
            load(boxes, c);
            in = inside(camera, sides, planes, c, in);
        }
        if (t.ranges) {
            if (left >= kWide && __builtin_popcount(in) >= 3) {
                in &= ~outside_ranges(t.ranges + first, t.point, _mm_cvtss_f32(scale), in);
            } else {
                // Avoid loading unneeded lines in sparse groups and never read past the tail.
                for (; in; in &= in - 1) {
                    const int32_t i = first + __builtin_ctz(in);
                    if (!in_range(_mm_loadu_ps(t.ranges[i].min), _mm_loadu_ps(t.ranges[i].max), point, scale)) continue;
                    if (found < capacity) objects[found] = i;
                    ++found;
                }
                continue;
            }
        }
        for (; in; in &= in - 1) {
            const int32_t i = first + __builtin_ctz(in);
            if (found < capacity) objects[found] = i;
            ++found;
        }
    }
    visible->count = found;
}

}  // namespace

D1_GAME_ABI uint32_t query_frustum_enhanced(float distance, const Query* query, uint32_t flags, const void* visibility, const void* camera,
                                            const DistanceParameters* parameters, int32_t part, int32_t parts) {
    return query_frustum_with(distance, query, flags, visibility, camera, parameters, part, parts, test_objects_wide);
}
D1_ENHANCED(00f52c30, query_frustum_enhanced);

}  // namespace umbra
