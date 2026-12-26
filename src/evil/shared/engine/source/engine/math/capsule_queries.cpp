// Endpoints in XYZ, radius in W. Names and path are provisional.
#include <xmmintrin.h>

#include "d1/image.h"

namespace d1 {
namespace {
using V = __m128;
V table(uint64_t va) { return image_global<V>(va); }
V w(V v) { return _mm_shuffle_ps(v, v, 0xff); }
V yzx(V v) { return _mm_shuffle_ps(v, v, 0xc9); }
V zxy(V v) { return _mm_shuffle_ps(v, v, 0xd2); }
V cross(V a, V b) {
    return _mm_sub_ps(_mm_mul_ps(yzx(a), zxy(b)), _mm_mul_ps(zxy(a), yzx(b)));
}
V dot(V a, V b) {
    const V p = _mm_mul_ps(a, b);
    const V xy = _mm_add_ps(_mm_shuffle_ps(p, p, 0), _mm_shuffle_ps(p, p, 0x55));
    return _mm_add_ps(_mm_shuffle_ps(p, p, 0xaa), xy);
}
V square(V a) { return _mm_mul_ps(a, a); }
V length_squared(V a) { return dot(a, a); }
V magnitude(V value) {
    const V negative = _mm_sub_ps(_mm_setzero_ps(), value);
    return _mm_max_ps(negative, _mm_mul_ps(table(0x01ac6380), negative));
}
V clamp_fraction(V value) {
    return _mm_min_ps(_mm_max_ps(value, _mm_setzero_ps()), table(0x01612630));
}
V inverse_square_length(V v) {
    const V norm = length_squared(v);
    if (_mm_movemask_ps(_mm_cmple_ps(magnitude(norm), table(0x01612640))) == 15)
        return _mm_setzero_ps();
    return _mm_div_ps(table(0x01612630), norm);
}

D1_GAME_ABI V capsule_signed_distance(const V capsule[2], const V* point) {
    const V mask = table(0x01612590), fill = table(0x016125a0);
    const V a = _mm_or_ps(_mm_and_ps(mask, capsule[0]), fill);
    const V b = _mm_or_ps(_mm_and_ps(mask, capsule[1]), fill);
    const V direction = _mm_sub_ps(b, a);
    const V distance = game_function<D1_GAME_ABI V(const V*, const V*, const V*)>(0x00097d10)(point, &a, &direction);
    return _mm_sub_ps(distance, w(capsule[0]));
}
D1_FAITHFUL(000a4c80, capsule_signed_distance);

// Solve the quadratic for entry into a sphere over [0,1]. Preserve negated
// ordered comparisons for unordered b and end, as well as the initial c test.
V enters_sphere(V origin_delta, V direction, V radius2) {
    const V zero = _mm_setzero_ps();
    const V a = length_squared(direction);
    const V b = dot(direction, origin_delta);
    const V c = _mm_sub_ps(length_squared(origin_delta), radius2);
    const V discriminant = _mm_sub_ps(square(b), _mm_mul_ps(a, c));
    const V end = _mm_sub_ps(_mm_sub_ps(zero, a), b);
    const V reaches = _mm_cmple_ps(zero, _mm_sub_ps(discriminant, square(end)));
    const V before_end = _mm_or_ps(reaches, _mm_cmpnle_ps(zero, end));
    const V real = _mm_cmple_ps(zero, discriminant);
    const V approaching = _mm_andnot_ps(_mm_cmple_ps(zero, b), _mm_cmple_ps(zero, c));
    return _mm_and_ps(_mm_and_ps(before_end, real), approaching);
}

D1_GAME_ABI V capsule_segment_mask(const V capsule[2], const V* origin, const V* direction) {
    const V zero = _mm_setzero_ps(), mask = table(0x01612610);
    const V a = _mm_or_ps(_mm_and_ps(capsule[0], mask), table(0x01612620));
    const V da = _mm_sub_ps(capsule[1], capsule[0]), b = *origin, db = *direction;
    const V offset = _mm_sub_ps(a, b), radius2 = square(w(capsule[0]));
    const V axis = cross(db, da);
    const V norm = length_squared(axis), epsilon = table(0x01ac6320);
    const V scaled = _mm_andnot_ps(_mm_cmple_ps(magnitude(norm), epsilon), _mm_div_ps(axis, norm));
    const V clean = _mm_andnot_ps(_mm_cmpeq_ps(scaled, zero), scaled);
    const V small = _mm_cmple_ps(_mm_max_ps(_mm_sub_ps(zero, clean), clean), epsilon);
    const auto point = [&](V base, V delta, V t) {
        return _mm_add_ps(base, _mm_and_ps(_mm_mul_ps(delta, t), mask));
    };
    if (_mm_movemask_ps(small) == 15) {
        // B0331: independent start projections can miss antiparallel overlap.
        const V tb = clamp_fraction(_mm_mul_ps(inverse_square_length(db), dot(offset, db)));
        const V projection = _mm_mul_ps(dot(da, offset), table(0x01612660));
        const V ta = clamp_fraction(_mm_mul_ps(projection, inverse_square_length(da)));
        const V half = table(0x01612650);
        const V pa = point(a, da, _mm_mul_ps(_mm_add_ps(ta, ta), half));
        const V pb = point(b, db, _mm_mul_ps(_mm_add_ps(tb, tb), half));
        return _mm_cmple_ps(length_squared(_mm_sub_ps(pa, pb)), radius2);
    }

    const V ta = clamp_fraction(dot(cross(offset, db), scaled));
    const V tb = clamp_fraction(dot(cross(offset, da), scaled));
    const V pa = point(a, da, ta), pb = point(b, db, tb);
    const V close = _mm_cmple_ps(length_squared(_mm_sub_ps(pa, pb)), radius2);
    const V first = enters_sphere(_mm_sub_ps(b, pa), db, radius2);
    const V second = enters_sphere(_mm_sub_ps(a, pb), da, radius2);
    return _mm_or_ps(_mm_or_ps(second, first), close);
}
D1_FAITHFUL(000a4d20, capsule_segment_mask);

D1_GAME_ABI V segment_capsule_mask(const V* origin, const V* direction, const V* start,
                                   const V* axis, const V* radius) {
    const V mask = table(0x01ac62b0), r = _mm_and_ps(mask, *radius);
    const V capsule[2] = {
        _mm_or_ps(_mm_andnot_ps(mask, *start), r),
        _mm_or_ps(_mm_andnot_ps(mask, _mm_add_ps(*start, *axis)), r),
    };
    return game_function<D1_GAME_ABI V(const V*, const V*, const V*)>(0x000a4d20)(capsule, origin, direction);
}
D1_FAITHFUL(000a5410, segment_capsule_mask);

}  // namespace
}  // namespace d1
