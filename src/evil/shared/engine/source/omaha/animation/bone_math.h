// Transform composition shared by the chain, remap and world bone providers.
#pragma once
#include "omaha/animation/bone_chain.h"

#include "engine/math/ordered.h"
#include <cstring>

namespace d1::omaha {
namespace {
using engine::ordered::add;
using engine::ordered::mul;

using V = __m128;
struct Pose { V rotation, position_scale; };
static_assert(sizeof(Pose) == sizeof(Transform));
Pose load(const Transform& t) {
    Pose p;
    std::memcpy(&p, &t, sizeof p);
    return p;
}

template<int order> V shuffle(V v) { return _mm_shuffle_ps(v, v, order); }
V select(V mask, V yes, V no) {
    return _mm_or_ps(_mm_and_ps(mask, yes), _mm_andnot_ps(mask, no));
}

template<bool coefficient_first, bool reverse_qw = false, bool reverse_terms = false>
__attribute__((target("avx"))) Pose compose(Pose a, Pose b) {
    const V xyz = image_global<V>(0x0162a8d0), one_w = image_global<V>(0x0162a8e0);
    const V half = image_global<V>(0x01ac63c0), w = image_global<V>(0x01ac62b0);
    const V q = a.rotation, r = b.rotation, qw = shuffle<0xff>(q);
    // Quaternion product. Only the w component of these two terms is negated.
    // 003197a0 reverses all four products in the final adjusted rotation.
    const V t = reverse_terms ? mul(shuffle<0x3f>(r), shuffle<0x24>(q)) : mul(shuffle<0x24>(q), shuffle<0x3f>(r));
    const V u = reverse_terms ? mul(shuffle<0x52>(r), shuffle<0x49>(q)) : mul(shuffle<0x49>(q), shuffle<0x52>(r));
    const V v = reverse_terms ? mul(shuffle<0x89>(r), shuffle<0x92>(q)) : mul(shuffle<0x92>(q), shuffle<0x89>(r));
    // 00319f90 reverses this product for its first composition.
    const V sum = add(reverse_qw ? mul(r, qw) : mul(qw, r), select(w, _mm_sub_ps(_mm_setzero_ps(), t), t));
    const V rotation = _mm_sub_ps(add(select(w, _mm_sub_ps(_mm_setzero_ps(), u), u), sum), v);

    // Rotate b's position by q, scale it, then add a's translation.
    const V p = _mm_and_ps(b.position_scale, xyz), products = mul(q, p);
    const V dot = add(shuffle<0xaa>(products), add(shuffle<0>(products), shuffle<0x55>(products)));
    const V cross = _mm_sub_ps(mul(shuffle<0xc9>(q), shuffle<0xd2>(p)),
                               mul(shuffle<0xd2>(q), shuffle<0xc9>(p)));
    // 0031d7be and 0031d953 reverse the product's operands (observable for two NaNs).
    const V coefficient = _mm_sub_ps(mul(qw, qw), half);
    const V along = coefficient_first ? mul(coefficient, p) : mul(p, coefficient);
    const V turn = add(mul(qw, cross), add(along, mul(q, dot)));
    const V scale = shuffle<0xff>(a.position_scale);
    const V moved = mul(scale, _mm_and_ps(add(turn, turn), xyz));
    const V origin = _mm_or_ps(_mm_and_ps(a.position_scale, xyz), one_w);
    return {rotation, select(w, mul(scale, shuffle<0xff>(b.position_scale)),
                             add(origin, _mm_and_ps(moved, xyz)))};
}

[[maybe_unused]] __attribute__((target("avx"))) Pose inverse(Pose t) {
    const V xyz = image_global<V>(0x0162a710), one = image_global<V>(0x0162a720);
    const V half = image_global<V>(0x01ac63c0), w = image_global<V>(0x01ac62b0);
    const V zero = _mm_setzero_ps(), q = select(w, _mm_sub_ps(zero, t.rotation), t.rotation);
    const V p = _mm_and_ps(t.position_scale, xyz), products = mul(p, q);
    const V dot = add(shuffle<0xaa>(products), add(shuffle<0>(products), shuffle<0x55>(products)));
    const V cross = _mm_sub_ps(mul(shuffle<0xd2>(p), shuffle<0xc9>(q)),
                               mul(shuffle<0xc9>(p), shuffle<0xd2>(q)));
    const V qw = shuffle<0xff>(q);
    const V along = mul(p, _mm_sub_ps(mul(qw, qw), half));
    const V turn = add(mul(qw, cross), add(along, mul(q, dot)));
    const V scale = _mm_div_ps(one, shuffle<0xff>(t.position_scale));
    const V moved = mul(_mm_sub_ps(zero, scale), _mm_and_ps(add(turn, turn), xyz));
    return {q, select(w, scale, _mm_and_ps(moved, xyz))};
}
}  // namespace
}  // namespace d1::omaha
