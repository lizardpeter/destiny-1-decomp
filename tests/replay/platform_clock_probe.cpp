// The probe for verify_platform_clock.py: engine/platform/clock.cpp's reconstructions of the engine's clocks
// and mutex wrappers (00068e50, 00068e80, 00069790, 000697a0, 00089bf0, 000f3030..000f30d0, 000b2a50 /
// 000b2a60) and their enhanced overrides, against the original. Stand-ins for the console kernel's calls
// (their answers from the case's seed, every call logged) and for the PC's (os.h, host_sync.h). As in the
// threading probe: every argument logged for the faithful side; what the call means for the enhanced side.
#include <cstdint>
#include <cstring>
#include <string>

#include "engine/platform/clock.h"
#include "host_sync.h"
#include "os.h"

using namespace d1::engine;
using d1::image_global;

namespace d1::engine {
D1_GAME_ABI void clock_frequency_init_enhanced();
D1_GAME_ABI uint64_t clock_ticks_enhanced();
D1_GAME_ABI uint64_t clock_frequency_enhanced();
D1_GAME_ABI uint64_t clock_ms_enhanced();
D1_GAME_ABI void wall_clock_us_enhanced(int64_t*);
D1_GAME_ABI void mutex_create_recursive_enhanced(uint64_t*);
D1_GAME_ABI int32_t mutex_destroy_enhanced(uint64_t*);
D1_GAME_ABI int32_t mutex_lock_enhanced(uint64_t*);
D1_GAME_ABI bool mutex_trylock_enhanced(uint64_t*);
D1_GAME_ABI int32_t mutex_unlock_enhanced(uint64_t*);
D1_GAME_ABI int32_t global_lock_enhanced();
D1_GAME_ABI int32_t global_unlock_enhanced();
D1_GAME_ABI int64_t wall_clock_s_enhanced();
D1_GAME_ABI uint32_t wall_clock_s32_enhanced();
D1_GAME_ABI int64_t wall_clock_file_time_enhanced();
}  // namespace d1::engine

namespace {
uint64_t g_seed, g_log, g_sem, g_ticks, g_freq, g_next;
int32_t g_attr_type;
int64_t g_sec, g_nsec;
bool g_succeed;
uint64_t next() { return g_seed = g_seed * 6364136223846793005ull + 1442695040888963407ull, g_seed >> 11; }
void L(uint64_t v) { g_log = (g_log ^ v) * 0x100000001B3ull; }
void S(uint64_t v) { g_sem = (g_sem ^ v) * 0x100000001B3ull; }
int32_t result() { return g_succeed || next() % 4 ? 0 : int32_t(0x80020000 | (next() % 90)); }
}  // namespace

D1_GAME_ABI uint64_t k_tsc_frequency() { L(1); return g_freq; }
D1_GAME_ABI uint64_t k_read_tsc() { L(2); return g_ticks; }
D1_GAME_ABI int32_t k_clock_gettime(int32_t id, int64_t* ts) { L(3), L(uint64_t(id)); ts[0] = g_sec, ts[1] = g_nsec; return 0; }
D1_GAME_ABI int32_t k_attr_init(uint64_t* a) { L(4); *a = 0xA77; g_attr_type = 0; return 0; }
D1_GAME_ABI int32_t k_attr_settype(uint64_t* a, int32_t t) { L(5), L(*a), L(uint64_t(t)); g_attr_type = t; return 0; }
D1_GAME_ABI int32_t k_mutex_init(uint64_t* m, uint64_t* a, const char* n) {
    L(6), L(uint64_t(m)), L(*a), L(uint64_t(n));
    const int32_t r = result();
    if (!r) *m = 0x5000 + (g_next += 0x10), S(6), S(uint64_t(g_attr_type == 2));
    return r;
}
D1_GAME_ABI int32_t k_attr_destroy(uint64_t* a) { L(7), L(*a); return 0; }
D1_GAME_ABI int32_t k_mutex_destroy(uint64_t* m) { L(8), L(uint64_t(m)), S(8), S(uint64_t(m)), S(*m); const int32_t r = result(); if (!r) *m = 0; return r; }
D1_GAME_ABI int32_t k_mutex_lock(uint64_t* m) { L(9), L(uint64_t(m)), S(9), S(*m); return result(); }
D1_GAME_ABI int32_t k_mutex_trylock(uint64_t* m) { L(10), L(uint64_t(m)), S(10), S(*m); return result(); }
D1_GAME_ABI int32_t k_gettimeofday(int64_t* tv) { L(12); tv[0] = g_sec, tv[1] = g_nsec / 1000; return 0; }
D1_GAME_ABI int32_t k_mutex_unlock(uint64_t* m) { L(11), L(uint64_t(m)), S(11), S(*m); return result(); }

