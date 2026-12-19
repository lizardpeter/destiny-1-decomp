// The engine's virtual-range regions and page allocator (include/engine/memory/virtual_region.h), as the
// console build does them: the range reserved with sceKernelReserveVirtualRange, each commit a direct
// memory allocation mapped at its place, the pages a direct memory allocation mapped anywhere.
// B0210: region_commit returns the address and moves its cursor even when the mapping fails.
// The file path is a proposal (docs/source-tree.md); the names are made up (records/names.tsv).
#include "engine/memory/virtual_region.h"

namespace d1::engine {
namespace {
// the console's kernel, through the executable's import stubs
uint64_t direct_memory_size() { return game_function<D1_GAME_ABI uint64_t()>(0x012aa880)(); }
int32_t allocate_direct(int64_t start, uint64_t end, uint64_t len, uint64_t align, int type, int64_t* phys) {
    return game_function<D1_GAME_ABI int32_t(int64_t, uint64_t, uint64_t, uint64_t, int, int64_t*)>(0x012aa890)(start, end, len, align, type, phys);
}
int32_t map_direct(uint64_t* addr, uint64_t len, int prot, int flags, int64_t phys, uint64_t align) {
    return game_function<D1_GAME_ABI int32_t(uint64_t*, uint64_t, int, int, int64_t, uint64_t)>(0x012aa8a0)(addr, len, prot, flags, phys, align);
}
void name_range(uint64_t addr, uint64_t len, const char* name) {
    game_function<D1_GAME_ABI int32_t(uint64_t, uint64_t, const char*)>(0x012ab140)(addr, len, name);
}
}  // namespace

D1_GAME_ABI uint64_t region_commit(VirtualRegion* r, uint64_t bytes, bool top) {
    uint64_t offset = r->low_committed;
    if (int64_t(offset + bytes + r->high_committed) > int64_t(r->size) || r->unknown_2c) return 0;
    const uint64_t base = r->base;
    if (top) offset = r->size - (r->high_committed + bytes);
    uint64_t at = 0;
    int64_t phys;
    if (allocate_direct(0, direct_memory_size(), bytes, 0x10000, r->type == 1 ? 3 : 0, &phys) == 0) {
        at = offset + base;
        name_range(at, bytes, r->name);
        map_direct(&at, bytes, 0x33, 0x10, phys, 0);  // (B0210: its result is not looked at)
    }
    if (!at) return 0;
    if (top) r->high_committed += bytes;
    else r->low_committed += bytes;
    return at;
}
D1_FAITHFUL(000b4630, region_commit);

D1_GAME_ABI void region_clear(VirtualRegion* r) {
    r->unknown_2c = 0;
    r->name = nullptr, r->base = 0, r->size = 0, r->high_committed = 0, r->low_committed = 0;
}
D1_FAITHFUL(000b4750, region_clear);

D1_GAME_ABI uint64_t region_reserve(uint32_t type, uint64_t size, const char* name, VirtualRegion* r) {
    r->high_committed = 0, r->low_committed = 0;
    r->size = size, r->name = name, r->type = type;
    const uint64_t len = (size + 0xFFFF) & ~uint64_t(0xFFFF);
    r->unknown_2c = 0;
    uint64_t at = 0;
    if (game_function<D1_GAME_ABI int32_t(uint64_t*, uint64_t, int, uint64_t)>(0x012ab150)(&at, len, 0, 0x10000) != 0) {
        r->base = 0;
        return 0;
    }
    name_range(at, len, name);
    r->base = at;
    return at;
}
D1_FAITHFUL(000b4780, region_reserve);

D1_GAME_ABI void* page_alloc(void*, uint64_t bytes) {
    int64_t phys = 0;
    const uint64_t size = direct_memory_size();
    bytes = (bytes + 0x3FFF) & ~uint64_t(0x3FFF);
    if (allocate_direct(0, size, bytes, 0x4000, 0, &phys) != 0) return nullptr;
    uint64_t at = 0;
    return map_direct(&at, bytes, 3, 0, phys, 0x4000) == 0 ? reinterpret_cast<void*>(at) : nullptr;
}
D1_FAITHFUL(01279200, page_alloc);

D1_GAME_ABI void page_free(void*, void* p) {
    struct { uint64_t start, end, offset; uint8_t rest[0x30]; } info{};  // (sceKernelVirtualQuery's 0x48 bytes)
    if (game_function<D1_GAME_ABI int32_t(void*, int, void*, uint64_t)>(0x012aab60)(p, 0, &info, 0x48) == 0)
        game_function<D1_GAME_ABI int32_t(uint64_t, uint64_t)>(0x012aa8d0)(info.offset, info.end - info.start);
}
D1_FAITHFUL(01279290, page_free);

}  // namespace d1::engine
