#pragma once
#include "engine/gfx/visibility_append.h"

namespace d1::engine::gfx::visibility {
__attribute__((target("avx2"))) inline void store_and_add_wide(
    uint8_t* counters, uint8_t* item, const uint32_t* id, const uint8_t* object,
    const uint8_t* sphere, uint32_t, float distance) {
    // P0183. Forward the exact bytes written, even if item aliases object.
    const auto bytes = store_item(item, id, object, sphere, distance);
    const auto* increments = item + 29;
    const auto dst = reinterpret_cast<uintptr_t>(counters), src = reinterpret_cast<uintptr_t>(increments);
    if (dst - src < 16 || src - dst < 32) return accumulate(counters, increments, 0);
    auto* words = reinterpret_cast<__m256i*>(counters);
    _mm256_storeu_si256(words, _mm256_add_epi16(_mm256_loadu_si256(words), _mm256_cvtepu8_epi16(bytes)));
    accumulate(counters, increments, 16);
}


}  // namespace d1::engine::gfx::visibility
