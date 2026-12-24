// The probe for verify_block_detect.py: omaha/main/block_detect.cpp (block_detect_thread 0092a3d0) and the enhanced
// override (P0092). The thread's body runs for a random number of looks over random watches; every call it makes is
// logged by a stand-in, and between two looks the stand-ins change the watches as the game's threads do.
//
// Faithful side: the same calls, arguments and watches, the console's fatal stop included (its handler returns here;
// without one the write to address 1 is caught). Enhanced side: the same looks at the same watches, never the
// handler, and each stall logged once with its end.
#include <csetjmp>
#include <csignal>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>

#include "port.h"
#include "omaha/main/block_detect.h"

using namespace d1::omaha;
using d1::image_global;
namespace d1::omaha {
D1_GAME_ABI uint64_t block_detect_thread_enhanced(void*);
}

namespace {
uint64_t g_seed;
uint64_t next() { return g_seed = g_seed * 6364136223846793005ull + 1442695040888963407ull, g_seed >> 11; }
uint64_t below(uint64_t n) { return next() % n; }
std::string g_log, g_report;
void put(const char* f, ...) {
    char b[512];
    va_list a;
    va_start(a, f), std::vsnprintf(b, sizeof b, f, a), va_end(a);
    g_log += b, g_log += '\n';
}
int g_looks;
int64_t g_now;
bool g_fatal_only_once;
sigjmp_buf g_stop;
BlockDetect& state() { return image_global<BlockDetect>(kBlockDetect); }
void put_state() {
    uint64_t h = 1;
    for (size_t i = 0; i < sizeof(BlockDetect); ++i) h = (h ^ reinterpret_cast<uint8_t*>(&state())[i]) * 0x100000001B3ull;
    put("state %llx", (unsigned long long)h);
}
void tick(LoopWatch& w) { w.last_tick = g_now, w.paused_ms = 0, w.reported = 0, w.stall_number = 0; }

D1_GAME_ABI uint8_t s_stopping() { return put("stopping?"), uint8_t((next() & 0xfe) | (g_looks <= 0)); }
D1_GAME_ABI void s_wait(uint32_t event) { put("wait %x", event); }
D1_GAME_ABI void s_sleep(int32_t ms) {
    put("sleep %d", ms);
    --g_looks;
    g_now += int64_t(below(4) ? below(20) : below(3000));
    LoopWatch& w = state().watch[below(kWatches)];
    switch (below(8)) {
    case 0:
    case 1: tick(w); break;
    case 2: w.paused = int32_t(below(3)); break;
    case 3: w.paused_ms = int64_t(below(3000)); break;
    case 4: w.limit_ms = below(3) ? int32_t(below(3000)) : -int32_t(below(5)); break;
    case 5: state().off = uint8_t(next() & 0xfe) | (below(4) == 0); break;
    default: break;
    }
    put_state();
}
void* g_lock;
D1_GAME_ABI void s_lock(void* p) { g_lock = p, put("lock"); }
D1_GAME_ABI void s_unlock(void* p) { put("unlock %d", p == g_lock), put_state(); }
D1_GAME_ABI void s_after() { put("after"); }
D1_GAME_ABI int64_t s_now() { return put("now"), g_now += below(5) == 0; }
uint8_t* g_base;
D1_GAME_ABI void s_text(uint8_t* p) {
    if (!g_base) g_base = p - 0x40;
    put("text %lx", long(p - g_base));
    *p = 0;
}
D1_GAME_ABI void* s_clear(uint8_t* p, int32_t v, uint64_t n) { return put("clear %lx %d %lx", long(p - g_base), v, long(n)), std::memset(p, v, n); }
D1_GAME_ABI void s_entries(uint8_t* p) { put("entries %lx", long(p - g_base)); }
D1_GAME_ABI void s_describe(StallReport* r, int32_t limit) {
    auto* p = reinterpret_cast<uint8_t*>(r);
    uint32_t sum = 0;  // (what must be clear already)
    for (uint32_t i = 0; i < 0x1c; ++i) sum += p[i];
    for (uint32_t i = 0x20; i < 0x40; ++i) sum += p[i];
    for (uint32_t i = 0x1040; i < 0x1049; ++i) sum += p[i];
    for (uint32_t i = 0x104c; i < 0x1050; ++i) sum += p[i];
    for (uint32_t i = 0x6930; i < 0x6938; ++i) sum += p[i];
    put("describe %d %d %u", p == g_base, limit, sum);
    r->world_state = int32_t(below(40)) - 1;
    r->since_cleanup = below(3) ? next() : 4999 + below(3);
    std::snprintf(r->job, sizeof r->job, "job %d stalled", int(below(99)));
}
D1_GAME_ABI void s_described(void* p) { put("described %d", p == g_base), g_base = nullptr; }
char g_name[32];
D1_GAME_ABI const char* s_state_name(int32_t s) { return put("state name %d", s), std::snprintf(g_name, sizeof g_name, "state %d", s), g_name; }
D1_GAME_ABI const char* s_string(const char* p) { return put("string"), p; }
D1_GAME_ABI void s_fatal(int32_t code, const char* f, const char* a, const char* b, int32_t c, const char* d, const char* e) {
    put("FATAL %d", code), put(f, a, b, c, d, e);
    // (the game's never returns; here it does, and the stall may be over)
    if (g_fatal_only_once) for (LoopWatch& w : state().watch) w.survived = 1;
}
D1_GAME_ABI void s_print(const char* f, const char* a, const char* b, int32_t c, const char* d, const char* e) { put("PRINT"), put(f, a, b, c, d, e); }
void caught(int, siginfo_t* i, void*) {
    put("fault %llx", (unsigned long long)reinterpret_cast<uintptr_t>(i->si_addr));
    siglongjmp(g_stop, 1);
}
// for the enhanced side
int32_t g_world;
D1_GAME_ABI int32_t s_world() { return g_world; }
D1_GAME_ABI int64_t s_per_ms() { return 1000; }
D1_GAME_ABI uint64_t s_tsc() { return 5'000'000'000ull; }
alignas(16) char g_definitions[16][0x80];
D1_GAME_ABI const char* s_definition(uint32_t* type) { return g_definitions[*type % 16]; }
alignas(16) uint8_t g_jobs[0x1a000];

void fresh(uint64_t seed) {
    g_seed = seed * 0x9E3779B97F4A7C15ull + 1;
    for (int i = 0; i < 8; ++i) next();
    g_looks = 1 + int(below(40)), g_now = 1'000'000 + int64_t(below(1000)), g_base = nullptr;
    BlockDetect& b = state();
    for (size_t i = 0; i < sizeof b; ++i) reinterpret_cast<uint8_t*>(&b)[i] = uint8_t(next());
    b.off = uint8_t(next() & 0xfe), b.keep_looking = uint8_t(next() & 0xfe) | (below(4) == 0);
    b.stalls = int32_t(below(100));
    for (LoopWatch& w : b.watch) {
        w.limit_ms = below(3) ? int32_t(below(2000)) : -int32_t(below(5));
        w.paused = below(4) == 0, w.last_tick = g_now, w.paused_ms = 0;
        w.reported = uint8_t(next() & 0xfe), w.survived = uint8_t(next() & 0xfe), w.stall_number = 0;
    }
    image_global<uint32_t>(0x027413ec) = uint32_t(next());
    g_fatal_only_once = below(2);
    g_log.clear();
}
}  // namespace

namespace d1 {
void log(const char* f, ...) {
    char b[512];
    va_list a;
    va_start(a, f), std::vsnprintf(b, sizeof b, f, a), va_end(a);
    put("LOG %s", b);
}
}

extern "C" {
uint64_t probe_fn(int i) {
    static const void* const kFns[] = {
        reinterpret_cast<const void*>(&s_stopping), reinterpret_cast<const void*>(&s_wait), reinterpret_cast<const void*>(&s_sleep),
        reinterpret_cast<const void*>(&s_lock), reinterpret_cast<const void*>(&s_unlock), reinterpret_cast<const void*>(&s_after),
        reinterpret_cast<const void*>(&s_now), reinterpret_cast<const void*>(&s_text), reinterpret_cast<const void*>(&s_clear),
        reinterpret_cast<const void*>(&s_entries), reinterpret_cast<const void*>(&s_describe), reinterpret_cast<const void*>(&s_described),
        reinterpret_cast<const void*>(&s_state_name), reinterpret_cast<const void*>(&s_string), reinterpret_cast<const void*>(&s_print),
        reinterpret_cast<const void*>(&s_world), reinterpret_cast<const void*>(&s_per_ms), reinterpret_cast<const void*>(&s_tsc),
        reinterpret_cast<const void*>(&s_definition)};
    return reinterpret_cast<uint64_t>(kFns[i]);
}
const char* probe_report() { return g_report.c_str(); }

// 0: the same; what happened is counted in seen: fatal stops with a handler, without one, stalls reported.
int probe_faithful(uint64_t original, uint64_t seed, uint64_t* seen) {
    struct sigaction sa{}, old, old_bus;
    sa.sa_sigaction = caught, sa.sa_flags = SA_SIGINFO | SA_NODEFER;
    sigaction(SIGSEGV, &sa, &old), sigaction(SIGBUS, &sa, &old_bus);
    std::string logs[2];
    for (int side = 0; side < 2; ++side) {
        fresh(seed);
        image_global<void*>(0x01a231f0) = below(8) ? reinterpret_cast<void*>(&s_fatal) : nullptr;
        if (!sigsetjmp(g_stop, 1)) {
            const uint64_t r = side ? block_detect_thread(nullptr) : reinterpret_cast<D1_GAME_ABI uint64_t (*)(void*)>(original)(nullptr);
            put("= %llx", (unsigned long long)r);
        }
        put_state();
        logs[side] = g_log;
    }
    sigaction(SIGSEGV, &old, nullptr), sigaction(SIGBUS, &old_bus, nullptr);
    seen[0] += logs[0].find("FATAL") != std::string::npos;
    seen[1] += logs[0].find("fault 1\n") != std::string::npos;
    seen[2] += logs[0].find("described") != std::string::npos;
    if (logs[0] == logs[1]) return 0;
    size_t at = 0;
    while (logs[0][at] == logs[1][at]) ++at;
    at = at > 400 ? at - 400 : 0;
    g_report = "\n--- original\n" + logs[0].substr(at, 900) + "\n--- ours\n" + logs[1].substr(at, 900);
    return 1;
}

// The enhanced thread: one watch of a stall. Returns its log.
const char* probe_enhanced(uint64_t seed) {
    fresh(seed);
    // (one of the two flags alone is a reason too)
    if (seed % 3) for (LoopWatch& w : state().watch) w.report = uint8_t((w.report & 0xfe) | (seed % 3 == 1)), w.fatal = uint8_t((w.fatal & 0xfe) | (seed % 3 == 2));
    image_global<void*>(0x01a231f0) = reinterpret_cast<void*>(&s_fatal);
    image_global<const uint8_t*>(0x025d1288) = g_jobs;
    std::memset(g_jobs, 0, sizeof g_jobs);
    g_world = 7;
    for (int i = 0; i < 16; ++i) std::snprintf(g_definitions[i] + 0x10, 0x40, "job%d", i);
    // thread 3 runs job 5 (type 9) since 250 ms, thread 4 job 6 since 20 ms, thread 5 has none
    const auto job = [](int thread, uint16_t index, uint32_t type, uint64_t ms) {
        std::memcpy(g_jobs + 0x19c9c + thread * 0x30, &index, 2);
        if (index == 0xffff) return;
        const uint64_t start = 5'000'000'000ull - ms * 1000;
        std::memcpy(g_jobs + index * 0x80 + 0x40, &start, 8), std::memcpy(g_jobs + index * 0x80 + 0x68, &type, 4);
    };
    job(3, 5, 9, 250), job(4, 6, 2, 20), job(5, 0xffff, 1, 900);
    put("= %llx", (unsigned long long)block_detect_thread_enhanced(nullptr));
    return g_log.c_str();
}
}
