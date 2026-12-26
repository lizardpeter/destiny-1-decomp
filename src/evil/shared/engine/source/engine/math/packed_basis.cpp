// Packed basis construction. Names and source path are provisional.
#include <xmmintrin.h>

#include "d1/image.h"

namespace d1 {
namespace {
using V = __m128;
V table(uint64_t va) { return image_global<V>(va); }
V scalar_axis(uint64_t va) { return _mm_set_ss(image_global<float>(va)); }
V choose(V mask, V a, V b) { return _mm_or_ps(_mm_and_ps(mask, a), _mm_andnot_ps(mask, b)); }
V dot(V a, V b) {
    const V p = _mm_mul_ps(a, b);
    const V xy = _mm_add_ps(_mm_shuffle_ps(p, p, 0), _mm_shuffle_ps(p, p, 0x55));
    return _mm_add_ps(_mm_shuffle_ps(p, p, 0xaa), xy);
}
V magnitude(V a) { return _mm_max_ps(a, _mm_mul_ps(table(0x01ac6380), a)); }
V cross(V a, V b) {
    const V p = _mm_mul_ps(_mm_shuffle_ps(a, a, 0xc9), _mm_shuffle_ps(b, b, 0xd2));
    const V q = _mm_mul_ps(_mm_shuffle_ps(a, a, 0xd2), _mm_shuffle_ps(b, b, 0xc9));
    return _mm_sub_ps(p, q);
}
V normalized_or(const V* v, V fallback) {
    return game_function<D1_GAME_ABI V(const V*, const V*)>(0x00099f80)(v, &fallback);
}

V unit_cross(V a, V b, V half, V sentinel) {
    const V normal = cross(a, b), square = dot(normal, normal);
    const V estimate = _mm_rsqrt_ps(square);
    const V term = _mm_mul_ps(_mm_mul_ps(estimate, estimate), _mm_mul_ps(square, half));
    const V improved = _mm_add_ps(estimate, _mm_mul_ps(estimate, _mm_sub_ps(half, term)));
    const V scale = choose(_mm_cmpeq_ps(improved, improved), improved, estimate);
    return _mm_andnot_ps(_mm_cmpeq_ps(scale, sentinel), _mm_mul_ps(normal, scale));
}

V parallel(V candidate, V axis, V one) {
    const V difference = _mm_sub_ps(one, magnitude(dot(candidate, axis)));
    return _mm_cmple_ps(magnitude(difference), table(0x01ac6320));
}

V near_axis(V remainder) {
    const V neg = _mm_sub_ps(_mm_setzero_ps(), dot(remainder, remainder));
    return _mm_cmple_ps(magnitude(neg), table(0x01ac6330));
}

D1_GAME_ABI void packed_basis_from_forward(const V* forward, const V* up, V* first, V* second, V* third) {
    *first = normalized_or(forward, scalar_axis(0x01611690));
    const V vertical = table(0x016112f0);
    const V candidate = normalized_or(up, vertical);
    const V flat = _mm_and_ps(*first, table(0x01611320));
    const V substitute = choose(near_axis(flat), _mm_set_ss(1.f), vertical);
    const V reference = choose(parallel(candidate, *first, table(0x01611300)), substitute, candidate);
    const V half = table(0x01611310), sentinel = table(0x01611330);
    *second = unit_cross(reference, *first, half, sentinel);
    *third = unit_cross(*first, *second, half, sentinel);
}
D1_FAITHFUL(000983a0, packed_basis_from_forward);

D1_GAME_ABI void packed_basis_from_up(const V* forward, const V* up, V* first, V* second, V* third) {
    const V vertical = table(0x01611340);
    *third = normalized_or(up, vertical);
    const V candidate = normalized_or(forward, scalar_axis(0x01611694));
    const V yz = _mm_move_ss(*third, _mm_setzero_ps());
    const V substitute = choose(near_axis(yz), vertical, _mm_set_ss(1.f));
    const V reference = choose(parallel(candidate, *third, table(0x01611350)), substitute, candidate);
    const V half = table(0x01611360), sentinel = table(0x01611370);
    *second = unit_cross(*third, reference, half, sentinel);
    *first = unit_cross(*second, *third, half, sentinel);
}
D1_FAITHFUL(000985f0, packed_basis_from_up);

D1_GAME_ABI void vertical_lateral_offset(const V* direction, const V* weights, V* out) {
    const V a = _mm_mul_ps(_mm_shuffle_ps(*direction, *direction, 0xc9), scalar_axis(0x016116a0));
    const V b = _mm_mul_ps(_mm_shuffle_ps(*direction, *direction, 0xd2), table(0x01611630));
    const V side = _mm_sub_ps(a, b), factors = *weights;
    const V lateral = normalized_or(&side, _mm_setzero_ps());
    const V x = _mm_shuffle_ps(factors, factors, 0), y = _mm_shuffle_ps(factors, factors, 0x55);
    const V mask = table(0x01611650);
    *out = _mm_add_ps(_mm_and_ps(_mm_mul_ps(x, table(0x01611640)), mask),
                      _mm_and_ps(_mm_mul_ps(y, lateral), mask));
}
D1_FAITHFUL(00099930, vertical_lateral_offset);

}  // namespace
}  // namespace d1
