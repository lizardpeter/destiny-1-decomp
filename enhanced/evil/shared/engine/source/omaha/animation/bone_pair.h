// Transform composition shared by the chain, remap and world bone providers.
#pragma once
#include "omaha/animation/bone_chain.h"

#include "engine/math/ordered.h"
#include <cstring>

namespace d1::omaha {
namespace {
using engine::ordered::add;
using engine::ordered::mul;

#define CHAIN_AVX2 __attribute__((target("avx2")))
using V = __m256;
struct Pair { V q, p; };

CHAIN_AVX2 V together(const float* lo, const float* hi) {
    return _mm256_insertf128_ps(_mm256_castps128_ps256(_mm_load_ps(lo)), _mm_load_ps(hi), 1);
}
CHAIN_AVX2 Pair load(const Transform& a, const Transform& b) {
    return {together(a.rotation, b.rotation), together(a.position, b.position)};
}
[[maybe_unused]] CHAIN_AVX2 void store(Transform* out, Pair v) {
    const V lo = _mm256_permute2f128_ps(v.q, v.p, 0x20);
    const V hi = _mm256_permute2f128_ps(v.q, v.p, 0x31);
    std::memcpy(out, &lo, sizeof lo);
    std::memcpy(out + 1, &hi, sizeof hi);
}
template<int order> CHAIN_AVX2 V shuffle(V v) { return _mm256_permute_ps(v, order); }
CHAIN_AVX2 V signed_term(V v) {
    return _mm256_blend_ps(v, _mm256_sub_ps(_mm256_setzero_ps(), v), 0x88);
}

template<bool coefficient_first, bool reverse_qw = false, bool reverse_terms = false>
CHAIN_AVX2 __attribute__((always_inline)) inline Pair compose(Pair a, Pair b, V half) {
    const V qw = shuffle<0xff>(a.q);
    // 003197a0 reverses all four products in the final adjusted rotation.
    const V t = reverse_terms ? mul(shuffle<0x3f>(b.q), shuffle<0x24>(a.q)) : mul(shuffle<0x24>(a.q), shuffle<0x3f>(b.q));
    const V u = reverse_terms ? mul(shuffle<0x52>(b.q), shuffle<0x49>(a.q)) : mul(shuffle<0x49>(a.q), shuffle<0x52>(b.q));
    const V v = reverse_terms ? mul(shuffle<0x89>(b.q), shuffle<0x92>(a.q)) : mul(shuffle<0x92>(a.q), shuffle<0x89>(b.q));
    // 00319f90 reverses this product for its first composition.
    const V sum = add(reverse_qw ? mul(b.q, qw) : mul(qw, b.q), signed_term(t));
    const V rotation = _mm256_sub_ps(add(signed_term(u), sum), v);
    const V p = _mm256_blend_ps(b.p, _mm256_setzero_ps(), 0x88), products = mul(a.q, p);
    const V dot = add(shuffle<0xaa>(products), add(shuffle<0>(products), shuffle<0x55>(products)));
    const V cross = _mm256_sub_ps(mul(shuffle<0xc9>(a.q), shuffle<0xd2>(p)),
                                  mul(shuffle<0xd2>(a.q), shuffle<0xc9>(p)));
    // 0031d7be and 0031d953 reverse the product's operands (observable for two NaNs).
    const V coefficient = _mm256_sub_ps(mul(qw, qw), half);
    const V along = coefficient_first ? mul(coefficient, p) : mul(p, coefficient);
    const V turn = add(mul(qw, cross), add(along, mul(a.q, dot)));
    const V scale = shuffle<0xff>(a.p);
    const V moved = mul(scale, add(turn, turn));
    return {rotation, _mm256_blend_ps(add(a.p, moved),
                                      mul(scale, shuffle<0xff>(b.p)), 0x88)};
}

CHAIN_AVX2 __attribute__((always_inline)) inline Pair inverse(Pair t, V half) {
    const V zero = _mm256_setzero_ps(), q = signed_term(t.q);
    const V p = _mm256_blend_ps(t.p, zero, 0x88), products = mul(p, q);
    const V dot = add(shuffle<0xaa>(products), add(shuffle<0>(products), shuffle<0x55>(products)));
    const V cross = _mm256_sub_ps(mul(shuffle<0xd2>(p), shuffle<0xc9>(q)),
                                  mul(shuffle<0xc9>(p), shuffle<0xd2>(q)));
    const V qw = shuffle<0xff>(q);
    const V along = mul(p, _mm256_sub_ps(mul(qw, qw), half));
    const V turn = add(mul(qw, cross), add(along, mul(q, dot)));
    const V scale = _mm256_div_ps(_mm256_set1_ps(1), shuffle<0xff>(t.p));
    return {q, _mm256_blend_ps(mul(_mm256_sub_ps(zero, scale), add(turn, turn)), scale, 0x88)};
}
#undef CHAIN_AVX2
}  // namespace
}  // namespace d1::omaha
