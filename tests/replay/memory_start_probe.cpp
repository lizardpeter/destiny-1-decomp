// The probe for verify_memory_start.py: engine/memory/memory_start.cpp and the enhanced overrides (P0119). Every callee is a
// stand-in that logs what it is given; the globals are compared after each run.
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>

#include "engine/memory/memory_start.h"
#include "host_sync.h"

using namespace d1;
using namespace d1::engine;
#define ABI D1_GAME_ABI

namespace {
uint64_t g_seed;
uint64_t next() { return g_seed = g_seed * 6364136223846793005ull + 1442695040888963407ull, g_seed >> 11; }
std::string g_log, g_first;
void put(const char* f, ...) {
    char b[512];
    va_list a;
    va_start(a, f), std::vsnprintf(b, sizeof b, f, a), va_end(a);
    g_log += b, g_log += '\n';
}
using ull = unsigned long long;
ull image(const void* p) { return reinterpret_cast<uint64_t>(p) - kImageBase; }
constexpr uint64_t kLow = 0x01af9cc0, kHigh = 0x01afa528;  // every global these functions write, but the block table
ull state() {
    uint64_t h = 0;
    for (const uint8_t* p = &image_global<uint8_t>(kLow); p != &image_global<uint8_t>(kHigh); ++p) h = (h ^ *p) * 0x100000001B3ull;
    return h;
}
ABI uint8_t s_nothing() { return put("start"), uint8_t(next()); }
ABI void s_room(MemorySizes* s, uint64_t* a, uint64_t* b) {
    put("room %llx %llx %llx, %llx", image(s), ull(*a), ull(*b), state());
    if (next() % 5) *a = next() & 0xffffffff, *b = next() & 0xffffffff;
}
ABI void* s_memset(void* p, int32_t v, uint64_t n) { return put("clear %llx %x %llx", image(p), v, ull(n)), std::memset(p, v, n); }
ABI void s_pool(int32_t i, uint32_t a, uint64_t b, uint64_t c, uint32_t d) { put("pool %d %x %llx %llx %x, %llx", i, a, ull(b), ull(c), d, state()); }
ABI void s_heap(uint64_t n) {
    put("main heap %llx", ull(n));
    if (next() % 4 == 0) image_global<MemorySizes>(kMemorySizes).sizes[kScratchHeap] = next() % 2;
}
ABI void s_scratch(uint64_t n) { put("scratch heap %llx", ull(n)); }
ABI void s_table(void* t, uint64_t a, uint32_t b, uint32_t c, void* d, void* e) { put("table %llx %llx %x %x %llx %llx", image(t), ull(a), b, c, image(d), image(e)); }
ABI void s_counts() { put("counts, %llx", state()); }
ABI void s_heap_memory(void* h, uint64_t n, const char* name) { put("heap memory %llx %llx '%s', %llx", image(h), ull(n), name, state()); }
ABI bool s_exists(void* h) { return put("exists %llx, %llx", image(h), state()), next() % 3 != 0; }
ABI uint64_t s_left(void* h) { return put("left %llx", image(h)), next(); }
ABI uint64_t s_tidy(int32_t i) { return put("tidy %d", i), next(); }
template <int I>
ABI void s_told(int32_t when) {
    put("told %d %d", I, when);
    if (next() % 9 == 0) image_global<TidyListeners>(kTidyListeners).count = 2;
}
uint64_t g_mutex;
void made(uint64_t* slot, const char* name) { put("mutex %llx '%s'", image(slot), name), *slot = g_mutex; }
ABI int32_t s_mutex_init(uint64_t* slot, const void* attributes, const char* name) {
    if (attributes) put("attributes");
    return made(slot, name), 0;
}
ABI int32_t s_lock(uint64_t* slot) { return put("lock %llx", ull(*slot)), 0; }
ABI int32_t s_unlock(uint64_t* slot) { return put("unlock %llx", ull(*slot)), 0; }

const struct { uint32_t va; void* fn; } kPatches[] = {
    {0x14d0, (void*)s_nothing}, {0xd3310, (void*)s_room}, {0x12aa980, (void*)s_memset}, {0xb3c30, (void*)s_pool}, {0x76d30, (void*)s_table},
    {0xb4600, (void*)s_counts}, {0xb4f30, (void*)s_heap_memory}, {0xb4f80, (void*)s_exists}, {0xb4f90, (void*)s_left}, {0xb4030, (void*)s_tidy},
    {0x12ab130, (void*)s_mutex_init}, {0x12ab110, (void*)s_lock}, {0x12ab120, (void*)s_unlock}};

void run(int which, uint64_t seed, void* f) {
    g_seed = seed * 0x9E3779B97F4A7C15ull + uint64_t(which);
    for (int i = 0; i < 8; ++i) next();
    g_log.clear(), g_mutex = next();
    for (uint8_t* p = &image_global<uint8_t>(kLow); p != &image_global<uint8_t>(kHigh); ++p) *p = uint8_t(next() >> 5);
    image_global<uint8_t>(kMemoryReady) = next() % 8 ? 0 : 1;
    auto& l = image_global<TidyListeners>(kTidyListeners);
    l.count = int32_t(next() % 5) - 1;
    const TidyListeners::Listener told[] = {s_told<0>, s_told<1>, s_told<2>};
    std::memcpy(static_cast<void*>(l.told), told, sizeof told);
    MemorySizes sizes;
    for (size_t i = 0; i < sizeof sizes; ++i) reinterpret_cast<uint8_t*>(&sizes)[i] = uint8_t(next() >> 5);
    sizes.fixed = next() % 2 ? 0 : uint8_t(next());
    for (uint64_t& s : sizes.sizes) s = next() % 4 ? s & 0xffffffff : 0;
    if (which == 0) reinterpret_cast<ABI void (*)(const MemorySizes*)>(f)(next() % 5 ? &sizes : nullptr);
    else if (which == 3) put("= %x", reinterpret_cast<ABI uint8_t (*)()>(f)());
    else reinterpret_cast<ABI void (*)(uint64_t)>(f)(next());
    put("globals %llx", state());
}
}  // namespace