namespace d1 {
namespace os {
uint64_t clock_ticks() { return g_ticks; }
uint64_t clock_frequency() { return g_freq; }
int64_t realtime_us() { return g_sec * 1000000 + g_nsec / 1000; }
}  // namespace os
HostMutex* host_mutex_create(HostMutexKind kind, const char*) {
    const uint64_t h = 0x5000 + (g_next += 0x10);
    S(6), S(uint64_t(kind == kMutexRecursive));
    return reinterpret_cast<HostMutex*>(h);
}
HostMutex* host_mutex_at(HostMutex** slot) { return *slot; }
void host_mutex_destroy(HostMutex** slot) { S(8), S(uint64_t(slot)), S(uint64_t(*slot)); *slot = nullptr; }
int host_mutex_lock(HostMutex* m) { S(9), S(uint64_t(m)); return 0; }
int host_mutex_trylock(HostMutex* m) { S(10), S(uint64_t(m)); return 0; }
int host_mutex_unlock(HostMutex* m) { S(11), S(uint64_t(m)); return 0; }
}  // namespace d1

namespace {
struct Outcome {
    uint64_t log, sem, ret, slot, cached, ready, global;
    bool operator==(const Outcome& o) const {
        return log == o.log && sem == o.sem && ret == o.ret && slot == o.slot && cached == o.cached && ready == o.ready && global == o.global;
    }
};
uint64_t g_orig[15];
std::string g_report;
using Fn = D1_GAME_ABI uint64_t (*)(uint64_t);

Outcome run(int which, int side, uint64_t seed, bool succeed) {
    g_seed = seed, g_log = 0, g_sem = 0, g_succeed = succeed, g_next = 0;
    // the counter: small, ordinary and near where ticks * 1000 wraps; the frequency the console's or the host's
    const uint64_t kinds[] = {next() & 0xFFFF, next() & 0xFFFFFFFFFFull, (~0ull / 1000) + 1 + (next() & 0xFFFFFFFF), next()};
    g_ticks = kinds[next() % 4];
    const uint64_t freqs[] = {1600000000ull, 1000000000ull, 10000000ull, 1 + (next() & 0xFFFFFFFF)};
    g_freq = freqs[next() % 4];
    g_sec = int64_t(next() & 0xFFFFFFFFF) - (next() % 8 == 0 ? 0x1000000000ll : 0), g_nsec = int64_t(next() % 1000000000) * (next() % 9 == 0 ? -1 : 1);
    image_global<uint64_t>(kTscFrequency) = next();
    image_global<uint8_t>(kTscFrequencyReady) = uint8_t(next() % 2);
    image_global<uint64_t>(kGlobalMutex) = 0x7000 + (next() & 0xFF0);
    uint64_t slot = next() % 4 ? 0x6000 + (next() & 0xFF0) : 0;
    uint64_t r = 0;
    const Fn orig = reinterpret_cast<Fn>(g_orig[which]);
    int64_t us = 0;
    switch (which) {
    case 0: side == 0 ? orig(0) : side == 1 ? (clock_frequency_init(), 0) : (clock_frequency_init_enhanced(), 0); break;
    case 1: r = side == 0 ? orig(0) : side == 1 ? clock_ticks() : clock_ticks_enhanced(); break;
    case 2: r = side == 0 ? orig(0) : side == 1 ? clock_frequency() : clock_frequency_enhanced(); break;
    case 3: r = side == 0 ? orig(0) : side == 1 ? clock_ms() : clock_ms_enhanced(); break;
    case 4: side == 0 ? orig(uint64_t(&us)) : side == 1 ? (wall_clock_us(&us), 0) : (wall_clock_us_enhanced(&us), 0); r = uint64_t(us); break;
    case 5: side == 0 ? orig(uint64_t(&slot)) : side == 1 ? (mutex_create_recursive(&slot), 0) : (mutex_create_recursive_enhanced(&slot), 0); break;
    case 6: r = uint32_t(side == 0 ? orig(uint64_t(&slot)) : side == 1 ? mutex_destroy(&slot) : mutex_destroy_enhanced(&slot)); break;
    case 7: r = uint32_t(side == 0 ? orig(uint64_t(&slot)) : side == 1 ? mutex_lock(&slot) : mutex_lock_enhanced(&slot)); break;
    case 8: r = uint8_t(side == 0 ? orig(uint64_t(&slot)) : side == 1 ? mutex_trylock(&slot) : mutex_trylock_enhanced(&slot)); break;
    case 9: r = uint32_t(side == 0 ? orig(uint64_t(&slot)) : side == 1 ? mutex_unlock(&slot) : mutex_unlock_enhanced(&slot)); break;
    case 10: r = uint32_t(side == 0 ? orig(0) : side == 1 ? global_lock() : global_lock_enhanced()); break;
    case 11: r = uint32_t(side == 0 ? orig(0) : side == 1 ? global_unlock() : global_unlock_enhanced()); break;
    case 12: r = side == 0 ? orig(0) : uint64_t(side == 1 ? wall_clock_s() : wall_clock_s_enhanced()); break;
    case 13: r = uint32_t(side == 0 ? orig(0) : side == 1 ? wall_clock_s32() : wall_clock_s32_enhanced()); break;
    case 14: r = side == 0 ? orig(0) : uint64_t(side == 1 ? wall_clock_file_time() : wall_clock_file_time_enhanced()); break;
    }
    return Outcome{g_log, g_sem, r, slot, image_global<uint64_t>(kTscFrequency), image_global<uint8_t>(kTscFrequencyReady), image_global<uint64_t>(kGlobalMutex)};
}
}  // namespace

