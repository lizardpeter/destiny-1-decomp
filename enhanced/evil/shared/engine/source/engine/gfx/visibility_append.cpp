// P0177. Widen the first sixteen bytes of each accepted item's counters.
#include "engine/gfx/visibility_append.h"
#include <immintrin.h>

namespace d1::engine::gfx::visibility {
namespace {
__attribute__((target("avx2"))) void add_counts(uint8_t* counters, const uint8_t* increments, const uint8_t* object_counts) {
    const auto dst = reinterpret_cast<uintptr_t>(counters), src = reinterpret_cast<uintptr_t>(increments);
    if (dst - src < 16 || src - dst < 32) return accumulate(counters, increments, 0);
    // 0083eb90 copies these bytes in two 8-byte stores. Read their source
    // to avoid a wide load from two pending stores unless it was overwritten.
    const auto origin = reinterpret_cast<uintptr_t>(object_counts), item = src - 0x1d;
    if (item - origin < 16 || origin - item < 48) return accumulate(counters, increments, 0);
    const __m128i bytes = _mm_loadu_si128(reinterpret_cast<const __m128i*>(object_counts));
    auto* words = reinterpret_cast<__m256i*>(counters);
    _mm256_storeu_si256(words, _mm256_add_epi16(_mm256_loadu_si256(words), _mm256_cvtepu8_epi16(bytes)));
    accumulate(counters, increments, 16);
}

D1_GAME_ABI __attribute__((target("avx2"))) void visibility_append_enhanced(
    uint8_t* state, const uint8_t* sphere, const uint8_t* view, uint32_t flags, uint32_t id, List* list) {
    append<add_counts>(state, sphere, view, flags, id, list);
}
D1_ENHANCED(00837380, visibility_append_enhanced);
}  // namespace
}  // namespace d1::engine::gfx::visibility