namespace d1 {
HostMutex* host_mutex_create(HostMutexKind kind, const char* name) {
    if (kind != kMutexChecked) put("kind %d", kind);
    g_log += "made '", g_log += name, g_log += "'\n";
    return reinterpret_cast<HostMutex*>(g_mutex);
}
HostMutex* host_mutex_at(HostMutex** slot) { return *slot; }
int host_mutex_lock(HostMutex* m) { return put("lock %llx", ull(reinterpret_cast<uint64_t>(m))), 0; }
int host_mutex_unlock(HostMutex* m) { return put("unlock %llx", ull(reinterpret_cast<uint64_t>(m))), 0; }
namespace engine {
ABI void memory_start_enhanced(const MemorySizes*);
ABI void main_heap_make_enhanced(uint64_t);
ABI void scratch_heap_make_enhanced(uint64_t);
ABI uint8_t memory_tidy_enhanced();
}  // namespace engine
}  // namespace d1

extern "C" {
uint32_t probe_patch(int i, uint64_t* fn) {
    if (i >= int(sizeof kPatches / sizeof *kPatches)) return 0;
    return *fn = reinterpret_cast<uint64_t>(kPatches[i].fn), kPatches[i].va;
}
// (the heaps' makers are callees of the first function and functions under test themselves)
uint64_t probe_heap_hook(int i) { return i ? reinterpret_cast<uint64_t>(s_scratch) : reinterpret_cast<uint64_t>(s_heap); }
int probe_case(uint64_t original, int which, int side, uint64_t seed) {
    static void* const ours[] = {(void*)memory_start, (void*)main_heap_make, (void*)scratch_heap_make, (void*)memory_tidy,
                                 (void*)memory_start_enhanced, (void*)main_heap_make_enhanced, (void*)scratch_heap_make_enhanced, (void*)memory_tidy_enhanced};
    run(which, seed, reinterpret_cast<void*>(original)), g_first = g_log;
    run(which, seed, ours[which + 4 * side]);
    return g_first != g_log;
}
const char* probe_log(int first) { return (first ? g_first : g_log).c_str(); }
}