extern "C" {
const char* probe_report() { return g_report.c_str(); }
uint64_t probe_fn(int i) {
    const void* f[] = {(void*)&k_tsc_frequency, (void*)&k_read_tsc, (void*)&k_clock_gettime, (void*)&k_attr_init,
                       (void*)&k_attr_settype, (void*)&k_mutex_init, (void*)&k_attr_destroy, (void*)&k_mutex_destroy,
                       (void*)&k_mutex_lock, (void*)&k_mutex_trylock, (void*)&k_mutex_unlock, (void*)&k_gettimeofday};
    return uint64_t(f[i]);
}
void probe_set_original(int which, uint64_t addr) { g_orig[which] = addr; }
uint64_t probe_run(int which, uint64_t seed, uint64_t count, uint64_t* checked) {
    for (uint64_t c = 0; c < count; ++c) {
        const uint64_t s = seed * 0x9E3779B97F4A7C15ull + c;
        for (int succeed = 0; succeed < 2; ++succeed) {
            const Outcome o = run(which, 0, s, succeed), f = run(which, 1, s, succeed);
            if (!(o == f)) {
                g_report = "faithful, function " + std::to_string(which) + (o.log != f.log ? " (calls)" : "") + (o.ret != f.ret ? " (result)" : "") +
                           (o.slot != f.slot ? " (slot)" : "") + (o.cached != f.cached || o.ready != f.ready ? " (cached frequency)" : "");
                return c + 1;
            }
            ++checked[0];
            if (!succeed || (which >= 12 && (g_sec < 0 || g_nsec < 0))) continue;  // (no PC's clock is before 1970)
            Outcome e = run(which, 2, s, true), oo = o;
            e.log = oo.log;  // (the console's calls are not made)
            // (clock_ms: where ticks * 1000 wraps the console's figure is wrong, B0224 fixed: checked against the
            // exact milliseconds instead; the mutex slot holds the PC's mutex either way)
            if (which == 3) {
                const unsigned __int128 exact = (unsigned __int128)g_ticks * 1000 / g_freq;
                oo.ret = uint64_t(exact);
            }
            if (which == 1 || which == 2 || which == 3) oo.sem = e.sem;  // (no calls to compare: the values are)
            if (!(oo == e)) {
                g_report = "enhanced, function " + std::to_string(which) + (oo.sem != e.sem ? " (what the calls mean)" : "") +
                           (oo.ret != e.ret ? " (result)" : "") + (oo.slot != e.slot ? " (slot)" : "") +
                           (oo.cached != e.cached || oo.ready != e.ready ? " (cached frequency)" : "");
                return c + 1;
            }
            ++checked[1];
        }
    }
    return 0;
}
}
