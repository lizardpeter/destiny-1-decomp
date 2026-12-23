// The probe for verify_havok_base.py: external_libraries/havok/base.cpp and its overrides (P0112), against the original on the
// same random objects. The library's helpers, its heap and lists' memory, and the console's mutex are stand-ins that log each
// call; a breakpoint is logged and passed. The overrides must do the same, with the PC's mutex destroyed for the console's.
#include <csignal>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <iterator>
#include <string>

#include <x86intrin.h>

#include "external_libraries/havok/platform.h"
#include "host_sync.h"
#include "os.h"

using d1::image_global;

namespace {
uint64_t g_seed;
uint64_t rnd() {
    uint64_t z = g_seed += 0x9e3779b97f4a7c15ull;
    z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ull;
    z = (z ^ (z >> 27)) * 0x94d049bb133111ebull;
    return z ^ (z >> 31);
}
uint64_t pick(uint64_t n) { return rnd() % n; }
std::string g_log, g_report;
alignas(16) uint8_t g_object[0x1600], g_data[0x400], g_lists[8 * 0x10], g_pools[8 * 0x70];
long place(const void* p) {  // (an address of the probe's, the same in every run)
    const auto* b = static_cast<const uint8_t*>(p);
    return b >= g_object && b < std::end(g_object) ? b - g_object : b >= g_pools && b < std::end(g_pools) ? 0x10000 + (b - g_pools) : long(reinterpret_cast<uintptr_t>(p));
}
__attribute__((format(printf, 1, 2))) void say(const char* f, ...) {
    char b[0x300];
    va_list ap;
    va_start(ap, f);
    vsnprintf(b, sizeof b, f, ap);
    va_end(ap);
    g_log += b;
    g_log += '\n';
}
bool g_mutex_fails;
D1_GAME_ABI int32_t k_mutex_end(void** m) {
    say("mutex end %lx %p", place(m), *m);
    if (g_mutex_fails) return 16;
    *m = nullptr;
    return 0;
}
D1_GAME_ABI int32_t k_printf(const char* f, const char* a, int32_t line, const char* b) { say("printf '%s' '%s' %d '%s'", f, a, line, b); return 0; }
D1_GAME_ABI void k_perror(const char* s) { say("perror '%s'", s); }
D1_GAME_ABI void h_pool_end(uint8_t* p) { say("pool end %lx", place(p)); }
D1_GAME_ABI void h_object_end(uint8_t* p) { say("object end %lx: %llx", place(p), *reinterpret_cast<unsigned long long*>(p)); }
D1_GAME_ABI void h_semaphore_end(void* s) { say("semaphore end %p", s); }
D1_GAME_ABI void heap_free(void*, void* p, int32_t n) { say("give %p %d", p, n); }
D1_GAME_ABI void list_free(void* a, void* p, int32_t n) { say("list give %d %p %d", a == &image_global<uint8_t>(0x0291f0a0), p, n); }
const void* const g_heap_calls[] = {nullptr, nullptr, nullptr, (void*)&heap_free};
const void* const g_list_calls[] = {nullptr, nullptr, nullptr, nullptr, nullptr, (void*)&list_free};
const void* const* g_heap = g_heap_calls;
uint8_t g_router[0x80];
void* g_router_slot = g_router;

constexpr uint32_t kAddresses[] = {0x00c35430, 0x00c388e0, 0x00c38950, 0x00c3bd20};
using End = D1_GAME_ABI void(uint8_t*);
void prepare(int which, uint64_t seed) {
    g_seed = seed;
    g_log.clear();
    const auto at = [](size_t o, auto v) { std::memcpy(g_object + o, &v, sizeof v); };
    for (size_t i = 0; i < sizeof g_object; i += 8) at(i, rnd());
    for (auto& b : g_data) b = uint8_t(rnd());
    for (auto& b : g_lists) b = uint8_t(rnd());
    const auto capacity = [] { return pick(3) ? int32_t(pick(100)) : pick(2) ? INT32_MIN : int32_t(rnd()); };
    if (which == 0) {
        at(0x348, int32_t(pick(5) ? pick(41) : -int(pick(3))));
        for (size_t o = 0x200; o < 0x348; o += 8) at(o, pick(3) ? g_pools + 0x70 * pick(8) : nullptr);
        at(0x350, g_pools + 0x70 * pick(9));
    } else if (which == 3) {
        at(0x10, pick(5) ? g_data : nullptr);
        for (size_t o = 0x2d8; o >= 0x20; o -= 0x18) {
            const int32_t n = pick(3) ? int32_t(pick(2) * pick(300)) : int32_t(rnd());
            std::memcpy(g_data + o, &n, 4);
        }
        at(0x80, uint8_t(pick(4) ? pick(3) : 0));
        for (size_t o = 0x88; o < 0xb0; o += 8) if (pick(3) == 0) at(o, uint64_t(0));
        at(0x44c, capacity());
        at(0x70, g_lists);
        at(0x78, int32_t(pick(5) ? pick(9) : -int(pick(5))));
        at(0x7c, capacity());
        for (size_t i = 0; i < 8; ++i) { const int32_t n = capacity(); std::memcpy(g_lists + 16 * i + 12, &n, 4); }
    }
}
uint64_t sum(const void* p, size_t n) {
    uint64_t h = 0xcbf29ce484222325ull;
    for (size_t i = 0; i < n; ++i) h = (h ^ static_cast<const uint8_t*>(p)[i]) * 0x100000001B3ull;
    return h;
}
std::string run(End* f, int which, uint64_t seed) {
    prepare(which, seed);
    f(g_object);
    say("object %llx, queues %llx, lists %llx", (unsigned long long)sum(g_object, sizeof g_object), (unsigned long long)sum(g_data, sizeof g_data),
        (unsigned long long)sum(g_lists, sizeof g_lists));
    return g_log;
}
const void* found(uint32_t va, bool enhanced) {
    for (auto* x = d1::reconstructed_functions(); x; x = x->next)
        if (x->va == va && x->enhanced == enhanced) return x->fn;
    return nullptr;
}
}  // namespace

