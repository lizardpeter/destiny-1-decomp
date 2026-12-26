// Packed segment and line queries. Names and source path are proposals.
#include <xmmintrin.h>

#include "d1/image.h"

namespace d1 {
namespace {

using V = __m128;
V coefficient(uint64_t va) { return image_global<V>(va); }
V splat_x(V v) { return _mm_shuffle_ps(v, v, 0x00); }
V splat_y(V v) { return _mm_shuffle_ps(v, v, 0x55); }
V xy_only(V v) { return _mm_shuffle_ps(v, _mm_setzero_ps(), 0x04); }
V sum3(V p) { return _mm_add_ps(_mm_shuffle_ps(p, p, 0xaa), _mm_add_ps(splat_x(p), splat_y(p))); }
V sum4(V p) {
    const V pair = _mm_add_ps(p, _mm_shuffle_ps(p, p, 0x4e));
    return _mm_add_ps(pair, _mm_shuffle_ps(pair, pair, 0x93));
}
V squared3(V v) { return sum3(_mm_mul_ps(v, v)); }
V clamped(V value, V upper) { return _mm_min_ps(_mm_max_ps(value, _mm_setzero_ps()), upper); }

V refined_rsqrt(V square, V factor) {
    const V estimate = _mm_rsqrt_ps(square);
    const V term = _mm_mul_ps(_mm_mul_ps(estimate, estimate), _mm_mul_ps(square, factor));
    const V improved = _mm_add_ps(estimate, _mm_mul_ps(estimate, _mm_sub_ps(factor, term)));
    const V ordered = _mm_cmpeq_ps(improved, improved);
    return _mm_or_ps(_mm_andnot_ps(ordered, estimate), _mm_and_ps(ordered, improved));
}

V det_xy(V a, V b) {
    const V terms = _mm_mul_ps(a, _mm_shuffle_ps(b, b, 0x11));
    return splat_x(_mm_sub_ss(terms, splat_y(terms)));
}

V parallel_mask(V determinant) {
    const V minus = _mm_sub_ps(_mm_setzero_ps(), determinant);
    const V size = _mm_max_ps(minus, _mm_mul_ps(minus, coefficient(0x01ac6380)));
    return _mm_cmple_ps(size, coefficient(0x01ac6320));
}

// The XY routines measure the direction in XYZ, but discard Z and W from the applied offset.
// Their reciprocal path differs from the XYZ versions below even for an entirely planar query.
V project_xy(V point, V origin, V delta, V& fraction, V factor, V upper, V sentinel) {
    const V inverse = refined_rsqrt(squared3(delta), factor);
    const V invalid = _mm_cmpeq_ps(inverse, sentinel);
    const V length = _mm_andnot_ps(invalid, _mm_div_ps(upper, inverse));
    if (_mm_movemask_ps(_mm_cmplt_ps(coefficient(0x01ac6320), length)) != 15) {
        fraction = _mm_setzero_ps();
        return origin;
    }
    const V unit = _mm_andnot_ps(invalid, _mm_mul_ps(delta, inverse));
    const V projected = sum3(_mm_mul_ps(unit, _mm_sub_ps(point, origin)));
    fraction = clamped(_mm_div_ps(projected, length), upper);
    return _mm_add_ps(origin, xy_only(_mm_mul_ps(delta, clamped(fraction, upper))));
}

D1_GAME_ABI V nearest_segment_xy(const V* point, const V* origin, const V* delta, V* fraction) {
    V t;
    const V nearest = project_xy(*point, *origin, *delta, t, coefficient(0x01610590),
                                 coefficient(0x016105a0), coefficient(0x016105b0));
    *fraction = t;
    return nearest;
}
D1_FAITHFUL(000925d0, nearest_segment_xy);

V line_normal(V direction) {
    const V y = _mm_sub_ps(_mm_setzero_ps(), splat_y(direction));
    const V masked = _mm_and_ps(coefficient(0x01ac6280), y);
    const V mixed = _mm_move_ss(_mm_shuffle_ps(masked, masked, 0xe0), direction);
    return _mm_shuffle_ps(mixed, mixed, 0xe1);
}

D1_GAME_ABI V line_parameters_xy(const V* a, const V* da, const V* b, const V* db, V* ta, V* tb) {
    const V first = *da, second = *db;
    if (_mm_movemask_ps(parallel_mask(det_xy(first, second))) == 15) return _mm_setzero_ps();
    const V offset = _mm_sub_ps(*b, *a);
    const V normal = line_normal(second);
    const V scale = _mm_div_ps(coefficient(0x016105c0), sum3(_mm_mul_ps(first, normal)));
    *ta = _mm_mul_ps(scale, sum3(_mm_mul_ps(offset, normal)));
    *tb = _mm_mul_ps(scale, sum3(_mm_mul_ps(offset, line_normal(first))));
    return _mm_cmpeq_ps(_mm_setzero_ps(), _mm_setzero_ps());
}
D1_FAITHFUL(000926f0, line_parameters_xy);

D1_GAME_ABI V line_distance_xy(const V* point, const V* origin, const V* direction) {
    const V square = squared3(*direction);
    const V inverse = refined_rsqrt(square, coefficient(0x016105d0));
    const V length = _mm_andnot_ps(_mm_cmpeq_ps(inverse, coefficient(0x016105e0)), _mm_mul_ps(square, inverse));
    // B0315: unlike the segment queries the line requires a nonzero direction.
    const V distance = _mm_div_ps(det_xy(_mm_sub_ps(*point, *origin), *direction), length);
    return _mm_max_ps(distance, _mm_mul_ps(distance, coefficient(0x01ac6380)));
}
D1_FAITHFUL(00092810, line_distance_xy);

D1_GAME_ABI V segment_distance_xy(const V* point, const V* origin, const V* delta) {
    V t;
    const V nearest = project_xy(*point, *origin, *delta, t, coefficient(0x016105f0),
                                 coefficient(0x01610600), coefficient(0x01610610));
    return _mm_sqrt_ps(squared3(_mm_sub_ps(nearest, *point)));
}
D1_FAITHFUL(000928b0, segment_distance_xy);

D1_GAME_ABI V segment_distance_squared_xy(const V* point, const V* origin, const V* delta) {
    V t;
    const V nearest = project_xy(*point, *origin, *delta, t, coefficient(0x01610620),
                                 coefficient(0x01610630), coefficient(0x01610640));
    return squared3(_mm_sub_ps(nearest, *point));
}
D1_FAITHFUL(000929d0, segment_distance_squared_xy);

D1_GAME_ABI V segment_radius_mask_xy(const V* origin, const V* delta, const V* point, const V* radii) {
    const V square = squared3(*delta);
    V offset = _mm_sub_ps(*point, *origin);
    if (_mm_movemask_ps(_mm_cmplt_ps(coefficient(0x01ac6320), square)) == 15) {
        const V t = clamped(_mm_div_ps(sum3(_mm_mul_ps(*delta, offset)), square), coefficient(0x01610650));
        offset = _mm_sub_ps(offset, xy_only(_mm_mul_ps(*delta, t)));
    }
    return _mm_cmple_ps(squared3(offset), _mm_mul_ps(*radii, *radii));
}
D1_FAITHFUL(00092b00, segment_radius_mask_xy);

D1_GAME_ABI V endpoint_parameters_xy(const V* a, const V* a_end, const V* b, const V* b_end) {
    const V u = _mm_sub_ps(*a_end, *a), v = _mm_sub_ps(*b_end, *b);
    const V determinant = _mm_sub_ps(_mm_mul_ps(splat_y(v), splat_x(u)), _mm_mul_ps(splat_x(v), splat_y(u)));
    const V offset = _mm_sub_ps(*a, *b);
    const V xs = xy_only(_mm_unpacklo_ps(v, u));
    const V ys = xy_only(_mm_unpacklo_ps(splat_y(v), splat_y(u)));
    const V numerator = _mm_sub_ps(_mm_mul_ps(splat_y(offset), xs), _mm_mul_ps(splat_x(offset), ys));
    const V parameters = _mm_div_ps(numerator, determinant);
    const V mask = parallel_mask(determinant);
    return _mm_or_ps(_mm_andnot_ps(mask, parameters), _mm_and_ps(mask, coefficient(0x016106e0)));
}
D1_FAITHFUL(00092c80, endpoint_parameters_xy);

template<bool four>
V project_segment(V point, V origin, V delta, V& fraction, V factor, V sentinel, V upper, V mask) {
    const V products = _mm_mul_ps(delta, delta);
    const V square = four ? sum4(products) : sum3(products);
    const V inverse = refined_rsqrt(square, factor);
    const V length = _mm_andnot_ps(_mm_cmpeq_ps(inverse, sentinel), _mm_mul_ps(square, inverse));
    if (_mm_movemask_ps(_mm_cmplt_ps(coefficient(0x01ac6320), length)) != 15) {
        fraction = _mm_setzero_ps();
        return origin;
    }
    const V terms = _mm_mul_ps(_mm_div_ps(delta, length), _mm_sub_ps(point, origin));
    fraction = clamped(_mm_div_ps(four ? sum4(terms) : sum3(terms), length), upper);
    const V offset = _mm_mul_ps(delta, fraction);
    return _mm_add_ps(origin, four ? offset : _mm_and_ps(offset, mask));
}

D1_GAME_ABI V segment_distance_xyz(const V* point, const V* origin, const V* delta) {
    V t;
    const V nearest = project_segment<false>(*point, *origin, *delta, t, coefficient(0x01611170),
                                             coefficient(0x01611180), coefficient(0x01611190), coefficient(0x016111a0));
    return _mm_sqrt_ps(squared3(_mm_sub_ps(nearest, *point)));
}
D1_FAITHFUL(00097d10, segment_distance_xyz);

D1_GAME_ABI V segment_distance_squared_xyz(const V* point, const V* origin, const V* delta, V* fraction) {
    V t;
    const V nearest = project_segment<false>(*point, *origin, *delta, t, coefficient(0x016111b0),
                                             coefficient(0x016111c0), coefficient(0x016111d0), coefficient(0x016111e0));
    *fraction = t;
    return squared3(_mm_sub_ps(nearest, *point));
}
D1_FAITHFUL(00097e20, segment_distance_squared_xyz);

D1_GAME_ABI void nearest_segment_xyz(const V* point, const V* origin, const V* delta, V* result, V* fraction) {
    V t;
    *result = project_segment<false>(*point, *origin, *delta, t, coefficient(0x016111f0),
                                     coefficient(0x01611200), coefficient(0x01611210), coefficient(0x01611220));
    *fraction = t;
}
D1_FAITHFUL(00097f30, nearest_segment_xyz);

D1_GAME_ABI V segment_distance_squared_xyzw(const V* point, const V* origin, const V* delta, V* fraction) {
    V t;
    const V nearest = project_segment<true>(*point, *origin, *delta, t, coefficient(0x01611230),
                                            coefficient(0x01611240), coefficient(0x01611250), _mm_setzero_ps());
    if (fraction) *fraction = t;
    const V diff = _mm_sub_ps(nearest, *point);
    return sum4(_mm_mul_ps(diff, diff));
}
D1_FAITHFUL(00098020, segment_distance_squared_xyzw);

}  // namespace
}  // namespace d1
