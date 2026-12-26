// Block records in the memory manager's table (000b3820). Fields used by the pool wrappers.
// The first 0x80 bytes are common. Different kinds of container put different data after them.
#pragma once
#include "engine/memory/memory_start.h"
#include "engine/memory/small_heap.h"

namespace d1::engine::cortex {
struct Block {
    char name[0x30];
    uint8_t* base;
    using Moved = D1_GAME_ABI void(uint32_t, uint64_t, uint64_t, uint64_t);
    Moved* moved;  // index heap relocation callback, 000b1700
    using Relocated = D1_GAME_ABI void(uint8_t*, uint8_t*, uint16_t);
    Relocated* relocated;  // whole block moved, 000af430
    uint64_t unknown_48;
    uint64_t bytes, used, peak;
    uint8_t ready;
    uint8_t unknown_69[3];
    uint32_t kind;
    uint32_t category;
    uint32_t access;
    uint16_t owner;
    uint8_t unknown_7a[6];
};
static_assert(offsetof(Block, base) == 0x30 && offsetof(Block, bytes) == 0x50);
static_assert(offsetof(Block, moved) == 0x38 && offsetof(Block, relocated) == 0x40);
static_assert(offsetof(Block, category) == 0x70 && offsetof(Block, owner) == 0x78);
static_assert(offsetof(Block, used) == 0x58 && offsetof(Block, peak) == 0x60);
static_assert(offsetof(Block, ready) == 0x68 && offsetof(Block, kind) == 0x6c);
static_assert(offsetof(Block, access) == 0x74 && sizeof(Block) == 0x80);
struct HeapBlock {
    Block block;
    small_heap::Heap* heap;
};
static_assert(offsetof(HeapBlock, heap) == 0x80);
}  // namespace d1::engine::cortex