namespace d1 {
void* guest_thread_pointer() { void* p; __asm__("mov %%fs:0,%0" : "=r"(p)); return p; }
void host_mutex_destroy(HostMutex** m) { k_mutex_end(reinterpret_cast<void**>(m)); }
namespace os {
uint64_t clock_ticks() { return 0x123456789abcdefull; }
uint64_t clock_frequency() { return 3700000001ull; }
}
}  // namespace d1

extern "C" {
void probe_setup() {
    const std::pair<uint32_t, void*> patched[] = {
        {0x012aaa70, (void*)&k_mutex_end}, {0x012aab90, (void*)&k_printf}, {0x012ab4e0, (void*)&k_perror}, {0x00c3f030, (void*)&h_pool_end},
        {0x00c2ef00, (void*)&h_object_end}, {0x00c40a20, (void*)&h_semaphore_end}};
    for (const auto& [va, f] : patched) {
        uint8_t code[12] = {0x48, 0xb8, 0, 0, 0, 0, 0, 0, 0, 0, 0xff, 0xe0};
        std::memcpy(code + 2, &f, 8);
        std::memcpy(&image_global<uint8_t>(va), code, 12);
    }
    image_global<int64_t>(0x01a1f268) = reinterpret_cast<uint8_t*>(&g_router_slot) - static_cast<uint8_t*>(d1::guest_thread_pointer());
    *reinterpret_cast<const void**>(g_router + 0x58) = &g_heap;
    image_global<const void*>(0x0291f0a0) = g_list_calls;
}
// 0, or the case's number + 1 with the report set.
uint64_t probe_ends(int which, uint64_t cases) {
    const auto before = std::signal(SIGTRAP, [](int) { say("breakpoint"); });
    uint64_t bad = 0;
    for (uint64_t i = 0; i < cases && !bad; ++i) {
        const uint64_t seed = (uint64_t(which) << 32 | i) * 0x2545f4914f6cdd1dull;
        g_mutex_fails = i % 4 == 0;
        const std::string a = run(d1::game_function<End>(kAddresses[which]), which, seed), b = run((End*)found(kAddresses[which], false), which, seed);
        if (a != b) g_report = "original:\n" + a + "reconstruction:\n" + b, bad = i + 1;
        if (g_mutex_fails || bad) continue;
        const std::string c = run((End*)found(kAddresses[which], true), which, seed);
        if (a != c) g_report = "original:\n" + a + "override:\n" + c, bad = i + 1;
    }
    std::signal(SIGTRAP, before);
    return bad;
}
int probe_clock() {
    using Clock = D1_GAME_ABI uint64_t();
    auto* const theirs = d1::game_function<Clock>(0x00c390c0);
    auto* const ours = (Clock*)found(0x00c390c0, false);
    for (int i = 0; i < 1000; ++i) {
        const uint64_t a = __rdtsc(), b = theirs(), c = ours(), d = theirs(), e = __rdtsc();
        if (!(a <= b && b <= c && c <= d && d <= e)) return 1;
    }
    if (d1::game_function<Clock>(0x00c390d0)() != ((Clock*)found(0x00c390d0, false))()) return 2;
    if (((Clock*)found(0x00c390c0, true))() != d1::os::clock_ticks()) return 3;
    return ((Clock*)found(0x00c390d0, true))() == d1::os::clock_frequency() ? 0 : 4;
}
const char* probe_report() { return g_report.c_str(); }
}
