// The probe for verify_virtual_region.py: the reconstructions of region_commit (000b4630), region_clear
// (000b4750), region_reserve (000b4780), page_alloc (01279200) and page_free (01279290), in
// engine/memory/virtual_region.cpp, and their enhanced overrides; a stand-in for the console kernel calls
// they make (its answers drawn from the case's seed, every call logged), and for the PC memory functions
// the enhanced overrides call (logged the same way).
#include <cstdint>
#include <cstring>

#include "engine/memory/virtual_region.h"

using d1::engine::VirtualRegion;

namespace d1::engine {
D1_GAME_ABI uint64_t region_commit_enhanced(VirtualRegion*, uint64_t, bool);
D1_GAME_ABI uint64_t region_reserve_enhanced(uint32_t, uint64_t, const char*, VirtualRegion*);
D1_GAME_ABI void* page_alloc_enhanced(void*, uint64_t);
D1_GAME_ABI void page_free_enhanced(void*, void*);
}  // namespace d1::engine

namespace {
uint64_t g_seed, g_log;
bool g_succeed;  // (every kernel call succeeds: the enhanced comparisons)
uint64_t next() { return g_seed = g_seed * 6364136223846793005ull + 1442695040888963407ull, g_seed >> 11; }
void log(uint64_t v) { g_log = (g_log ^ v) * 0x100000001B3ull; }
int32_t result() { return g_succeed || next() % 4 ? 0 : int32_t(0x8002000C); }
alignas(16) VirtualRegion g_region;
}  // namespace

// the console kernel (the executable's import stubs are patched to these)
D1_GAME_ABI uint64_t k_dmsize() { log(1); return 0x120000000ull + (next() & 0xFFFF0000ull); }
D1_GAME_ABI int32_t k_alloc(int64_t start, uint64_t end, uint64_t len, uint64_t align, int type, int64_t* phys) {
    log(2), log(start), log(end), log(len), log(align), log(uint64_t(type));
    const int32_t r = result();
    if (!r) *phys = int64_t(next() & ~0xFFFFull);
    return r;
}
D1_GAME_ABI int32_t k_map(uint64_t* addr, uint64_t len, int prot, int flags, int64_t phys, uint64_t align) {
    log(3), log(*addr), log(len), log(uint64_t(prot)), log(uint64_t(flags)), log(uint64_t(phys)), log(align);
    const int32_t r = result();
    if (!r && !*addr) *addr = 0x500000000ull + (next() & 0xFFFFC000ull);
    return r;
}
D1_GAME_ABI int32_t k_name(uint64_t addr, uint64_t len, const char* name) { log(4), log(addr), log(len), log(uint64_t(name)); return 0; }
D1_GAME_ABI int32_t k_reserve(uint64_t* addr, uint64_t len, int flags, uint64_t align) {
    log(5), log(*addr), log(len), log(uint64_t(flags)), log(align);
    const int32_t r = result();
    if (!r) *addr = 0x700000000ull + (next() & 0xFFFF0000ull);
    return r;
}
D1_GAME_ABI int32_t k_query(void* p, int flags, void* info, uint64_t size) {
    log(6), log(uint64_t(p)), log(uint64_t(flags)), log(size);
    const int32_t r = result();
    if (!r) {
        const uint64_t q[3] = {next(), next(), next()};
        std::memcpy(info, q, sizeof q);
    }
    return r;
}
D1_GAME_ABI int32_t k_release(uint64_t off, uint64_t len) { log(7), log(off), log(len); return 0; }

// the PC's memory (host_memory.h), for the enhanced overrides
namespace d1 {
uint64_t native_memory_reserve(uint64_t size, uint64_t align) { log(8), log(size), log(align); return 0x700000000ull + (next() & 0xFFFF0000ull); }
bool native_memory_commit(uint64_t address, uint64_t size, const char* name) { log(9), log(address), log(size), log(uint64_t(name)); return true; }
void* native_memory_alloc(uint64_t size, uint64_t align, const char*) { log(10), log(size), log(align); return reinterpret_cast<void*>(0x500000000ull + (next() & 0xFFFFC000ull)); }
bool native_memory_free(void* p) { log(11), log(uint64_t(p)); return true; }
}  // namespace d1

extern "C" {
uint64_t probe_fn(int i) {
    const void* f[] = {(void*)&k_dmsize, (void*)&k_alloc, (void*)&k_map, (void*)&k_name, (void*)&k_reserve, (void*)&k_query, (void*)&k_release};
    return uint64_t(f[i]);
}
uint64_t probe_region() { return uint64_t(&g_region); }
uint64_t probe_log() { return g_log; }
// A case: the seed for the kernel's answers, and the region filled at random (its cursors and size small
// enough for some commits to fit).
void probe_case(uint64_t seed, bool succeed) {
    g_seed = seed, g_log = 0, g_succeed = succeed;
    g_region.low_committed = (next() % 64) << 14, g_region.high_committed = (next() % 64) << 14;
    g_region.size = (next() % 160) << 14, g_region.base = next() % 8 ? 0x700000000ull + (next() & 0xFFFF0000ull) : 0;
    g_region.name = reinterpret_cast<const char*>(0x1000 + (next() & 0xFFF));
    g_region.type = uint32_t(next() % 3), g_region.unknown_2c = next() % 6 == 0;
    std::memset(g_region.unknown_2d, 0x5A, 3);
}
uint64_t recon(int which, uint64_t a, uint64_t b, uint64_t c) {
    using namespace d1::engine;
    switch (which) {
    case 0: return region_commit(&g_region, a, b & 1);
    case 1: return region_clear(&g_region), 0;
    case 2: return region_reserve(uint32_t(a), b, reinterpret_cast<const char*>(c), &g_region);
    case 3: return uint64_t(page_alloc(nullptr, a));
    case 4: return page_free(nullptr, reinterpret_cast<void*>(a)), 0;
    case 5: return region_commit_enhanced(&g_region, a, b & 1);
    case 6: return region_reserve_enhanced(uint32_t(a), b, reinterpret_cast<const char*>(c), &g_region);
    case 7: return uint64_t(page_alloc_enhanced(nullptr, a));
    case 8: return page_free_enhanced(nullptr, reinterpret_cast<void*>(a)), 0;
    }
    return 0;
}
}
