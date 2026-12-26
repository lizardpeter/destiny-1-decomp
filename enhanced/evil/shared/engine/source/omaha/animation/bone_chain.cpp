// P0160. A pair occupies one YMM, with the same quaternion product,
// position rotation and scale operation in each half. A dependent child
// must see its parent's new pose, even in the same pair.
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
CHAIN_AVX2 void store(Transform* out, Pair v) {
    const V lo = _mm256_permute2f128_ps(v.q, v.p, 0x20);
    const V hi = _mm256_permute2f128_ps(v.q, v.p, 0x31);
    std::memcpy(out, &lo, sizeof lo);
    std::memcpy(out + 1, &hi, sizeof hi);
}
template<int order> CHAIN_AVX2 V shuffle(V v) { return _mm256_permute_ps(v, order); }
CHAIN_AVX2 V signed_term(V v) {
    return _mm256_blend_ps(v, _mm256_sub_ps(_mm256_setzero_ps(), v), 0x88);
}

template<bool second>
CHAIN_AVX2 __attribute__((always_inline)) inline Pair compose(Pair a, Pair b, V half) {
    const V qw = shuffle<0xff>(a.q);
    const V t = mul(shuffle<0x24>(a.q), shuffle<0x3f>(b.q));
    const V u = mul(shuffle<0x49>(a.q), shuffle<0x52>(b.q));
    const V v = mul(shuffle<0x92>(a.q), shuffle<0x89>(b.q));
    const V sum = add(mul(qw, b.q), signed_term(t));
    const V rotation = _mm256_sub_ps(add(signed_term(u), sum), v);
    const V p = _mm256_blend_ps(b.p, _mm256_setzero_ps(), 0x88), products = mul(a.q, p);
    const V dot = add(shuffle<0xaa>(products), add(shuffle<0>(products), shuffle<0x55>(products)));
    const V cross = _mm256_sub_ps(mul(shuffle<0xc9>(a.q), shuffle<0xd2>(p)),
                                  mul(shuffle<0xd2>(a.q), shuffle<0xc9>(p)));
    // 0031d7be and 0031d953 reverse the product's operands (observable for two NaNs).
    const V coefficient = _mm256_sub_ps(mul(qw, qw), half);
    const V along = second ? mul(coefficient, p) : mul(p, coefficient);
    const V turn = add(mul(qw, cross), add(along, mul(a.q, dot)));
    const V scale = shuffle<0xff>(a.p);
    const V moved = mul(scale, add(turn, turn));
    return {rotation, _mm256_blend_ps(add(a.p, moved),
                                      mul(scale, shuffle<0xff>(b.p)), 0x88)};
}
}  // namespace

CHAIN_AVX2 D1_GAME_ABI void fill_bone_chain_enhanced(const SkeletonRef* ref, const BoneRange* range, Transform* out) {
    if (!range->count) return;
    // The blends below select w in each half. Retain the engine's bitwise
    // operations if the startup mask is absent or has a different layout.
    const __m128i w = _mm_castps_si128(image_global<__m128>(0x01ac62b0));
    if (_mm_movemask_epi8(_mm_cmpeq_epi32(w, _mm_setr_epi32(0, 0, 0, -1))) != 0xffff)
        return fill_bone_chain(ref, range, out);
    const BoneChain chain(*ref);
    const V half = _mm256_broadcast_ps(&image_global<__m128>(0x01ac63c0));
    const int end = range->first + range->count;
    int i = range->first;
    for (; i + 1 < end; i += 2) {
        const int p = chain.links[i].parent, q = chain.links[i + 1].parent;
        const Pair relative = compose<false>(load(chain.inverse[p], chain.inverse[q]),
                                             load(chain.reference[i], chain.reference[i + 1]), half);
        if (q == i) {
            const Pair head = compose<true>(load(out[p], out[p]), relative, half);
            const Pair tail = compose<true>({_mm256_permute2f128_ps(head.q, head.q, 0),
                                             _mm256_permute2f128_ps(head.p, head.p, 0)}, relative, half);
            store(out + i, {_mm256_blend_ps(head.q, tail.q, 0xf0), _mm256_blend_ps(head.p, tail.p, 0xf0)});
        } else {
            store(out + i, compose<true>(load(out[p], out[q]), relative, half));
        }
    }
    if (i != end) {
        const int p = chain.links[i].parent;
        const Pair relative = compose<false>(load(chain.inverse[p], chain.inverse[p]), load(chain.reference[i], chain.reference[i]), half);
        const Pair final = compose<true>(load(out[p], out[p]), relative, half);
        const V row = _mm256_permute2f128_ps(final.q, final.p, 0x20);
        std::memcpy(out + i, &row, sizeof row);
    }
}
#undef CHAIN_AVX2
D1_ENHANCED(0031d650, fill_bone_chain_enhanced);

}  // namespace d1::omaha
