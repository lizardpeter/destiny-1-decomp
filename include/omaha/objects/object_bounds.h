// Object and child bounds assembled by 00334770 and 00334c40. Names and path
// are proposals. The callers (00333d30, 00333890) have room for 128 spheres.
#pragma once

#include <cstddef>
#include "d1/image.h"
#include "engine/math/ordered.h"

namespace d1::omaha {

struct ObjectBounds {
    int32_t count;
    uint8_t unknown_04[12];
    __m128 spheres[128];  // center.xyz, radius
};
static_assert(offsetof(ObjectBounds, spheres) == 0x10 && sizeof(ObjectBounds) == 0x810);

// 00334a40, entries from first up to count, excluding count.
D1_GAME_ABI void bound_object(const ObjectBounds* list, int32_t first, __m128* out);

namespace bounds {
using V = __m128;
using engine::ordered::add;
using engine::ordered::mul;

inline V table(uint64_t va) { return image_global<V>(va); }
template<int order> inline V copy_lane(V v) { return _mm_shuffle_ps(v, v, order * 0x55); }
inline V choose(V mask, V a, V b) { return _mm_or_ps(_mm_and_ps(mask, a), _mm_andnot_ps(mask, b)); }
inline V center(V sphere) { return _mm_or_ps(_mm_and_ps(sphere, table(0x0162af70)), table(0x0162af80)); }

struct Box { V hi, lo; };

// Keep the order of the extrema. On equal values (including signed zero)
// and unordered inputs the later sphere wins.
__attribute__((target("avx"))) inline Box extents(const ObjectBounds* list, int first, int end) {
    V hi = center(table(0x01ac6350)), lo = center(table(0x01ac6340));
    for (int i = first; i < end; ++i) {
        const V s = list->spheres[i], p = center(s);
        const V r = _mm_and_ps(copy_lane<3>(s), table(0x0162af70));
        hi = _mm_max_ps(hi, add(p, r));
        lo = _mm_min_ps(lo, _mm_sub_ps(p, r));
    }
    return {hi, lo};
}

// The original refines the reciprocal square root once. On an unordered
// refinement it takes the estimate, then maps a positive infinity to zero.
__attribute__((target("avx"))) inline V length(V d) {
    const V p = mul(d, d);
    const V d2 = add(copy_lane<2>(p), add(copy_lane<0>(p), copy_lane<1>(p)));
    const V half = table(0x0162af90), estimate = _mm_rsqrt_ps(d2);
    const V correction = _mm_sub_ps(half, mul(mul(estimate, estimate), mul(d2, half)));
    const V step = add(estimate, mul(estimate, correction));
    const V inverse = choose(_mm_cmpeq_ps(step, step), step, estimate);
    return _mm_andnot_ps(_mm_cmpeq_ps(inverse, table(0x0162afa0)), mul(d2, inverse));
}
}  // namespace bounds
}  // namespace d1::omaha
