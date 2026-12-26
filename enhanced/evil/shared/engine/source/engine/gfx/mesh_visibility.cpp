// P0161. AVX2 mesh visibility and occlusion flags.
#include "engine/gfx/mesh_visibility.h"

#include <immintrin.h>

namespace d1::engine::gfx {
namespace {
// AVX2 gathers read four bytes per index. Exact byte loads are faster here and
// also work for the last byte of a table with no accessible padding.
template<bool last = false>
__attribute__((target("avx2"), always_inline)) inline __m256i hits(const MeshVisibilityBit* s, const uint8_t* table) {
    // The last state entry only needs its first three bytes. On the last group,
    // start one byte earlier and shift away the preceding entry's padding.
    const auto* p = reinterpret_cast<const uint8_t*>(s) - (last ? 1 : 0);
    const __m256i raw = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(p));
    const __m256i masks = _mm256_srli_epi32(raw, last ? 24 : 16);
    const __m256i bytes = _mm256_setr_epi32(table[s[0].index], table[s[1].index], table[s[2].index], table[s[3].index],
                                             table[s[4].index], table[s[5].index], table[s[6].index], table[s[7].index]);
    return _mm256_and_si256(bytes, masks);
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
        const __m256i b = _mm256_packus_epi32(hits(state + 16, table), hits<true>(state + 24, table));
        const __m256i packed = _mm256_packus_epi16(a, b);
        const __m256i ordered = _mm256_permutevar8x32_epi32(packed, _mm256_setr_epi32(0, 4, 1, 5, 2, 6, 3, 7));
        const __m256i misses = _mm256_cmpeq_epi8(ordered, _mm256_setzero_si256());
        const __m256i mark = _mm256_and_si256(misses, _mm256_set1_epi8(occlusion ? 8 : char(0x80)));
        const __m256i keep = _mm256_and_si256(_mm256_loadu_si256(reinterpret_cast<const __m256i*>(flags)), _mm256_set1_epi8(char(mask)));
        _mm256_storeu_si256(reinterpret_cast<__m256i*>(flags), occlusion ? _mm256_max_epu8(keep, mark) : _mm256_or_si256(keep, mark));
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
