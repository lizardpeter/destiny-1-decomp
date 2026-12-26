// Packed distance and parameters for a pair of XYZ segments. Proposed name and path.
#include <xmmintrin.h>

#include "d1/image.h"

namespace d1 {
namespace {
using V = __m128;
V table(uint64_t va) { return image_global<V>(va); }
bool all(V mask) { return _mm_movemask_ps(mask) == 15; }
V dot(V a, V b) {
    const V p = _mm_mul_ps(a, b);
    const V xy = _mm_add_ps(_mm_shuffle_ps(p, p, 0), _mm_shuffle_ps(p, p, 0x55));
    return _mm_add_ps(_mm_shuffle_ps(p, p, 0xaa), xy);
}
V cross(V a, V b) {
    const V p = _mm_mul_ps(_mm_shuffle_ps(a, a, 0xc9), _mm_shuffle_ps(b, b, 0xd2));
    const V q = _mm_mul_ps(_mm_shuffle_ps(a, a, 0xd2), _mm_shuffle_ps(b, b, 0xc9));
    return _mm_sub_ps(p, q);
}
V clamp(V t) { return _mm_min_ps(_mm_max_ps(t, _mm_setzero_ps()), table(0x01611380)); }
V outside(V t) { return _mm_or_ps(_mm_cmplt_ps(t, _mm_setzero_ps()), _mm_cmplt_ps(table(0x01611380), t)); }
V at(V a, V delta, V t) {
    return _mm_add_ps(_mm_and_ps(_mm_mul_ps(t, delta), table(0x01611390)), a);
}
V distance_squared(V a, V b) {
    const V d = _mm_sub_ps(a, b);
    return dot(d, d);
}

// For parallel segments take the midpoint of the other segment's clamped projection.
V parallel_parameter(V origin_dot, V directions_dot, V square) {
    const V half = table(0x01ac63c0);
    if (!all(_mm_cmplt_ps(table(0x01ac6320), square))) return half;
    const V inverse = _mm_div_ps(table(0x01611380), square);
    const V start = _mm_mul_ps(origin_dot, inverse);
    const V end = _mm_add_ps(start, _mm_mul_ps(directions_dot, inverse));
    return _mm_mul_ps(_mm_add_ps(clamp(start), clamp(end)), half);
}

V point_distance(V p, V origin, V delta) {
    const V square = dot(delta, delta);
    const V estimate = _mm_rsqrt_ps(square), half = table(0x016113a0);
    const V term = _mm_mul_ps(_mm_mul_ps(estimate, estimate), _mm_mul_ps(square, half));
    const V next = _mm_add_ps(estimate, _mm_mul_ps(estimate, _mm_sub_ps(half, term)));
    const V valid = _mm_cmpeq_ps(next, next);
    const V inv = _mm_or_ps(_mm_and_ps(valid, next), _mm_andnot_ps(valid, estimate));
    const V length = _mm_andnot_ps(_mm_cmpeq_ps(inv, table(0x016113b0)), _mm_mul_ps(square, inv));
    if (!all(_mm_cmplt_ps(table(0x01ac6320), length))) return distance_squared(origin, p);
    const V projected = dot(_mm_div_ps(delta, length), _mm_sub_ps(p, origin));
    const V t = clamp(_mm_div_ps(projected, length));
    return distance_squared(at(origin, delta, t), p);
}

D1_GAME_ABI V segment_pair_distance_squared(const V* a, const V* da, const V* b, const V* db, V* ta, V* tb) {
    const V zero = _mm_setzero_ps(), epsilon = table(0x01ac6320);
    const V offset = _mm_sub_ps(*b, *a);
    const V normal = cross(*da, *db);
    const V square = dot(normal, normal);
    const V negative = _mm_sub_ps(zero, square);
    const V magnitude = _mm_max_ps(negative, _mm_mul_ps(negative, table(0x01ac6380)));
    if (all(_mm_cmple_ps(magnitude, epsilon))) {
        const V along = dot(*da, *db);
        *ta = parallel_parameter(dot(offset, *da), along, dot(*da, *da));
        *tb = parallel_parameter(_mm_sub_ps(zero, dot(offset, *db)), along, dot(*db, *db));
    } else {
        const V scale = _mm_div_ps(normal, square);
        *ta = dot(cross(offset, *db), scale);
        *tb = dot(scale, cross(offset, *da));
        const V first = outside(*ta), second = outside(*tb);
        if (all(_mm_or_ps(first, second))) {
            // B0347: only the out-of-range parameters are overwritten. Reprojections
            // below affect the returned distance but do not update the other output.
            V left = table(0x01ac6340), right = left;
            if (all(first)) {
                *ta = clamp(*ta);
                left = point_distance(at(*a, *da, *ta), *b, *db);
            }
            if (all(second)) {
                *tb = clamp(*tb);
                right = point_distance(at(*b, *db, *tb), *a, *da);
            }
            return _mm_min_ps(left, right);
        }
    }
    return distance_squared(at(*b, *db, *tb), at(*a, *da, *ta));
}
D1_FAITHFUL(000988b0, segment_pair_distance_squared);

}  // namespace
}  // namespace d1
