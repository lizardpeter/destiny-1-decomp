// Packed sphere fitting and XY tangency. Proposed names and source location.
#include <xmmintrin.h>

#include "d1/image.h"
#include "engine/math/ordered.h"

namespace d1 {
namespace {
using V = __m128;
V table(uint64_t va) { return image_global<V>(va); }
V x(V a) { return _mm_shuffle_ps(a, a, 0); }
V y(V a) { return _mm_shuffle_ps(a, a, 0x55); }
V z(V a) { return _mm_shuffle_ps(a, a, 0xaa); }
V w(V a) { return _mm_shuffle_ps(a, a, 0xff); }
V select(V condition, V a, V b) {
    return _mm_or_ps(_mm_and_ps(condition, a), _mm_andnot_ps(condition, b));
}
V length_squared(V delta) {
    const V p = _mm_mul_ps(delta, delta);
    return _mm_add_ps(z(p), _mm_add_ps(x(p), y(p)));
}
V pad(V sum) {
    return _mm_max_ps(_mm_mul_ps(sum, table(0x01612750)), table(0x01612760));
}

void axis_extremes(V extrema[6], const V* points, int count) {
    const V mask = table(0x01612770), fill = table(0x01612780);
    const V high = _mm_or_ps(_mm_and_ps(mask, table(0x01ac6340)), fill);
    const V low = _mm_or_ps(_mm_and_ps(mask, table(0x01ac6350)), fill);
    extrema[0] = extrema[1] = extrema[2] = high;
    extrema[3] = extrema[4] = extrema[5] = low;
    for (int i = 0; i < count; ++i) {
        const V p = points[i];
        // Retain entire points and the first occurrence of a tied extreme.
        extrema[0] = select(_mm_cmplt_ps(x(p), x(extrema[0])), p, extrema[0]);
        extrema[1] = select(_mm_cmplt_ps(y(p), y(extrema[1])), p, extrema[1]);
        extrema[2] = select(_mm_cmplt_ps(z(p), z(extrema[2])), p, extrema[2]);
        extrema[3] = select(_mm_cmplt_ps(x(extrema[3]), x(p)), p, extrema[3]);
        extrema[4] = select(_mm_cmplt_ps(y(extrema[4]), y(p)), p, extrema[4]);
        extrema[5] = select(_mm_cmplt_ps(z(extrema[5]), z(p)), p, extrema[5]);
    }
}

V initial_sphere(const V* candidates, int count) {
    V best = table(0x01ac6380), a = candidates[0], b = a;
    for (int i = 0; i < count - 1; ++i) {
        for (int j = i + 1; j < count; ++j) {
            const V d2 = length_squared(_mm_sub_ps(candidates[i], candidates[j]));
            if (_mm_cvtss_f32(d2) > _mm_cvtss_f32(best)) {
                best = d2;
                a = candidates[i];
                b = candidates[j];
            }
        }
    }
    const V half = table(0x01ac63c0);
    // Preserve the left NaN payload of VADDPS at 000a6208 (000a6109 for the extrema path).
    const V midpoint = engine::ordered::add(b, _mm_mul_ps(_mm_sub_ps(a, b), half));
    const V span = _mm_sqrt_ps(best);
    const V radius = _mm_add_ps(_mm_mul_ps(half, span), pad(span));
    return select(table(0x01ac62b0), radius, midpoint);
}

}  // namespace

D1_GAME_ABI void fit_bounding_sphere(V* out, const V* points, int count) {
    // B0334: any negative count takes the one-point branch.
    if (count <= 1) {
        *out = count == 0 ? _mm_setzero_ps() : _mm_and_ps(points[0], table(0x01612770));
        return;
    }
    V sphere;
    if (count > 1000) {
        V extrema[6];
        axis_extremes(extrema, points, count);
        sphere = initial_sphere(extrema, 6);
    } else {
        sphere = initial_sphere(points, count);
    }
    *out = sphere;
    for (int i = 0; i < count; ++i) {
        const V p = points[i], delta = _mm_sub_ps(sphere, p);
        const V d2 = length_squared(delta), distance = _mm_sqrt_ps(d2);
        const V radius = w(sphere), outside = _mm_cmplt_ps(_mm_mul_ps(radius, radius), d2);
        const V total = _mm_add_ps(radius, distance);
        const V half = _mm_mul_ps(total, table(0x01ac63c0));
        // The point remains the first operand at 000a62c9.
        const V center = engine::ordered::add(p, _mm_div_ps(_mm_mul_ps(delta, half), distance));
        const V expanded = select(table(0x01ac62b0), _mm_add_ps(half, pad(total)), center);
        sphere = select(outside, expanded, sphere);
        *out = sphere;
    }
}
D1_FAITHFUL(000a5eb0, fit_bounding_sphere);

namespace {
V refined_length(V delta) {
    const V d2 = length_squared(delta);
    const V half = table(0x016127c0), estimate = _mm_rsqrt_ps(d2);
    const V term = _mm_mul_ps(_mm_mul_ps(estimate, estimate), _mm_mul_ps(d2, half));
    const V refined = _mm_add_ps(estimate, _mm_mul_ps(estimate, _mm_sub_ps(half, term)));
    const V inverse = select(_mm_cmpeq_ps(refined, refined), refined, estimate);
    return _mm_andnot_ps(_mm_cmpeq_ps(inverse, table(0x016127d0)), _mm_mul_ps(d2, inverse));
}

D1_GAME_ABI void sphere_tangents_xy(const V* sphere, const V* point, V* left, V* right) {
    const V zero = _mm_setzero_ps(), mask = table(0x016127a0), fill = table(0x01612790);
    const V flat = _mm_or_ps(_mm_shuffle_ps(*point, zero, 4), fill);
    const V center = _mm_or_ps(_mm_and_ps(*sphere, mask), fill);
    const V delta = _mm_sub_ps(flat, _mm_and_ps(center, table(0x016127b0)));
    const V radius = w(*sphere), distance = refined_length(delta);
    const V low = table(0x01ac6380), high = table(0x016127f0);
    const V negative = _mm_sub_ps(zero, distance);
    const V magnitude = _mm_max_ps(negative, _mm_mul_ps(low, negative));
    const V unit = _mm_andnot_ps(_mm_cmple_ps(magnitude, table(0x01ac6320)), _mm_div_ps(delta, distance));
    const auto clamp = [&](V v) { return _mm_min_ps(_mm_max_ps(v, low), high); };
    V cosine, sine;
    if (_mm_movemask_ps(_mm_cmple_ps(magnitude, table(0x016127e0))) == 15) {
        cosine = clamp(high);
        sine = clamp(zero);
    } else {
        const V tangent2 = _mm_sub_ps(_mm_mul_ps(distance, distance), _mm_mul_ps(radius, radius));
        cosine = clamp(_mm_div_ps(radius, distance));
        sine = clamp(_mm_div_ps(_mm_sqrt_ps(_mm_max_ps(tangent2, zero)), distance));
    }

    const V ex = _mm_set_ss(image_global<float>(0x01612880)), ey = table(0x01612800);
    const auto masked_product = [&](V a, V b) { return _mm_and_ps(_mm_mul_ps(a, b), mask); };
    const V column_x = _mm_add_ps(masked_product(cosine, ex), masked_product(sine, ey));
    const V column_y = _mm_add_ps(masked_product(cosine, ey), masked_product(_mm_sub_ps(zero, sine), ex));
    const V radial = masked_product(unit, radius);
    const V zw = _mm_add_ps(_mm_mul_ps(z(radial), table(0x01612810)), _mm_mul_ps(w(radial), fill));
    const V exterior = _mm_cmple_ps(radius, distance);
    const auto rotated = [&](V offset) { return _mm_add_ps(center, _mm_and_ps(offset, mask)); };
    const V xy = _mm_add_ps(_mm_mul_ps(column_x, x(radial)), _mm_mul_ps(column_y, y(radial)));
    *left = select(exterior, rotated(_mm_add_ps(xy, zw)), *point);
    const auto reverse = [&](V v) { return _mm_and_ps(_mm_shuffle_ps(v, v, 0x21), mask); };
    const V yx = _mm_add_ps(_mm_mul_ps(y(radial), reverse(column_x)), _mm_mul_ps(x(radial), reverse(column_y)));
    *right = select(exterior, rotated(_mm_add_ps(zw, yx)), *point);
}
D1_FAITHFUL(000a6310, sphere_tangents_xy);

}  // namespace
}  // namespace d1
