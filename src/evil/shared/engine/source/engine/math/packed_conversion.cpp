// Conversions between packed vectors and scalar affine data. Proposed names and path.
#include <xmmintrin.h>

#include "d1/image.h"
#include "affine_types.h"

namespace d1 {
namespace {
using V = __m128;
V table(uint64_t va) { return image_global<V>(va); }
template<int order> V permute(V v) { return _mm_shuffle_ps(v, v, order); }
V x(V v) { return permute<0>(v); }
V y(V v) { return permute<0x55>(v); }
V z(V v) { return permute<0xaa>(v); }
V w(V v) { return permute<0xff>(v); }
V xy(V v) { return _mm_shuffle_ps(v, _mm_setzero_ps(), 4); }
V first(V v) { return _mm_move_ss(_mm_setzero_ps(), v); }
V choose(V mask, V a, V b) { return _mm_or_ps(_mm_and_ps(mask, a), _mm_andnot_ps(mask, b)); }
affine::Triple xyz(V v) { return {v[0], v[1], v[2]}; }

D1_GAME_ABI V load_packed_point(const float* data) {
    return _mm_or_ps(_mm_and_ps(_mm_loadu_ps(data), table(0x01610190)), table(0x016101a0));
}
D1_FAITHFUL(00090720, load_packed_point);

V column_length(V column) {
    const V p = _mm_mul_ps(column, column);
    const V squared = _mm_add_ps(z(p), _mm_add_ps(x(p), y(p)));
    const V half = table(0x01610240), estimate = _mm_rsqrt_ps(squared);
    const V term = _mm_mul_ps(_mm_mul_ps(estimate, estimate), _mm_mul_ps(squared, half));
    const V next = _mm_add_ps(estimate, _mm_mul_ps(estimate, _mm_sub_ps(half, term)));
    const V inv = choose(_mm_cmpeq_ps(next, next), next, estimate);
    return _mm_andnot_ps(_mm_cmpeq_ps(inv, table(0x01610250)), _mm_mul_ps(squared, inv));
}

D1_GAME_ABI void unpack_quaternion_transform(const V packed[2], affine::Transform* out) {
    const V q = packed[0], translation = packed[1];
    const V squares = _mm_mul_ps(q, q);
    const V pair = _mm_add_ps(squares, permute<0x4e>(squares));
    const V norm = _mm_add_ps(pair, permute<0x93>(pair));
    const V zero = _mm_setzero_ps(), one = table(0x016101d0);
    const V ratio = _mm_mul_ps(_mm_div_ps(one, norm), table(0x01ac63d0));
    const V scaled = _mm_mul_ps(q, _mm_and_ps(_mm_cmplt_ps(table(0x01ac6320), norm), ratio));
    const V xyz_mask = table(0x016101e0), y_mask = table(0x016101f0), z_mask = table(0x01610200);
    const V tx = _mm_mul_ps(x(q), scaled), tw = _mm_mul_ps(w(q), scaled);
    // First two lanes hold the off-diagonal terms xy +/- wz and xz +/- wy.
    const V x_products = xy(permute<0x09>(tx)), w_products = xy(permute<0x06>(tw));
    const V sum = _mm_add_ps(x_products, w_products), diff = _mm_sub_ps(x_products, w_products);
    const V yz = _mm_mul_ps(_mm_and_ps(permute<0x25>(q), xyz_mask),
                            _mm_and_ps(permute<0x29>(scaled), xyz_mask));
    // Diagonal subtractions are xx+yy, xx+zz, yy+zz, in that order.
    const V diagonal = _mm_add_ps(_mm_and_ps(yz, z_mask),
                                  _mm_add_ps(xy(x(tx)), _mm_and_ps(permute<0x08>(yz), xyz_mask)));
    const V wx = x(tw);
    const V side = _mm_add_ps(y(yz), choose(table(0x01ac6290), _mm_sub_ps(zero, wx), wx));
    const V ax = _mm_or_ps(_mm_and_ps(x(sum), y_mask), _mm_set_ss(1.f));
    const V ay = _mm_or_ps(first(diff), table(0x01610210));
    const V az = _mm_or_ps(first(y(sum)), table(0x01610220));
    const V a = _mm_sub_ps(_mm_add_ps(_mm_and_ps(permute<0x10>(diff), z_mask), ax), first(z(diagonal)));
    const V b = _mm_sub_ps(_mm_add_ps(ay, _mm_and_ps(x(side), z_mask)), _mm_and_ps(diagonal, y_mask));
    const V c = _mm_sub_ps(_mm_add_ps(az, _mm_and_ps(side, y_mask)), _mm_and_ps(x(diagonal), z_mask));

    V left = _mm_mul_ps(w(translation), a);
    V middle = _mm_mul_ps(w(translation), b);
    V right = _mm_mul_ps(w(translation), c);
    const V scale = column_length(left);
    const V delta = _mm_andnot_ps(_mm_cmpeq_ps(scale, one), _mm_add_ps(scale, table(0x01610260)));
    const V magnitude = _mm_max_ps(_mm_sub_ps(zero, delta), delta);
    if (_mm_movemask_ps(_mm_cmple_ps(magnitude, table(0x01610270))) != 15) {
        // B0351: rescaling by zero can produce nonfinite basis components.
        const V factor = _mm_div_ps(one, scale);
        left = _mm_mul_ps(left, factor);
        middle = _mm_mul_ps(middle, factor);
        right = _mm_mul_ps(right, factor);
    }
    out->basis = {xyz(left), xyz(middle), xyz(right)};
    out->translation = xyz(_mm_or_ps(_mm_and_ps(translation, xyz_mask), table(0x01610230)));
    out->scale = _mm_cvtss_f32(scale);
}
D1_FAITHFUL(00090770, unpack_quaternion_transform);

D1_GAME_ABI V* packed_as_point(V* v) {
    *v = _mm_or_ps(_mm_and_ps(*v, table(0x01610280)), table(0x01610290));
    return v;
}
D1_FAITHFUL(000909f0, packed_as_point);

D1_GAME_ABI V* packed_as_direction(V* v) {
    *v = _mm_and_ps(*v, table(0x016102a0));
    return v;
}
D1_FAITHFUL(00090a10, packed_as_direction);

D1_GAME_ABI V load_packed_xy(const float* data) {
    return xy(_mm_loadu_ps(data));
}
D1_FAITHFUL(00090ad0, load_packed_xy);

}  // namespace
}  // namespace d1
