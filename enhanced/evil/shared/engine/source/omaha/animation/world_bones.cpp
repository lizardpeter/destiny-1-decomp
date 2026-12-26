// P0176. Apply a common root transform to pairs of independent bones.
#include "omaha/animation/world_bones.h"
#include "bone_pair.h"

namespace d1::omaha {
namespace {
#define WORLD_AVX2 __attribute__((target("avx2")))
struct Bone { int i, slot, source; };

template<bool adjust, bool single = false>
WORLD_AVX2 __attribute__((always_inline)) inline void place(
        const Transform* poses, const Transform* bind, Pair root, V half,
        Transform* out, int first, Bone a, Bone b) {
    Pair result = compose<adjust>(root, load(poses[a.slot], poses[b.slot]), half);
    if constexpr (adjust) {
        // Keep the root product ahead of the reference loads. Interleaving
        // both products spills many of the live YMM values to the stack.
        __asm__ volatile("" : : "x"(result.q), "x"(result.p) : "memory");
        const Pair inv = inverse(load(bind[a.i], bind[b.i]), half);
        const Pair relative = compose<true, true>(load(bind[a.source], bind[b.source]), inv, half);
        result = compose<true, true, true>(result, relative, half);
    }
    const V lo = _mm256_permute2f128_ps(result.q, result.p, 0x20);
    std::memcpy(out + (a.i - first), &lo, sizeof lo);
    if constexpr (!single) {
        const V hi = _mm256_permute2f128_ps(result.q, result.p, 0x31);
        std::memcpy(out + (b.i - first), &hi, sizeof hi);
    }
}
}  // namespace

WORLD_AVX2 D1_GAME_ABI bool world_bones_enhanced(
        const WorldPose* pose, const BoneRange* range, uint32_t which, Transform* out) {
    if (!range->count) return true;
    const __m128i w = _mm_castps_si128(image_global<__m128>(0x01ac62b0));
    if (_mm_movemask_epi8(_mm_cmpeq_epi32(w, _mm_setr_epi32(0, 0, 0, -1))) != 0xffff)
        return world_bones(pose, range, which, out);

    const BoneMap map(pose->map);
    const Transform& t = bone_root(*pose, which);
    const Pair root = load(t, t);
    const V half = _mm256_broadcast_ps(&image_global<__m128>(0x01ac63c0));
    const int first = range->first, end = first + range->count;
    const Transform* bind = nullptr;
    // Each stream holds one unmatched bone. Pairs can span other slots
    // because the component's input pose is separate from the output.
    Bone plain{-1, 0, 0}, adjusted{-1, 0, 0};
    for (int i = first; i < end; ++i) {
        const int slot = map.slots[i];
        const int source = slot == -1 ? i : map.sources[slot];
        const Bone next{i, slot == -1 ? 0 : slot, source};
        if (source == i) {
            if (plain.i < 0) plain = next;
            else {
                place<false>(map.poses, nullptr, root, half, out, first, plain, next);
                plain.i = -1;
            }
        } else if (adjusted.i < 0) {
            if (!bind) bind = BoneMap::reference(pose->map.skeleton);
            adjusted = next;
        } else {
            place<true>(map.poses, bind, root, half, out, first, adjusted, next);
            adjusted.i = -1;
        }
    }
    if (plain.i >= 0) place<false, true>(map.poses, nullptr, root, half, out, first, plain, plain);
    if (adjusted.i >= 0) place<true, true>(map.poses, bind, root, half, out, first, adjusted, adjusted);
    return true;
}
#undef WORLD_AVX2
D1_ENHANCED(003197a0, world_bones_enhanced);

}  // namespace d1::omaha
