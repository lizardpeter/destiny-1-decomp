// P0161. AVX2 mesh visibility and occlusion flags.
#include "engine/gfx/mesh_visibility.h"

#include <immintrin.h>

namespace d1::engine::gfx {
namespace {
// AVX2 gathers read four bytes per index. Exact byte loads are faster here and
// also work for the last byte of a table with no accessible padding.
enum class Load { Full, Last, Eight };
template<Load kind = Load::Full>
__attribute__((target("avx2"), always_inline)) inline __m256i hits(const MeshVisibilityBit* s, const uint8_t* table) {
    // The last state entry only needs its first three bytes. On the last group,
    // start one byte earlier and shift away the preceding entry's padding.
    constexpr bool last = kind == Load::Last;
    const auto* p = reinterpret_cast<const uint8_t*>(s) - (last ? 1 : 0);
    __m256i raw;
    if constexpr (kind == Load::Eight) {
        // No readable padding on either side of a standalone eight-entry group.
        // The two loads overlap at byte 15 and end at the last mask (byte 30).
        const auto lo = _mm_loadu_si128(reinterpret_cast<const __m128i*>(p));
        const auto hi = _mm_loadu_si128(reinterpret_cast<const __m128i*>(p + 15));
        raw = _mm256_inserti128_si256(_mm256_castsi128_si256(lo), _mm_srli_si128(hi, 1), 1);
    } else {
        raw = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(p));
    }
    const __m256i masks = _mm256_srli_epi32(raw, last ? 24 : 16);
    const __m256i bytes = _mm256_setr_epi32(table[s[0].index], table[s[1].index], table[s[2].index], table[s[3].index],
                                             table[s[4].index], table[s[5].index], table[s[6].index], table[s[7].index]);
    return _mm256_and_si256(bytes, masks);
}

// P0174. Use exact-width loads and stores for either tail.
template<bool occlusion, int width>
__attribute__((target("avx2"), always_inline)) inline void update(uint8_t* flags, uint32_t mask, __m128i values) {
    static_assert(width == 8 || width == 16);
    const auto* src = reinterpret_cast<const __m128i*>(flags);
    const __m128i old = width == 8 ? _mm_loadl_epi64(src) : _mm_loadu_si128(src);
    const __m128i misses = _mm_cmpeq_epi8(values, _mm_setzero_si128());
    const __m128i mark = _mm_and_si128(misses, _mm_set1_epi8(occlusion ? 8 : char(0x80)));
    const __m128i keep = _mm_and_si128(old, _mm_set1_epi8(char(mask)));
    const __m128i result = occlusion ? _mm_max_epu8(keep, mark) : _mm_or_si128(keep, mark);
    if constexpr (width == 8)
        _mm_storel_epi64(reinterpret_cast<__m128i*>(flags), result);
    else
        _mm_storeu_si128(reinterpret_cast<__m128i*>(flags), result);
}

template<bool occlusion>
__attribute__((target("avx2"))) void filter(const Mesh* mesh, const MeshVisibilityBit* state, const uint8_t* table,
                                            uint32_t mask, uint8_t* flags) {
    int32_t count = mesh->flag_count;
    if (count <= 0) return;
    const auto overlaps = [&](const void* src, size_t size) {
        return uintptr_t(flags) < uintptr_t(src) + size && uintptr_t(src) < uintptr_t(flags) + count;
    };
    // For overlapping data keep the original four-at-a-time read/write order.
    if (count >= 4 && (overlaps(state, size_t(count) * sizeof(*state)) || overlaps(table, 65536))) {
        (occlusion ? mesh_occlusion : mesh_visibility)(mesh, state, table, mask, flags);
        return;
    }
    // The packs are lane-local. Interleave their four-byte groups before applying the flag updates.
    for (; count >= 32; count -= 32, state += 32, flags += 32) {
        const __m256i a = _mm256_packus_epi32(hits(state, table), hits(state + 8, table));
        const __m256i b = _mm256_packus_epi32(hits(state + 16, table), hits<Load::Last>(state + 24, table));
        const __m256i packed = _mm256_packus_epi16(a, b);
        const __m256i ordered = _mm256_permutevar8x32_epi32(packed, _mm256_setr_epi32(0, 4, 1, 5, 2, 6, 3, 7));
        const __m256i misses = _mm256_cmpeq_epi8(ordered, _mm256_setzero_si256());
        const __m256i mark = _mm256_and_si256(misses, _mm256_set1_epi8(occlusion ? 8 : char(0x80)));
        const __m256i keep = _mm256_and_si256(_mm256_loadu_si256(reinterpret_cast<const __m256i*>(flags)), _mm256_set1_epi8(char(mask)));
        _mm256_storeu_si256(reinterpret_cast<__m256i*>(flags), occlusion ? _mm256_max_epu8(keep, mark) : _mm256_or_si256(keep, mark));
    }
    if (!count) return;
    if (count >= 16) {
        // PACKUS works within 128-bit lanes. Swap the middle two groups of four.
        const __m256i a = _mm256_packus_epi32(hits(state, table), hits<Load::Last>(state + 8, table));
        const __m256i paired = _mm256_permute4x64_epi64(a, 0xd8);
        const __m128i ordered = _mm_packus_epi16(_mm256_castsi256_si128(paired), _mm256_extracti128_si256(paired, 1));
        update<occlusion, 16>(flags, mask, ordered);
        state += 16;
        flags += 16;
        count -= 16;
    }
    if (count >= 8) {
        const __m256i h = hits<Load::Eight>(state, table);
        const __m128i pairs = _mm_packus_epi32(_mm256_castsi256_si128(h), _mm256_extracti128_si256(h, 1));
        update<occlusion, 8>(flags, mask, _mm_packus_epi16(pairs, pairs));
        state += 8;
        flags += 8;
        count -= 8;
    }
    for (int32_t i = 0; i < count; ++i) {
        const bool miss = !(table[state[i].index] & state[i].mask);
        const uint8_t keep = uint8_t(flags[i] & mask);
        flags[i] = occlusion ? (miss && keep < 8 ? 8 : keep) : uint8_t(keep | (miss ? 0x80 : 0));
    }
}
}  // namespace

D1_GAME_ABI void mesh_visibility_enhanced(const Mesh* mesh, const MeshVisibilityBit* state, const uint8_t* table, uint32_t mask, uint8_t* flags) {
    filter<false>(mesh, state, table, mask, flags);
}
D1_ENHANCED(00844d00, mesh_visibility_enhanced);

D1_GAME_ABI void mesh_occlusion_enhanced(const Mesh* mesh, const MeshVisibilityBit* state, const uint8_t* table, uint32_t mask, uint8_t* flags) {
    filter<true>(mesh, state, table, mask, flags);
}
D1_ENHANCED(00844e40, mesh_occlusion_enhanced);

}  // namespace d1::engine::gfx
