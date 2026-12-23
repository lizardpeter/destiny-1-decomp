// The host memory the port hands to the engine and what the renderer asks of it, and the stack guard the original code checks.
#include <dirent.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>
#include <x86intrin.h>

#include "os.h"
#if D1_WINDOWS
#include "posix_win.h"
#else
#include <sys/resource.h>
#endif

#include <atomic>
#include <cstring>
#include <cstdlib>
#include <map>
#include <iterator>
#include <vector>
#include <set>
#include <string_view>
#include <mutex>

#include "hle.h"
#include "host_memory.h"
#include "native_mapping_contract.h"
#include "native_asset_region.h"
#include "pc_mount_adapter.h"
#include "runtime.h"
#include "region_extent_cache.h"

namespace d1 {

// Whether the game's folder and the data folder can be used together (pc_paths.h); the file device opens them later.
bool init_pc_filesystem() {
    try {
        pc_io::Paths(rt().app0, rt().data_root);
        return true;
    } catch (const std::exception& e) {
        log("native filesystem initialization failed: %s", e.what());
        return false;
    }
}

// ------------------------------------------------------------------ memory
// The console's direct memory does not exist here: the executable's callers of the direct-memory, virtual-range
// and memory-query calls are replaced (P0063, P0066, P0072) and those imports retired (runtime.cpp). What is
// left is the mapping table the renderer tracks.
static std::mutex g_mem_mutex;
struct Region { uint64_t size; int prot; char name[32]; uint64_t identity = 0; };
static std::map<uint64_t, Region> g_regions;  // start -> region
static std::atomic<uint64_t> g_regions_gen{1};
constexpr uint64_t kFirstVa = 0x400000000ull;
static uint64_t g_va_next = kFirstVa;
static std::map<uint64_t, uint64_t> g_va_free;  // address ranges given back below g_va_next, apart from each other
// The PC's own reservations (native_memory_reserve): only these are committed by native_memory_commit,
// and nothing else may be mapped over them.
static std::map<uint64_t,uint64_t> g_native_asset_reservations;

static int host_prot(int p) {
    int h = 0;
    if (p & 1) h |= os::kRead;
    if (p & 2) h |= os::kWrite;
    if (p & 4) h |= os::kExec;
    if (p & 0x30) h |= os::kRead | os::kWrite;  // GPU read/write: CPU view must stay accessible
    return h;
}

// Address space for a mapping: a range given back, else the next one. (Only ever going on, the game's 16 GiB up to its
// executable would run out in a long session.)
static uint64_t pick_va(uint64_t len, uint64_t align) {
    const uint64_t g = os::granularity();
    align = std::max<uint64_t>(align, g);
    len = (len + g - 1) & ~(g - 1);
    for (auto it = g_va_free.begin(); it != g_va_free.end(); ++it) {
        const uint64_t start = it->first, end = start + it->second, a = (start + align - 1) & ~(align - 1);
        if (a >= end || end - a < len) continue;
        g_va_free.erase(it);
        if (a > start) g_va_free.emplace(start, a - start);
        if (a + len < end) g_va_free.emplace(a + len, end - a - len);
        return a;
    }
    const uint64_t a = (g_va_next + align - 1) & ~(align - 1);
    g_va_next = a + len;
    return a;
}
static void give_back_va(uint64_t a, uint64_t len) {
    const uint64_t g = os::granularity();
    len = (len + g - 1) & ~(g - 1);
    if (a < kFirstVa || a + len > g_va_next) return;  // (the host's choice)
    auto next = g_va_free.lower_bound(a);
    if (next != g_va_free.end() && next->first == a + len) len += next->second, next = g_va_free.erase(next);
    if (next != g_va_free.begin() && std::prev(next)->first + std::prev(next)->second == a) std::prev(next)->second += len;
    else g_va_free.emplace(a, len);
}

// The PC's own memory, for the engine's memory functions (enhanced/.../engine/memory): a reservation,
// commits inside one, and allocations of their own; each committed range is in the mapping table.
static void track(uint64_t address, uint64_t size, const char* name) {
    Region r{size, 0x33, {}};
    std::strncpy(r.name, name ? name : "native", sizeof r.name - 1);
    r.identity = g_regions_gen.fetch_add(1, std::memory_order_release) + 1;
    g_regions.emplace(address, r);
}
uint64_t native_memory_reserve(uint64_t size, uint64_t align) {
    if (!size || size >= asset_region::address_limit) return 0;
    std::lock_guard lk(g_mem_mutex);
    const uint64_t va = pick_va(size, std::max<uint64_t>(align, asset_region::alignment));
    if (!va || va >= asset_region::address_limit || size > asset_region::address_limit - va) return 0;
    void* p = os::reserve(va, size, false);
    if (!p) return 0;
    if (uint64_t(p) != va) { os::release(p, size); return 0; }
    g_native_asset_reservations.emplace(va, size);
    return va;
}
bool native_memory_commit(uint64_t address, uint64_t size, const char* name) {
    if (!size || ((address | size) & (os::granularity() - 1))) return false;  // (whole host allocation units)
    std::lock_guard lk(g_mem_mutex);
    auto res = g_native_asset_reservations.upper_bound(address);
    if (res == g_native_asset_reservations.begin()) return false;
    --res;
    if (!mapping_contains(res->first, res->second, address, size)) return false;
    // never over a committed range
    auto next = g_regions.lower_bound(address);
    if (next != g_regions.end() && asset_region::overlaps(address, size, next->first, next->second.size)) return false;
    if (next != g_regions.begin() && asset_region::overlaps(address, size, std::prev(next)->first, std::prev(next)->second.size)) return false;
    if (uint64_t(os::alloc(address, size, os::kRead | os::kWrite, true)) != address) return false;
    track(address, size, name);
    return true;
}
void* native_memory_alloc(uint64_t size, uint64_t align, const char* name) {
    if (!size) return nullptr;
    std::lock_guard lk(g_mem_mutex);
    const uint64_t va = pick_va(size, align);
    // (never in place of something: where the place is taken, as by the executable, the host chooses another)
    void* p = os::alloc(va, size, os::kRead | os::kWrite, false);
    if (!p) return give_back_va(va, size), nullptr;
    if (align && uint64_t(p) % align) return os::release(p, size), nullptr;
    track(uint64_t(p), size, name);
    return p;
}
bool native_readable(const void* p, uint64_t size) { return os::readable(p, size); }
uint64_t native_committed_bytes() { return os::committed_bytes(); }
uint64_t native_module_bytes() {
    uint64_t n = 0;
    const auto& mods = rt().modules;
    for (size_t i = 1; i < mods.size(); ++i) n += mods[i].size;  // (the first is the executable)
    return n;
}
bool native_memory_free(void* p) {
    std::lock_guard lk(g_mem_mutex);
    const auto it = g_regions.find(uint64_t(p));
    if (!p || it == g_regions.end()) return false;
    const uint64_t size = it->second.size;
    g_regions.erase(it);
    g_regions_gen.fetch_add(1, std::memory_order_release);
    if (!os::release(p, size)) return false;
    give_back_va(uint64_t(p), size);
    return true;
}


static const std::pair<const uint64_t, Region>* region_of(uint64_t a) {
    auto it = g_regions.upper_bound(a);
    if (it == g_regions.begin()) return nullptr;
    --it;
    return mapping_contains(it->first,it->second.size,a,1) ? &*it : nullptr;
}

// Every guest mapping the GPU has been told about (late renderer attach replays them).
void for_each_guest_region(void (*fn)(uint64_t addr, uint64_t size)) {
    std::vector<std::pair<uint64_t, uint64_t>> v;
    {
        std::lock_guard lk(g_mem_mutex);
        for (auto& [a, r] : g_regions) v.emplace_back(a, r.size);
    }
    for (auto& [a, n] : v) fn(a, n);
}

// Permanent native CPU allocation arenas are host mappings too, but are
// not PS4 direct-memory allocations and must not enter GPU write tracking.
void register_native_host_region(uint64_t base, uint64_t size) {
    if (!base || !size || size > UINT64_MAX - base) return;
    std::lock_guard lk(g_mem_mutex);
    const uint64_t identity = g_regions_gen.fetch_add(1, std::memory_order_release) + 1;
    g_regions[base] = Region{size, 3, "native_arena", identity};
}

// A delayed GPU result belongs to the mapping that existed when it was
// recorded, not to a future allocation that happens to reuse that address.
// Lock only on the asynchronous result path, not on ordinary draw lookups.
uint64_t guest_mapping_identity(uint64_t addr, uint64_t size) {
    std::lock_guard lk(g_mem_mutex);
    const auto* r = region_of(addr);
    if (!r || !mapping_contains(r->first,r->second.size,addr,size)) return 0;
    return r->second.identity;
}
bool guest_write_current_mapping(uint64_t addr, uint64_t size, uint64_t identity,
                                 void (*write)(void*, void*), void* context) {
    if (!identity || !size || !write) return false;
    std::lock_guard lk(g_mem_mutex);
    const auto* r = region_of(addr);
    if (!r || !mapping_allows(r->first,r->second.size,r->second.identity,addr,size,identity,
                              host_prot(r->second.prot),os::kWrite)) return false;
    write(reinterpret_cast<void*>(addr), context);
    return true;
}

static bool readable_span_locked(uint64_t addr,MappingSpan& span){
    const auto* r=region_of(addr);
    if(!r||!(host_prot(r->second.prot)&os::kRead))return false;
    span={r->first,r->second.size,r->second.identity};
    return true;
}
bool guest_readable_range(uint64_t addr,uint64_t size){
    if(!size||size>UINT64_MAX-addr)return false;
    std::lock_guard lk(g_mem_mutex);
    while(size){
        MappingSpan r{};
        if(!readable_span_locked(addr,r)||!mapping_contains(r.base,r.size,addr,1))return false;
        const uint64_t n=std::min(size,r.size-(addr-r.base));
        addr+=n;size-=n;
    }
    return true;
}

uint64_t guest_region_extent(uint64_t addr) {
    static thread_local RegionExtentCache cache;
    return cache.lookup(addr, g_regions_gen, g_mem_mutex, g_regions);
}

// ------------------------------------------------------------------ the stack guard
static uint64_t g_stack_chk_guard = 0x2B992DDFA23249D6ull;
HLE_OBJ("__stack_chk_guard", g_stack_chk_guard)

[[noreturn]] static void ps4_stack_chk_fail() {
    log("__stack_chk_fail called from guest: stack corruption");
    _exit(134);
}
HLE("__stack_chk_fail", ps4_stack_chk_fail)

}  // namespace d1
