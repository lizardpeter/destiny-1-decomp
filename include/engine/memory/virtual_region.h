#pragma once
// The engine's virtual-range regions (names made up, records/names.tsv): a named address range reserved
// once (region_reserve, 000b4780) and committed in chunks from either end (region_commit, 000b4630), the
// low end growing up and the high end growing down. The engine's suballocators (000b2bd0, 000b2f40) keep
// their own cursors inside and call region_commit to grow. Type 1 is the console's GPU-visible memory.
// And a page allocator (01279200 / 01279290): whole pages of their own, released by address.
#include <cstddef>
#include <cstdint>

#include "d1/image.h"

namespace d1::engine {

struct VirtualRegion {
    uint64_t low_committed;   // +0x00 bytes committed from the bottom
    uint64_t high_committed;  // +0x08 bytes committed from the top
    uint64_t size;            // +0x10 bytes asked for (the reservation is this rounded up to 64 KiB)
    uint64_t base;            // +0x18 the reserved range (0: the reservation failed)
    const char* name;         // +0x20
    uint32_t type;            // +0x28 (1: GPU-visible)
    uint8_t unknown_2c;       // +0x2c a commit is refused while set (cleared by reserve and clear)
    uint8_t unknown_2d[3];
};
static_assert(sizeof(VirtualRegion) == 0x30 && offsetof(VirtualRegion, type) == 0x28 && offsetof(VirtualRegion, unknown_2c) == 0x2c);

// 000b4630: `bytes` more committed at the bottom (top false) or the top; its address, 0 when it does not fit.
D1_GAME_ABI uint64_t region_commit(VirtualRegion* region, uint64_t bytes, bool top);
// 000b4750: every field cleared (the reservation is left as it is).
D1_GAME_ABI void region_clear(VirtualRegion* region);
// 000b4780: the region set up and its range reserved; its base (0: none).
D1_GAME_ABI uint64_t region_reserve(uint32_t type, uint64_t size, const char* name, VirtualRegion* region);
// 01279200: `bytes` rounded up to 16 KiB pages of their own (the first argument is not read); 0: none.
D1_GAME_ABI void* page_alloc(void* context, uint64_t bytes);
// 01279290: the pages at `p` released (the first argument is not read).
D1_GAME_ABI void page_free(void* context, void* p);

}  // namespace d1::engine
