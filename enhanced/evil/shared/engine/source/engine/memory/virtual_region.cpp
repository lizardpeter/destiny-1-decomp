// P0063: the engine's virtual-range regions and page allocator on the PC's own memory: the range a host
// reservation, each commit host memory committed at its place, the pages a host allocation, freed when
// released (the console's direct memory, its physical offsets and its mappings do not exist). Every region
// type is the same: GPU-visible memory is the renderer's (Vulkan), filled from these at the engine's own
// load and bind calls. A commit that fails returns 0 and moves nothing (B0210 fixed).
#include "engine/memory/virtual_region.h"

#include "host_memory.h"

namespace d1::engine {

D1_GAME_ABI uint64_t region_commit_enhanced(VirtualRegion* r, uint64_t bytes, bool top) {
    uint64_t offset = r->low_committed;
    if (int64_t(offset + bytes + r->high_committed) > int64_t(r->size) || r->unknown_2c || !r->base) return 0;
    if (top) offset = r->size - (r->high_committed + bytes);
    const uint64_t at = r->base + offset;
    if (!native_memory_commit(at, bytes, r->name)) return 0;
    if (top) r->high_committed += bytes;
    else r->low_committed += bytes;
    return at;
}
D1_ENHANCED(000b4630, region_commit_enhanced);

D1_GAME_ABI uint64_t region_reserve_enhanced(uint32_t type, uint64_t size, const char* name, VirtualRegion* r) {
    r->high_committed = 0, r->low_committed = 0;
    r->size = size, r->name = name, r->type = type;
    r->unknown_2c = 0;
    r->base = native_memory_reserve((size + 0xFFFF) & ~uint64_t(0xFFFF), 0x10000);
    return r->base;
}
D1_ENHANCED(000b4780, region_reserve_enhanced);

D1_GAME_ABI void* page_alloc_enhanced(void*, uint64_t bytes) {
    return native_memory_alloc((bytes + 0x3FFF) & ~uint64_t(0x3FFF), 0x4000, "pages");
}
D1_ENHANCED(01279200, page_alloc_enhanced);

D1_GAME_ABI void page_free_enhanced(void*, void* p) { native_memory_free(p); }
D1_ENHANCED(01279290, page_free_enhanced);

}  // namespace d1::engine
