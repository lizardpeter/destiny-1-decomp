// P0160. A pair occupies one YMM, with the same quaternion product,
// position rotation and scale operation in each half. A dependent child
// must see its parent's new pose, even in the same pair.
#include "bone_pair.h"

namespace d1::omaha {

__attribute__((target("avx2"))) D1_GAME_ABI void fill_bone_chain_enhanced(const SkeletonRef* ref, const BoneRange* range, Transform* out) {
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
D1_ENHANCED(0031d650, fill_bone_chain_enhanced);

}  // namespace d1::omaha
