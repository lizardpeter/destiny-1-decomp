// 000b0730 and 000b27c0 pass block + 0x80 to 00076970. 000b0550 and 000b25e0
// then use these same slots via the enclosing block. Proposed names throughout.
#pragma once
#include "pool_block.h"

namespace d1::engine::cortex {
struct SlotBitmap {
    uint64_t bytes;
    uint32_t bits;
    uint8_t unknown_0c[4];
    uint32_t* words;
};
struct SlotArray {
    uint8_t* data;
    SlotBitmap* occupied;
    uint32_t stride, link_offset;
    uint16_t available, capacity, initial_count, head;

    uint8_t* slot(uint32_t index) const {
        // IMUL uses the low 32 bits; the address addition is 64-bit.
        return reinterpret_cast<uint8_t*>(uintptr_t(data) + index * stride);
    }
};
struct SlotBlock {
    Block block;
    SlotArray slots;
};
static_assert(offsetof(SlotBitmap, bits) == 8 && offsetof(SlotBitmap, words) == 0x10 && sizeof(SlotBitmap) == 0x18);
static_assert(offsetof(SlotArray, data) == 0 && offsetof(SlotArray, occupied) == 8);
static_assert(offsetof(SlotArray, stride) == 0x10 && offsetof(SlotArray, link_offset) == 0x14);
static_assert(offsetof(SlotArray, available) == 0x18 && offsetof(SlotArray, capacity) == 0x1a);
static_assert(offsetof(SlotArray, initial_count) == 0x1c && offsetof(SlotArray, head) == 0x1e);
static_assert(sizeof(SlotArray) == 0x20 && offsetof(SlotBlock, slots) == 0x80);
}  // namespace d1::engine::cortex
