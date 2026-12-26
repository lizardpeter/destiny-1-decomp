// The index heap in the block table (type 3). Links are offsets from the arena,
// including for the relocation callback. 000b1300 and 000b1e00 select header size.
#pragma once
#include "engine/memory/virtual_region.h"
#include "pool_block.h"

namespace d1::engine::cortex {
struct IndexBlock {
    uint32_t size_flags, tag;
    uint64_t unknown08;
    uint64_t next, previous;

    uint32_t size() const { return size_flags & 0x0fffffff; }
};
static_assert(offsetof(IndexBlock, size_flags) == 0 && offsetof(IndexBlock, tag) == 4);
static_assert(offsetof(IndexBlock, next) == 0x10 && offsetof(IndexBlock, previous) == 0x18);
static_assert(sizeof(IndexBlock) == 0x20);

struct IndexExtra {
    const char* description;
    uint64_t unknown08;
    uint32_t category_flags, stamp;
    uint64_t unknown18;
};
static_assert(offsetof(IndexExtra, category_flags) == 0x10 && sizeof(IndexExtra) == 0x20);

struct IndexHeap {
    using Notify = D1_GAME_ABI void(void*, uint64_t);
    using Describe = D1_GAME_ABI void(void*, uint32_t*, const char**);

    Block block;
    uint64_t head, tail, cursor, hint;
    uint64_t pending, bytes_moved, unknown_b0, reserved;
    uint32_t blocks_moved;
    uint8_t wide_header, compact_on_failure, immediate_free, grow;
    Notify *before_write, *after_write, *grown;
    Describe* describe;
    VirtualRegion region;

    uint64_t header() const { return wide_header ? 0x40 : 0x20; }
    IndexBlock* at(uint64_t offset) const { return reinterpret_cast<IndexBlock*>(block.base + offset); }
};
static_assert(offsetof(IndexHeap, head) == 0x80 && offsetof(IndexHeap, tail) == 0x88);
static_assert(offsetof(IndexHeap, cursor) == 0x90 && offsetof(IndexHeap, hint) == 0x98);
static_assert(offsetof(IndexHeap, pending) == 0xa0 && offsetof(IndexHeap, reserved) == 0xb8);
static_assert(offsetof(IndexHeap, blocks_moved) == 0xc0 && offsetof(IndexHeap, wide_header) == 0xc4);
static_assert(offsetof(IndexHeap, immediate_free) == 0xc6 && offsetof(IndexHeap, grow) == 0xc7);
static_assert(offsetof(IndexHeap, before_write) == 0xc8 && offsetof(IndexHeap, after_write) == 0xd0);
static_assert(offsetof(IndexHeap, grown) == 0xd8 && offsetof(IndexHeap, describe) == 0xe0);
static_assert(offsetof(IndexHeap, region) == 0xe8);
}  // namespace d1::engine::cortex
