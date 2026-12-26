// Vector frames and matrix conversions. Names and source path are proposals.
#include <emmintrin.h>

#include "affine_types.h"
#include "d1/image.h"

namespace d1 {
namespace {
using V = __m128;
using affine::Triple;
using affine::Transform;

V constant(uint64_t va) { return image_global<V>(va); }
V choose(V mask, V yes, V no) { return _mm_or_ps(_mm_and_ps(mask, yes), _mm_andnot_ps(mask, no)); }
V total3(V p) {
    const V pair = _mm_add_ps(_mm_shuffle_ps(p, p, 0), _mm_shuffle_ps(p, p, 0x55));
    return _mm_add_ps(_mm_shuffle_ps(p, p, 0xaa), pair);
}
V total4(V p) {
    const V pair = _mm_add_ps(p, _mm_shuffle_ps(p, p, 0x4e));
    return _mm_add_ps(pair, _mm_shuffle_ps(pair, pair, 0x93));
}
V unit_factor(V squared, V half) {
    const V estimate = _mm_rsqrt_ps(squared);
    const V term = _mm_mul_ps(_mm_mul_ps(estimate, estimate), _mm_mul_ps(squared, half));
    const V refined = _mm_add_ps(estimate, _mm_mul_ps(estimate, _mm_sub_ps(half, term)));
    return choose(_mm_cmpeq_ps(refined, refined), refined, estimate);
}
V unit3(V v, V correction, V sentinel) {
    const V inv = unit_factor(total3(_mm_mul_ps(v, v)), correction);
    return _mm_andnot_ps(_mm_cmpeq_ps(inv, sentinel), _mm_mul_ps(v, inv));
}
V yzxw(V v) { return _mm_shuffle_ps(v, v, 0xc9); }
V zxyw(V v) { return _mm_shuffle_ps(v, v, 0xd2); }
V packed(Triple v, float w = 0.0f) { return _mm_setr_ps(v.x, v.y, v.z, w); }
Triple xyz(V column) {
    float v[4];
    _mm_storeu_ps(v, column);
    return {v[0], v[1], v[2]};
}

D1_GAME_ABI void expand_affine_columns(const Transform* m, V out[4]) {
    const V x = packed(m->basis.first), y = packed(m->basis.second), z = packed(m->basis.third);
    const V t = packed(m->translation, image_global<float>(0x016100b4));
    const V scale = _mm_set1_ps(m->scale);
    // Retain zero products and the two pairwise sums for signed zeros and non-finite components.
    const V zero = _mm_setzero_ps();
    const V x0 = _mm_mul_ps(x, zero), y0 = _mm_mul_ps(zero, y);
    const V z0 = _mm_mul_ps(zero, z), t0 = _mm_mul_ps(zero, t);
    out[0] = _mm_add_ps(_mm_add_ps(_mm_mul_ps(scale, x), y0), _mm_add_ps(z0, t0));
    out[1] = _mm_add_ps(_mm_add_ps(x0, _mm_mul_ps(scale, y)), _mm_add_ps(z0, t0));
    out[2] = _mm_add_ps(_mm_add_ps(x0, y0), _mm_add_ps(_mm_mul_ps(scale, z), t0));
    out[3] = _mm_add_ps(_mm_add_ps(x0, y0), _mm_add_ps(z0, t));
}
D1_FAITHFUL(000903f0, expand_affine_columns);

struct ScaleTerms {
    V correction, sentinel, bias, unit, tolerance;
};
static_assert(sizeof(ScaleTerms) == 80 && offsetof(ScaleTerms, sentinel) == 16 &&
              offsetof(ScaleTerms, bias) == 32 && offsetof(ScaleTerms, unit) == 48 &&
              offsetof(ScaleTerms, tolerance) == 64);

template<bool factor_first>
void reduce_columns(const V in[4], Transform* out, const ScaleTerms& terms) {
    V x = in[0], y = in[1], z = in[2];
    const V square = total3(_mm_mul_ps(x, x));
    const V inv = unit_factor(square, terms.correction);
    const V scale = _mm_andnot_ps(_mm_cmpeq_ps(inv, terms.sentinel), _mm_mul_ps(square, inv));
    const V delta = _mm_andnot_ps(_mm_cmpeq_ps(scale, terms.unit), _mm_add_ps(scale, terms.bias));
    const V size = _mm_max_ps(_mm_sub_ps(_mm_setzero_ps(), delta), delta);
    if (_mm_movemask_ps(_mm_cmple_ps(size, terms.tolerance)) != 15) {
        // B0321: this branch divides by scale even if the first column has zero length.
        const V factor = _mm_div_ps(terms.unit, scale);
        x = factor_first ? _mm_mul_ps(factor, x) : _mm_mul_ps(x, factor);
        y = _mm_mul_ps(factor, y);
        z = _mm_mul_ps(factor, z);
    }
    out->basis = {xyz(x), xyz(y), xyz(z)};
    out->translation = xyz(in[3]);
    out->scale = _mm_cvtss_f32(scale);
}

D1_GAME_ABI void reduce_affine_columns(const V in[4], Transform* out) {
    reduce_columns<false>(in, out, image_global<ScaleTerms>(0x016100c0));
}
D1_FAITHFUL(000904e0, reduce_affine_columns);

D1_GAME_ABI void reduce_affine_columns_alt(const V in[4], Transform* out) {
    reduce_columns<true>(in, out, image_global<ScaleTerms>(0x01610110));
}
D1_FAITHFUL(000905e0, reduce_affine_columns_alt);

D1_GAME_ABI V bisector_quaternion(const V* from, const V* to) {
    const V half = unit3(_mm_add_ps(*from, *to), constant(0x01610910), constant(0x01610920));
    const V mask = constant(0x01610900);
    const auto yzx = [mask](V v) { return _mm_and_ps(_mm_shuffle_ps(v, v, 9), mask); };
    const auto zxy = [mask](V v) { return _mm_and_ps(_mm_shuffle_ps(v, v, 0x12), mask); };
    const V cross = _mm_sub_ps(_mm_mul_ps(yzx(*from), zxy(half)), _mm_mul_ps(zxy(*from), yzx(half)));
    const V dot = total3(_mm_mul_ps(*from, half));
    const V mixed = _mm_move_ss(_mm_shuffle_ps(cross, cross, 0x24), dot);
    return _mm_shuffle_ps(mixed, mixed, 0x27);
}
D1_FAITHFUL(00093a50, bisector_quaternion);

D1_GAME_ABI V paired_frame_dots(const V* v, const V* a, const V* b) {
    const V zero = _mm_setzero_ps(), mask = constant(0x01ac6290);
    const V axis = choose(mask, _mm_sub_ps(zero, *a), *b);
    const V minus_y = _mm_sub_ss(zero, _mm_shuffle_ps(axis, axis, 1));
    const V other = _mm_shuffle_ps(_mm_movelh_ps(minus_y, axis), axis, 0xe8);
    const V dots = choose(mask, total4(_mm_mul_ps(other, *v)), total4(_mm_mul_ps(axis, *v)));
    return _mm_shuffle_ps(dots, zero, 4);
}
D1_FAITHFUL(00094460, paired_frame_dots);

// The two entry points have different argument passing and different layouts for the
// first few constants, but use the same range reduction and odd degree-seven polynomial.
struct DirectionTerms {
    V sign, scale, offset, int_limit, center, abs_mask, period, fourth, second, bias, sixth, output_mask, output_or;
};

static_assert(sizeof(DirectionTerms) == 0xd0 && offsetof(DirectionTerms, scale) == 0x10 &&
              offsetof(DirectionTerms, offset) == 0x20 && offsetof(DirectionTerms, int_limit) == 0x30 &&
              offsetof(DirectionTerms, center) == 0x40 && offsetof(DirectionTerms, abs_mask) == 0x50 &&
              offsetof(DirectionTerms, period) == 0x60 && offsetof(DirectionTerms, fourth) == 0x70 &&
              offsetof(DirectionTerms, second) == 0x80 && offsetof(DirectionTerms, bias) == 0x90 &&
              offsetof(DirectionTerms, sixth) == 0xa0 && offsetof(DirectionTerms, output_mask) == 0xb0 &&
              offsetof(DirectionTerms, output_or) == 0xc0);

V evaluate_direction(float x, float y, const DirectionTerms& t) {
    const float other_y = _mm_cvtss_f32(_mm_xor_ps(_mm_set_ss(y), t.sign));
    const V angles = _mm_setr_ps(x, x, other_y, y);
    const V u = _mm_add_ps(_mm_mul_ps(angles, t.scale), t.offset);
    const __m128i small = _mm_cmpgt_epi32(_mm_castps_si128(t.int_limit), _mm_castps_si128(_mm_and_ps(u, t.abs_mask)));
    const V rounded = _mm_cvtepi32_ps(_mm_cvtps_epi32(u));
    const V r = _mm_sub_ps(u, choose(_mm_castsi128_ps(small), rounded, u));
    const V dist = _mm_max_ps(_mm_sub_ps(_mm_setzero_ps(), r), r);
    const V z = _mm_sub_ps(t.center, _mm_mul_ps(dist, t.period));
    const V square = _mm_mul_ps(z, z), fourth = _mm_mul_ps(square, square);
    V p = _mm_add_ps(_mm_mul_ps(square, t.second), t.bias);
    p = _mm_add_ps(p, _mm_mul_ps(fourth, t.fourth));
    p = _mm_add_ps(p, _mm_mul_ps(_mm_mul_ps(square, fourth), t.sixth));
    const V q = _mm_mul_ps(z, p);
    const V a = _mm_and_ps(_mm_shuffle_ps(q, q, 0x2f), t.output_mask);
    const V swapped = _mm_shuffle_ps(q, q, 1);
    const V b = _mm_or_ps(_mm_shuffle_ps(swapped, _mm_setzero_ps(), 4), t.output_or);
    return _mm_mul_ps(a, b);
}

D1_GAME_ABI V direction_from_pair(const float xy[2]) {
    return evaluate_direction(xy[0], xy[1],
        {constant(0x01610fd0), constant(0x01610fe0), constant(0x01611010), constant(0x01610ff0),
         constant(0x01611000), constant(0x01611020), constant(0x01611030), constant(0x01611040),
         constant(0x01611050), constant(0x01611060), constant(0x01611070), constant(0x01611080),
         constant(0x01611090)});
}
D1_FAITHFUL(00097b50, direction_from_pair);

D1_GAME_ABI V direction_from_angles(float x, float y) {
    return evaluate_direction(x, y, image_global<DirectionTerms>(0x016110a0));
}
D1_FAITHFUL(00097c30, direction_from_angles);

V lateral(V direction, V mask) {
    const V zero = _mm_setzero_ps();
    const V minus_y = _mm_sub_ss(zero, _mm_shuffle_ps(direction, direction, 1));
    const V side = _mm_and_ps(_mm_shuffle_ps(_mm_movelh_ps(minus_y, direction), direction, 0xf8), mask);
    const V minus = _mm_sub_ps(zero, total3(_mm_mul_ps(side, side)));
    const V size = _mm_max_ps(minus, _mm_mul_ps(minus, constant(0x01ac6380)));
    return choose(_mm_cmple_ps(size, constant(0x01ac6330)), _mm_set_ss(1.0f), side);
}

V normal(V direction, V side, V correction, V sentinel) {
    const V cross = _mm_sub_ps(_mm_mul_ps(yzxw(direction), zxyw(side)),
                               _mm_mul_ps(zxyw(direction), yzxw(side)));
    return unit3(cross, correction, sentinel);
}

D1_GAME_ABI V normal_from_direction(const V* direction) {
    const V side = lateral(*direction, constant(0x016112a0));
    return normal(*direction, side, constant(0x01611290), constant(0x016112b0));
}
D1_FAITHFUL(00098130, normal_from_direction);

D1_GAME_ABI void frame_from_direction(const V* direction, V* up, V* side) {
    const V correction = constant(0x016112c0), sentinel = constant(0x016112d0);
    *side = lateral(*direction, constant(0x016112e0));
    *up = normal(*direction, *side, correction, sentinel);
    *side = unit3(*side, correction, sentinel);
}
D1_FAITHFUL(00098230, frame_from_direction);

D1_GAME_ABI void signed_cross_length(const V* a, const V* b, V* out) {
    const V horizontal = _mm_and_ps(*b, constant(0x016115f0));
    const V base = _mm_move_ss(*out, _mm_movehl_ps(*b, *b));
    const V cross = _mm_sub_ps(_mm_mul_ps(zxyw(*a), yzxw(horizontal)),
                               _mm_mul_ps(yzxw(*a), zxyw(horizontal)));
    const V square = total3(_mm_mul_ps(cross, cross));
    const V inv = unit_factor(square, constant(0x01611600));
    const V length = _mm_andnot_ps(_mm_cmpeq_ps(inv, constant(0x01611620)), _mm_mul_ps(square, inv));
    const V negative = _mm_cmplt_ps(_mm_shuffle_ps(cross, cross, 0xaa), _mm_setzero_ps());
    const V sign = choose(negative, constant(0x01ac6380), constant(0x01611610));
    *out = choose(constant(0x01ac6290), _mm_mul_ps(sign, length), base);
}
D1_FAITHFUL(00099840, signed_cross_length);

}  // namespace
}  // namespace d1
