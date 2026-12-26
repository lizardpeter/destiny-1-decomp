// Packed geometry, interpolation and motion. Names and source path are proposals.
// The coefficient and mask vectors are read from the original image at their instruction addresses.
#include <xmmintrin.h>

#include "d1/image.h"

namespace d1 {
namespace {

using V = __m128;
V data(uint64_t va) { return image_global<V>(va); }
V neg(V a) { return _mm_sub_ps(_mm_setzero_ps(), a); }
V magnitude(V a) { return _mm_max_ps(neg(a), a); }
V select_lanes(V mask, V yes, V no) { return _mm_or_ps(_mm_and_ps(mask, yes), _mm_andnot_ps(mask, no)); }
V clamp_symmetric(V a, V bound) { return _mm_min_ps(_mm_max_ps(a, neg(bound)), bound); }
V xyz_sum(V a) {
    const V xy = _mm_add_ps(_mm_shuffle_ps(a, a, 0), _mm_shuffle_ps(a, a, 0x55));
    return _mm_add_ps(_mm_shuffle_ps(a, a, 0xaa), xy);
}

D1_GAME_ABI V scaled_triangle_xy(const V* a, const V* b, const V* origin) {
    const V u = _mm_sub_ps(*a, *origin);
    const V v = _mm_sub_ps(*b, *origin);
    const V terms = _mm_mul_ps(u, _mm_shuffle_ps(v, v, 0x11));
    const V determinant = _mm_sub_ss(terms, _mm_shuffle_ps(terms, terms, 1));
    return _mm_mul_ps(_mm_shuffle_ps(determinant, determinant, 0), data(0x01ac63c0));
}
D1_FAITHFUL(00092c40, scaled_triangle_xy);

D1_GAME_ABI V packed_approach(const V* goal, const V* dt, const V* acceleration, const V* speed_limit,
                              const V* low, const V* high, V* position, V* velocity) {
    const V delta = _mm_sub_ps(*goal, *position);
    const V twice_accel = _mm_mul_ps(*acceleration, data(0x01ac63d0));
    const V stopping_speed = _mm_sqrt_ps(_mm_mul_ps(twice_accel, magnitude(delta)));
    const V desired = select_lanes(_mm_cmple_ps(_mm_setzero_ps(), delta), stopping_speed, neg(stopping_speed));
    const V requested = _mm_mul_ps(_mm_div_ps(data(0x01611660), *dt), _mm_sub_ps(desired, *velocity));
    const V change = clamp_symmetric(requested, *acceleration);
    const V speed = clamp_symmetric(_mm_add_ps(*velocity, _mm_mul_ps(*dt, change)), *speed_limit);
    const V extra = _mm_mul_ps(*dt, _mm_mul_ps(change, data(0x01ac63c0)));
    const V next = _mm_add_ps(*position, _mm_mul_ps(*dt, _mm_add_ps(speed, extra)));
    const V bounded = _mm_min_ps(_mm_max_ps(next, *low), *high);
    const V crossed = _mm_mul_ps(delta, _mm_sub_ps(*goal, bounded));
    const V done = _mm_and_ps(_mm_cmple_ps(crossed, data(0x01ac6320)),
                              _mm_cmple_ps(magnitude(requested), twice_accel));
    *position = select_lanes(done, *goal, bounded);
    *velocity = _mm_andnot_ps(done, speed);
    // Return the conjunction of all four lane masks, replicated.
    const V pair = _mm_and_ps(done, _mm_shuffle_ps(done, done, 0x4e));
    return _mm_and_ps(pair, _mm_shuffle_ps(pair, pair, 0x11));
}
D1_FAITHFUL(00099a20, packed_approach);

D1_GAME_ABI void packed_limited_spring(const V* goal, const V* stiffness, const V* damping,
                                      const V* dt, V* position, V* velocity) {
    const V delta = _mm_sub_ps(*goal, *position);
    const V distance = _mm_max_ps(magnitude(delta), data(0x01611670));
    const V demand = _mm_sub_ps(_mm_mul_ps(delta, *stiffness), _mm_mul_ps(*velocity, *damping));
    const V scale = data(0x01ac63b0);
    const V cap = _mm_mul_ps(_mm_div_ps(distance, _mm_mul_ps(*dt, *dt)), scale);
    const V force = clamp_symmetric(demand, cap);
    const V correction = _mm_mul_ps(*dt, _mm_mul_ps(*dt, _mm_mul_ps(force, data(0x01ac63c0))));
    *position = _mm_add_ps(_mm_add_ps(*position, _mm_mul_ps(*velocity, *dt)), correction);
    const V speed = _mm_add_ps(_mm_mul_ps(force, *dt), *velocity);
    *velocity = clamp_symmetric(speed, _mm_mul_ps(_mm_div_ps(distance, *dt), scale));
}
D1_FAITHFUL(00099b30, packed_limited_spring);

D1_GAME_ABI V packed_cubic_samples(const V* a, const V* b, const V* c, const V* d,
                                   const V* start, const V* step, const V* x) {
    // Newton interpolation on four equally spaced samples. Keep the separate differences
    // and divisions: computing a single normalized parameter rounds differently.
    const V ab = _mm_sub_ps(*b, *a), bc = _mm_sub_ps(*c, *b), cd = _mm_sub_ps(*d, *c);
    const V second = _mm_sub_ps(bc, ab);
    const V third = _mm_sub_ps(_mm_sub_ps(cd, bc), second);
    const V twice = _mm_mul_ps(*step, data(0x01ac63d0));
    const V thrice = _mm_mul_ps(*step, data(0x01611680));
    const V t2 = _mm_div_ps(_mm_sub_ps(*x, _mm_add_ps(*start, twice)), thrice);
    const V t1 = _mm_div_ps(_mm_sub_ps(*x, _mm_add_ps(*step, *start)), twice);
    const V t0 = _mm_div_ps(_mm_sub_ps(*x, *start), *step);
    const V inner = _mm_add_ps(second, _mm_mul_ps(third, t2));
    return _mm_add_ps(*a, _mm_mul_ps(t0, _mm_add_ps(ab, _mm_mul_ps(t1, inner))));
}
D1_FAITHFUL(00099bd0, packed_cubic_samples);

bool tiny_length_squared(V square) {
    const V zeroed = _mm_andnot_ps(_mm_cmpeq_ps(square, _mm_setzero_ps()), square);
    return _mm_movemask_ps(_mm_cmple_ps(magnitude(zeroed), data(0x01ac6320))) == 15;
}

D1_GAME_ABI V normalize_xyz_to_xy(V* v, const V* fallback) {
    const V square = xyz_sum(_mm_mul_ps(*v, *v));
    if (tiny_length_squared(square)) {
        *v = *fallback;
        return _mm_setzero_ps();
    }
    const V length = _mm_sqrt_ps(square);
    const V unit = _mm_mul_ps(*v, _mm_div_ps(data(0x016116b0), length));
    // The length includes Z even though VSHUFPS keeps only X and Y.
    *v = _mm_shuffle_ps(unit, _mm_setzero_ps(), 4);
    return length;
}
D1_FAITHFUL(00099db0, normalize_xyz_to_xy);

D1_GAME_ABI V normalized_xyz_estimate(const V* v, const V* fallback) {
    const V square = xyz_sum(_mm_mul_ps(*v, *v));
    const V coefficient = data(0x016116c0);
    const V estimate = _mm_rsqrt_ps(square);
    const V term = _mm_mul_ps(_mm_mul_ps(estimate, estimate), _mm_mul_ps(square, coefficient));
    const V refined = _mm_add_ps(estimate, _mm_mul_ps(estimate, _mm_sub_ps(coefficient, term)));
    const V inverse = select_lanes(_mm_cmpeq_ps(refined, refined), refined, estimate);
    const V length = _mm_andnot_ps(_mm_cmpeq_ps(inverse, data(0x016116d0)), _mm_mul_ps(square, inverse));
    const V minus = neg(length);
    const V absolute = _mm_max_ps(minus, _mm_mul_ps(minus, data(0x01ac6380)));
    return select_lanes(_mm_cmple_ps(absolute, data(0x01ac6320)), *fallback, _mm_div_ps(*v, length));
}
D1_FAITHFUL(00099f80, normalized_xyz_estimate);

D1_GAME_ABI V normalize_xyz_masked(V* v, const V* fallback) {
    const V square = xyz_sum(_mm_mul_ps(*v, *v));
    if (tiny_length_squared(square)) {
        *v = *fallback;
        return _mm_setzero_ps();
    }
    const V length = _mm_sqrt_ps(square);
    const V unit = _mm_mul_ps(*v, _mm_div_ps(data(0x016116e0), length));
    *v = _mm_and_ps(unit, data(0x016116f0));
    return length;
}
D1_FAITHFUL(0009a020, normalize_xyz_masked);

D1_GAME_ABI V packed_axis_rotation(const V* v, const V* axis, const V* sine, const V* cosine) {
    const V dot = xyz_sum(_mm_mul_ps(*v, *axis));
    const V p = _mm_mul_ps(_mm_shuffle_ps(*v, *v, 0xc9), _mm_shuffle_ps(*axis, *axis, 0xd2));
    const V q = _mm_mul_ps(_mm_shuffle_ps(*v, *v, 0xd2), _mm_shuffle_ps(*axis, *axis, 0xc9));
    const V mask = data(0x01611740);
    const V cross = _mm_and_ps(_mm_mul_ps(_mm_sub_ps(p, q), *sine), mask);
    const V a = _mm_and_ps(_mm_mul_ps(*axis, _mm_sub_ps(data(0x01611750), *cosine)), mask);
    const V axial = _mm_and_ps(_mm_mul_ps(a, dot), mask);
    const V direct = _mm_and_ps(_mm_mul_ps(*v, *cosine), mask);
    return _mm_sub_ps(_mm_add_ps(direct, axial), cross);
}
D1_FAITHFUL(0009a300, packed_axis_rotation);

D1_GAME_ABI V packed_wrap_once(const V* angle) {
    const V half = data(0x01ac6400), turn = data(0x01ac6410);
    const V upper = select_lanes(_mm_cmple_ps(half, *angle), _mm_sub_ps(*angle, turn), *angle);
    return select_lanes(_mm_cmple_ps(_mm_setzero_ps(), _mm_add_ps(*angle, half)),
                        upper, _mm_add_ps(turn, *angle));
}
D1_FAITHFUL(0009af50, packed_wrap_once);

D1_GAME_ABI V packed_remap(const V* x, const V* lo, const V* hi, const V* start, const V* end) {
    const V span = _mm_sub_ps(*hi, *lo);
    const V minus = neg(span);
    const V absolute = _mm_max_ps(minus, _mm_mul_ps(minus, data(0x01ac6380)));
    // B0306: only a uniformly small span avoids dividing. A single zero lane still divides.
    V t = _mm_setzero_ps();
    if (_mm_movemask_ps(_mm_cmple_ps(absolute, data(0x01ac6320))) != 15)
        t = _mm_div_ps(_mm_sub_ps(*x, *lo), span);
    const V mapped = _mm_add_ps(*start, _mm_mul_ps(t, _mm_sub_ps(*end, *start)));
    return _mm_min_ps(_mm_max_ps(mapped, _mm_min_ps(*start, *end)), _mm_max_ps(*start, *end));
}
D1_FAITHFUL(0009afa0, packed_remap);

}  // namespace
}  // namespace d1
