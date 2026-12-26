// Proposed layout of the relative, 16-bit indexed lists at 00076d30..00077520.
// Nodes carry no pointers: the slot storage and the link table are separate.
#pragma once
#include <cstddef>
#include <cstdint>

namespace d1::engine {
constexpr uint16_t kNoNode = 0xffff;

struct IndexChain {
    uint16_t head, tail;
    uint32_t count;
};
struct IndexLink {
    uint16_t next, previous;
};
struct IndexListPool {
    uint64_t data_delta;
    uint64_t links_delta;
    uint64_t stride;
    uint16_t capacity;
    uint16_t reserved;
    uint16_t upper;
    uint16_t lower;
    uint16_t peak;
    uint8_t unknown_22[2];
    IndexChain free_nodes;

    // Both displacements are relative to the field holding them, not to the pool.
    IndexLink* links() const {
        return reinterpret_cast<IndexLink*>(uintptr_t(&links_delta) + links_delta);
    }
    template<class T>
    T* item(uint64_t index) const {
        return reinterpret_cast<T*>(uintptr_t(&data_delta) + data_delta + stride * index);
    }
};
struct IndexCursor {
    IndexListPool* pool;
    uint16_t first, current;
};
static_assert(sizeof(IndexLink) == 4 && offsetof(IndexLink, previous) == 2);
static_assert(sizeof(IndexChain) == 8 && offsetof(IndexChain, tail) == 2 && offsetof(IndexChain, count) == 4);
static_assert(offsetof(IndexListPool, data_delta) == 0 && offsetof(IndexListPool, links_delta) == 8);
static_assert(offsetof(IndexListPool, stride) == 0x10 && offsetof(IndexListPool, capacity) == 0x18);
static_assert(offsetof(IndexListPool, reserved) == 0x1a && offsetof(IndexListPool, upper) == 0x1c);
static_assert(offsetof(IndexListPool, lower) == 0x1e && offsetof(IndexListPool, peak) == 0x20);
static_assert(offsetof(IndexListPool, free_nodes) == 0x24);
static_assert(offsetof(IndexCursor, first) == 8 && offsetof(IndexCursor, current) == 10);
}  // namespace d1::engine
