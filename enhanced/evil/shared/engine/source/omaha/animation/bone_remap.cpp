// P0168. Copy matching bones and pair the remaining transforms.
#include "omaha/animation/bone_remap.h"
#include "bone_pair.h"

namespace d1::omaha {
namespace {
#define REMAP_AVX2 __attribute__((target("avx2")))
REMAP_AVX2 __attribute__((always_inline)) inline Pair inverse(Pair t, V half) {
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
// A pending remap can span any number of plain copies. As in extraction,
// the destination belongs to the frame and is separate from the pose.
struct Job { int i, slot, source; };

template<bool single = false>
REMAP_AVX2 __attribute__((always_inline)) inline void apply(
        const Transform* bind, const Transform* poses, Transform* out, int first, Job a, Job b) {
    const V half = _mm256_broadcast_ps(&image_global<__m128>(0x01ac63c0));
    const Pair inv = inverse(load(bind[a.i], bind[b.i]), half);
    const Pair relative = compose<true, true>(load(bind[a.source], bind[b.source]), inv, half);
    const Pair result = compose<true>(load(poses[a.slot], poses[b.slot]), relative, half);
    const V lo = _mm256_permute2f128_ps(result.q, result.p, 0x20);
    const V hi = _mm256_permute2f128_ps(result.q, result.p, 0x31);
    std::memcpy(out + (a.i - first), &lo, sizeof lo);
    if constexpr (!single) std::memcpy(out + (b.i - first), &hi, sizeof hi);
}

// Keep the register saves and skeleton lookup out of all-copy calls.
// On entry i is the first bone that needs a transform.
REMAP_AVX2 __attribute__((noinline)) bool remainder(
        const MappedPose* pose, const BoneRange* range, uint32_t which, Transform* out, int i) {
    const __m128i w = _mm_castps_si128(image_global<__m128>(0x01ac62b0));
    if (_mm_movemask_epi8(_mm_cmpeq_epi32(w, _mm_setr_epi32(0, 0, 0, -1))) != 0xffff)
        return remap_bones(pose, range, which, out);
    const BoneMap map(*pose);
    const int first = range->first, end = first + range->count;
    const Transform* bind = BoneMap::reference(pose->skeleton);
    Job pending{i, map.slots[i], map.sources[map.slots[i]]};
    while (++i < end) {
        const int slot = map.slots[i];
        if (slot == -1) {
            out[i - first] = map.poses[0];
        } else if (const int source = map.sources[slot]; source == i) {
            out[i - first] = map.poses[slot];
        } else if (pending.i == -1) {
            pending = {i, slot, source};
        } else {
            apply(bind, map.poses, out, first, pending, {i, slot, source});
            pending.i = -1;
        }
    }
    // For an odd count duplicate the inputs and write only the low result.
    if (pending.i != -1)
        apply<true>(bind, map.poses, out, first, pending, pending);
    return true;
}
}  // namespace

REMAP_AVX2 D1_GAME_ABI bool remap_bones_enhanced(
        const MappedPose* pose, const BoneRange* range, uint32_t which, Transform* out) {
    if (!range->count) return true;
    const BoneMap map(*pose);
    const int first = range->first, end = first + range->count;
    for (int i = first; i < end; ++i) {
        const int slot = map.slots[i];
        if (slot == -1) {
            out[i - first] = map.poses[0];
        } else if (map.sources[slot] == i) {
            out[i - first] = map.poses[slot];
        } else {
            return remainder(pose, range, which, out, i);
        }
    }
    return true;
}
#undef REMAP_AVX2
D1_ENHANCED(00319f90, remap_bones_enhanced);

}  // namespace d1::omaha
