// A tag's object storage (names made up, records/names.tsv).
#pragma once

#include <cstdint>
#include <cstring>

#include "d1/image.h"

namespace d1::engine {

// The object a tag names: the tag table (*01a238a0) block, element and generation mask, which the original
// inlines wherever it resolves a tag.
inline uint8_t* tag_object(uint32_t tag) {
    const int32_t hi = int32_t(tag) >> 13;
    const uint64_t block = uint64_t((uint32_t(hi) >> 18 | 0x3FF) & uint32_t(hi)) << 6;
    const uint8_t* table = *image_global<const uint8_t* const*>(0x01a238a0);
    uint8_t* base;
    int32_t size, mask;
    std::memcpy(&base, table + block + 0x10, 8);
    std::memcpy(&size, table + block + 0x30, 4);
    std::memcpy(&mask, table + block + 0x34, 4);
    const uint64_t at = uint64_t(uint32_t((tag & 0x1FFF) * uint32_t(size)));
    uint64_t gen;
    std::memcpy(&gen, base + at + 8, 8);
    // (as numbers: from pointer arithmetic a compiler may conclude that the result is never null)
    return reinterpret_cast<uint8_t*>(uintptr_t(base) + at - (uint64_t(int64_t(mask)) & gen));
}

// tag_object_free (000cd9e0): a tag's object storage freed, three frames after the tag's release (000cefa0)
// or when its creation fails (000cdf40): into the small-object container whose range holds it (four, at
// 0254edd0: each the container's address, then its container index at +8), else back to the large-object
// heap (0254edc0), whose bytes are taken off the counter of the tag's memory class (header bits 16-23).
// `header` is the tag's header word: its type in bits 24-31.
D1_GAME_ABI void tag_object_free(uint64_t object, uint32_t header);

}  // namespace d1::engine
