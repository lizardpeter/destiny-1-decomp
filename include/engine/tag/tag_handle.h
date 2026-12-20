// Tag handles: the engine resolves a tag handle to its data inline, through the tag table at *01a238a0.
#pragma once

#include <cstdint>

#include "d1/image.h"

namespace d1 {

// Tag data for a tag handle. The table holds 0x40-byte pools: +0x10 base, +0x30 stride, +0x34 header mask. The pool
// is ((h >> 13) >> 18 | 0x3ff) & (h >> 13) (signed shift, then logical), the element h & 0x1fff; the data is the
// element's address less (mask & the element's header at +8). Null data stays null.
inline const uint8_t* tag_data(int32_t handle) {
    const int32_t hi = handle >> 13;
    const uint32_t pool = uint32_t(hi) & ((uint32_t(hi) >> 18) | 0x3ffu);
    const uint8_t* rec = *image_global<const uint8_t* const*>(0x01a238a0) + uint64_t(pool) * 0x40;
    const uint8_t* base = *reinterpret_cast<const uint8_t* const*>(rec + 0x10);
    const uint64_t mask = uint64_t(int64_t(*reinterpret_cast<const int32_t*>(rec + 0x34)));
    const uint32_t off = uint32_t(handle & 0x1fff) * *reinterpret_cast<const uint32_t*>(rec + 0x30);
    const uint64_t header = *reinterpret_cast<const uint64_t*>(base + off + 8);
    // (in integers: the result can be null, which pointer arithmetic would let the compiler assume away)
    return reinterpret_cast<const uint8_t*>(uint64_t(base) + off - (mask & header));
}

}  // namespace d1
