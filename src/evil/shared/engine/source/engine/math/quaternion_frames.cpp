// Direction rotations, twist extraction and conversion of basis columns to quaternions.
// Names and source location are proposals.
#include <xmmintrin.h>

#include "d1/image.h"

namespace d1 {
namespace {
using V = __m128;
V table(uint64_t va) { return image_global<V>(va); }
template<int order> V permute(V a) { return _mm_shuffle_ps(a, a, order); }
V x(V a) { return permute<0>(a); }
V y(V a) { return permute<0x55>(a); }
V z(V a) { return permute<0xaa>(a); }
V w(V a) { return permute<0xff>(a); }
V with_w(V xyz, V last) { return permute<0x27>(_mm_move_ss(permute<0x24>(xyz), last)); }
V choose(V mask, V a, V b) { return _mm_or_ps(_mm_and_ps(mask, a), _mm_andnot_ps(mask, b)); }
bool all(V mask) { return _mm_movemask_ps(mask) == 15; }
V dot(V a, V b) {
    const V p = _mm_mul_ps(a, b);
    return _mm_add_ps(z(p), _mm_add_ps(x(p), y(p)));
}
V cross(V a, V b) {
    const V p = _mm_mul_ps(permute<0xc9>(a), permute<0xd2>(b));
    const V q = _mm_mul_ps(permute<0xd2>(a), permute<0xc9>(b));
    return _mm_sub_ps(p, q);
}
V normalize(V v, V half, V sentinel) {
    const V square = dot(v, v);
    const V estimate = _mm_rsqrt_ps(square);
    const V term = _mm_mul_ps(_mm_mul_ps(estimate, estimate), _mm_mul_ps(square, half));
    const V next = _mm_add_ps(estimate, _mm_mul_ps(estimate, _mm_sub_ps(half, term)));
    const V scale = choose(_mm_cmpeq_ps(next, next), next, estimate);
    return _mm_andnot_ps(_mm_cmpeq_ps(scale, sentinel), _mm_mul_ps(v, scale));
}

V perpendicular_half_turn(V v, V sign) {
    // B0339: use a perpendicular to the least aligned coordinate axis as-is.
    const V zero = _mm_setzero_ps();
    const V nx = _mm_mul_ps(x(v), sign), ny = _mm_mul_ps(y(v), sign), nz = _mm_mul_ps(z(v), sign);
    const V ax = _mm_max_ps(x(v), nx), ay = _mm_max_ps(y(v), ny), az = _mm_max_ps(z(v), nz);
    V axis;
    if (all(_mm_and_ps(_mm_cmple_ps(ax, az), _mm_cmple_ps(ax, ay)))) {
        const V yz = permute<0xe1>(_mm_move_ss(zero, z(v)));
        axis = choose(table(0x01ac62a0), ny, yz);
    } else if (all(_mm_cmple_ps(ay, az))) {
        const V a = _mm_andnot_ps(table(0x01ac6290), _mm_and_ps(nz, table(0x01ac6280)));
        axis = permute<0xc6>(_mm_move_ss(permute<0xc4>(a), v));
    } else {
        const V xy = choose(table(0x01ac6290), nx, _mm_move_ss(zero, y(v)));
        axis = _mm_andnot_ps(table(0x01ac62a0), xy);
    }
    return with_w(axis, zero);
}

D1_GAME_ABI V quaternion_from_directions(const V* source, const V* target) {
    const V a = *source, b = *target;
    const V zero = _mm_setzero_ps(), low = table(0x01ac6380), high = table(0x016108b0);
    const V cosine = _mm_min_ps(_mm_max_ps(dot(a, b), low), high);
    const V half = table(0x01ac63c0);
    const V c = _mm_sqrt_ps(_mm_mul_ps(half, _mm_add_ps(cosine, high)));
    const V s = _mm_sqrt_ps(_mm_mul_ps(half, _mm_sub_ps(high, cosine)));
    const V sine = _mm_mul_ps(c, _mm_mul_ps(s, table(0x01ac63d0)));
    if (!all(_mm_cmpeq_ps(sine, zero)))
        return with_w(_mm_mul_ps(cross(a, b), _mm_div_ps(s, sine)), c);
    if (all(_mm_cmplt_ps(cosine, zero))) return perpendicular_half_turn(a, low);
    return table(0x016108c0);
}
D1_FAITHFUL(00093630, quaternion_from_directions);

D1_GAME_ABI V quaternion_from_bisector(const V* source, const V* target, const V* reference) {
    const V a = *source, b = *target;
    const V half = table(0x016108d0), sentinel = table(0x016108f0);
    const V cutoff = _mm_add_ps(table(0x01ac6380), table(0x01ac6320));
    if (all(_mm_cmplt_ps(dot(a, b), cutoff))) {
        const V normal = normalize(cross(a, *reference), half, sentinel);
        return normalize(cross(a, normal), half, sentinel);
    }
    const V middle = normalize(_mm_add_ps(a, b), half, sentinel);
    const V mask = table(0x016108e0);
    const auto yzx = [&](V v) { return _mm_and_ps(permute<0x09>(v), mask); };
    const auto zxy = [&](V v) { return _mm_and_ps(permute<0x12>(v), mask); };
    const V axis = _mm_sub_ps(_mm_mul_ps(yzx(a), zxy(middle)), _mm_mul_ps(zxy(a), yzx(middle)));
    return with_w(axis, dot(a, middle));
}
D1_FAITHFUL(00093830, quaternion_from_bisector);

D1_GAME_ABI V quaternion_twist_about_axis(const V* rotation, const V* axis) {
    const V q = *rotation, v = *axis;
    const V scale = _mm_sub_ps(_mm_mul_ps(w(q), w(q)), table(0x01ac63c0));
    const V direct = _mm_add_ps(_mm_mul_ps(v, scale), _mm_mul_ps(q, dot(v, q)));
    const V rotated = _mm_add_ps(_mm_mul_ps(w(q), cross(q, v)), direct);
    const V masked = _mm_and_ps(_mm_add_ps(rotated, rotated), table(0x01610950));
    const V unit = normalize(masked, table(0x01610930), table(0x01610960));
    const V reference = table(0x01610940);
    const V swing = game_function<D1_GAME_ABI V(const V*, const V*, const V*)>(0x00093830)(axis, &unit, &reference);

    const V mask = table(0x01ac62b0);
    const auto negate_w = [&](V p) { return choose(mask, _mm_sub_ps(_mm_setzero_ps(), p), p); };
    const V inverse = negate_w(swing);
    const V diagonal = _mm_mul_ps(q, w(inverse));
    const V first = negate_w(_mm_mul_ps(permute<0x3f>(q), permute<0x24>(inverse)));
    const V second = negate_w(_mm_mul_ps(permute<0x52>(q), permute<0x49>(inverse)));
    const V third = _mm_mul_ps(permute<0x89>(q), permute<0x92>(inverse));
    return _mm_sub_ps(_mm_add_ps(second, _mm_add_ps(diagonal, first)), third);
}
D1_FAITHFUL(00093b20, quaternion_twist_about_axis);

D1_GAME_ABI V quaternion_from_columns(const V columns[3]) {
    const V a = columns[0], b = columns[1], c = columns[2];
    const V trace = _mm_add_ps(_mm_add_ps(x(a), y(b)), z(c));
    const V zero = _mm_setzero_ps();
    V result;
    if (all(_mm_cmplt_ps(zero, trace))) {
        const V one = table(0x01610d30);
        const V scalar = x(_mm_mul_ps(_mm_sqrt_ps(_mm_add_ps(trace, one)), table(0x01ac63c0)));
        const V factor = _mm_mul_ps(_mm_div_ps(one, scalar), table(0x01ac63b0));
        const float qx = _mm_cvtss_f32(_mm_mul_ps(factor, _mm_sub_ps(z(b), y(c))));
        const float qy = _mm_cvtss_f32(_mm_mul_ps(factor, _mm_sub_ps(x(c), z(a))));
        const float qz = _mm_cvtss_f32(_mm_mul_ps(factor, _mm_sub_ps(y(a), x(b))));
        result = _mm_set_ps(_mm_cvtss_f32(scalar), qz, qy, qx);
    } else {
        // Ties retain the first largest diagonal. Advance cyclically from it.
        int i = b[1] > a[0] ? 1 : 0;
        if (c[2] > columns[i][i]) i = 2;
        const int j = (i + 1) % 3, k = (i + 2) % 3;
        const float d = (columns[i][i] - columns[j][j]) - columns[k][k];
        const float root = _mm_cvtss_f32(_mm_sqrt_ss(_mm_set_ss(d + image_global<float>(0x01610d74))));
        alignas(16) float q[4];
        q[i] = root * image_global<float>(0x01610d78);
        const float factor = image_global<float>(0x01610d70) / q[i];
        q[3] = factor * (columns[j][k] - columns[k][j]);
        q[j] = factor * (columns[j][i] + columns[i][j]);
        q[k] = factor * (columns[k][i] + columns[i][k]);
        result = _mm_load_ps(q);
    }
    return all(_mm_cmplt_ps(w(result), zero)) ? _mm_sub_ps(zero, result) : result;
}
D1_FAITHFUL(00095770, quaternion_from_columns);

D1_GAME_ABI V quaternion_from_frame_axes(const V* first, const V* second) {
    const V half = table(0x01610d40), sentinel = table(0x01610d50);
    const V third = normalize(cross(*first, *second), half, sentinel);
    const V middle = normalize(cross(third, *first), half, sentinel);
    const V frame[4] = {*first, middle, third, table(0x01610d60)};
    return game_function<D1_GAME_ABI V(const V*)>(0x00095770)(frame);
}
D1_FAITHFUL(00095990, quaternion_from_frame_axes);

}  // namespace
}  // namespace d1
