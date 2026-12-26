// P0185. Apply the selected component root to two consecutive bones per iteration.
#include "omaha/animation/stored_bones.h"
#include "bone_pair.h"

namespace d1::omaha {
namespace {
__attribute__((target("avx2"))) void apply_pair_root(
        const Transform& root, const Transform* input, Transform* out, int count) {
    // Forward overlap can make the preceding result the next input.
    // In-place and backward copies are independent within each pair.
    const uintptr_t distance = uintptr_t(out) - uintptr_t(input);
    const auto w = image_global<__m128i>(0x01ac62b0);
    if ((distance && distance < sizeof(Transform) * count) ||
        _mm_movemask_epi8(_mm_cmpeq_epi32(w, _mm_setr_epi32(0, 0, 0, -1))) != 0xffff)
        return apply_stored_root(root, input, out, count);

    const Pair origin = load(root, root);
    const V half = _mm256_broadcast_ps(&image_global<__m128>(0x01ac63c0));
    int i = 0;
    for (; i + 1 < count; i += 2) {
        const Pair bones = load(input[i], input[i + 1]);
        store(out + i, compose<false>(origin, bones, half));
    }
    if (i < count) {
        const Pair last = compose<false>(origin, load(input[i], input[i]), half);
        const auto result = _mm256_permute2f128_ps(last.q, last.p, 0x20);
        std::memcpy(out + i, &result, sizeof result);
    }
}

D1_GAME_ABI bool stored_bones_enhanced(const StoredPose* pose, const BoneRange* range, uint32_t which, Transform* out) {
    return place_stored<apply_pair_root>(pose, *range, uint8_t(which), out);
}
D1_ENHANCED(0031d290, stored_bones_enhanced);

D1_GAME_ABI bool linked_bones_enhanced(const StoredPose* pose, const BoneRange* range, uint32_t which, Transform* out) {
    return place_linked<apply_pair_root>(pose, *range, uint8_t(which), out);
}
D1_ENHANCED(0031cb10, linked_bones_enhanced);

// Unlinked local ranges have the same disjoint-buffer contract as the
// original memcpy. A transform is 32 bytes but only 16-byte aligned.
__attribute__((target("avx2"))) void copy_bone_groups(Transform* out, const Transform* input, int count) {
    auto* dst = reinterpret_cast<uint8_t*>(out);
    const auto* src = reinterpret_cast<const uint8_t*>(input);
    // Avoid 32-byte stores spanning cache lines in longer ranges.
    if (count >= 16 && (uintptr_t(dst) & 16)) {
        std::memcpy(dst, src, 16);
        --count;
        dst += 16;
        src += 16;
        std::memcpy(dst + count*32, src + count*32, 16);
    }
    for (; count >= 4; count -= 4) {
        const auto a = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(src));
        const auto b = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(src + 32));
        const auto c = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(src + 64));
        const auto d = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(src + 96));
        _mm256_storeu_si256(reinterpret_cast<__m256i*>(dst), a);
        _mm256_storeu_si256(reinterpret_cast<__m256i*>(dst + 32), b);
        _mm256_storeu_si256(reinterpret_cast<__m256i*>(dst + 64), c);
        _mm256_storeu_si256(reinterpret_cast<__m256i*>(dst + 96), d);
        dst += 128;
        src += 128;
    }
    for (; count > 0; --count) {
        const auto v = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(src));
        _mm256_storeu_si256(reinterpret_cast<__m256i*>(dst), v);
        dst += 32;
        src += 32;
    }
}

// P0190, 0031dad0. The local provider uses 0031df30 to obtain an attachment
// transform and copies unadjusted ranges directly.
D1_GAME_ABI bool linked_local_bones_enhanced(
        const StoredPose* pose, const BoneRange* range, uint32_t which, Transform* out) {
    return place_linked<apply_pair_root, true, copy_bone_groups>(pose, *range, uint8_t(which), out);
}
D1_ENHANCED(0031dad0, linked_local_bones_enhanced);
}  // namespace
}  // namespace d1::omaha
