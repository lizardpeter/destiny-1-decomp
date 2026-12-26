// The manager's five double-ended pools and the common table of their containers.
// Proposed names from 000b2bd0, 000b2f40, 000b3820, 000b3c30 and 000b4280.
#pragma once
#include <bit>

#include "engine/containers/index_list.h"
#include "engine/memory/virtual_region.h"
#include "pool_block.h"

namespace d1::engine::cortex {
struct Pool {
    uint64_t base;
    VirtualRegion region;
    uint64_t committed, low_used, high_used, high_padding;
    uint8_t high_linear, needs_tidy;
    uint8_t unknown_5a[2];
    IndexChain low, high;
    uint32_t type;
};
static_assert(offsetof(Pool, region) == 8 && offsetof(Pool, committed) == 0x38);
static_assert(offsetof(Pool, low_used) == 0x40 && offsetof(Pool, high_used) == 0x48);
static_assert(offsetof(Pool, high_padding) == 0x50 && offsetof(Pool, high_linear) == 0x58);
static_assert(offsetof(Pool, needs_tidy) == 0x59 && offsetof(Pool, low) == 0x5c);
static_assert(offsetof(Pool, high) == 0x64 && offsetof(Pool, type) == 0x6c && sizeof(Pool) == 0x70);

inline IndexListPool& block_table() { return image_global<IndexListPool>(kBlockTable); }
inline Pool& memory_pool(int32_t index) { return image_global<Pool>(kPools + int64_t(index) * sizeof(Pool)); }
inline uint64_t& pool_category_bytes(uint32_t id) {
    return image_global<uint64_t>(0x01af9fa0 + uint64_t(id) * sizeof(uint64_t));
}
inline bool fixed_sizes() { return image_global<MemorySizes>(kMemorySizes).fixed != 0; }
inline int64_t signed_value(uint64_t value) { return std::bit_cast<int64_t>(value); }
}  // namespace d1::engine::cortex
