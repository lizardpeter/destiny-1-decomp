// The probe for verify_command_memory.py: the reconstruction (engine/gfx/command_memory.cpp), its enhanced
// overrides (P0091), and a recorder for every callee.
#include <cstring>
#include <initializer_list>

#include "engine/gfx/command_memory.h"

namespace {
uint64_t g_log[512], g_seed;
uint32_t g_n;
alignas(16) uint8_t g_pool[0x50];
void log(std::initializer_list<uint64_t> v) {
    for (uint64_t x : v)
        if (g_n < 512) g_log[g_n++] = x;
}
uint64_t mix(uint64_t a) {
    uint64_t z = g_seed ^ (a * 0x9E3779B97F4A7C15ull);
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
    return z ^ (z >> 29);
}
#define R D1_GAME_ABI
R void* r_new(uint64_t n) { log({1, n}); return g_pool; }
R void r6b100(void* p) { log({2, uint64_t(p)}); }
R void r6b150(void* p, uint32_t a, uint32_t b) { log({3, uint64_t(p), a, b}); }
R void r7ef560(void* o, void* p, uint32_t z) { log({4, uint64_t(o), uint64_t(p), z}); }
R void* rb49b0(uint64_t n, uint32_t k) { log({5, n, k}); return mix(5) % 4 ? reinterpret_cast<void*>(mix(6) & 0xFFFFF000) : nullptr; }
R void r6b190(void* p, uint32_t n, void* m) { log({6, uint64_t(p), n, uint64_t(m)}); }
R uint64_t r7ef8b0(void* o, uint32_t n, uint32_t a, void* rec) { log({7, uint64_t(o), n, a, uint64_t(rec)}); return mix(g_n) & 0xFFFFFF80; }
R void rf7d2f0(uint64_t* b, uint64_t m, uint32_t n, void* grow, void* user) { log({8, uint64_t(b), m, n, uint64_t(grow), uint64_t(user)}); b[0] = m, b[2] = m; }
R void r6b0c0(void* p, void* rec) { log({9, uint64_t(p), uint64_t(rec)}); }
R void rf80c90(void* c, uint32_t a, uint32_t b, void* at, uint32_t d, int64_t v, uint32_t e, uint32_t f) { log({10, uint64_t(c), a, b, uint64_t(at), d, uint64_t(v), e, f}); }
R uint32_t rf8a990() { log({11}); return uint32_t(mix(11)); }
R void* rb48f0(uint64_t n, uint32_t k) { log({12, n, k}); return reinterpret_cast<void*>(mix(12)); }
R void rf8eba0(uint8_t* c, void* m, void* r, uint32_t n, uint64_t a, uint64_t b, uint64_t d, uint32_t e) {
    log({13, uint64_t(c), uint64_t(m), uint64_t(r), n, a, b, d, e});
    for (int i = 0; i < 0x40; ++i) c[i] = uint8_t(mix(i));
}
// for ordering_retire_oldest: the GPU goes on while the engine sleeps; another thread may take the label first
int32_t* g_reached;
int32_t g_steps;
bool g_taken;
void slept(uint64_t us) { log({20, us}), *g_reached = int32_t(uint32_t(*g_reached) + uint32_t(g_steps)); }
R uint32_t r57e60(uint32_t* p) { log({21, uint64_t(p)}); return *p; }
R bool r57fb0(uint32_t* p, uint32_t to, uint32_t from) {
    log({22, uint64_t(p), to, from});
    if (g_taken || *p != from) return false;
    return *p = to, true;
}
R int32_t r_usleep(uint32_t us) { slept(us); return 0; }
R void r6aef0(void* p, int32_t b) { log({23, uint64_t(p), uint64_t(uint32_t(b))}); }
#undef R
void report(int z, const char* m, ...) { log({14, uint64_t(z), uint64_t(m)}); }
}  // namespace

namespace d1::os { void sleep_us(uint64_t us) { slept(us); } }
namespace d1::engine::gfx {
D1_GAME_ABI void ordering_retire_oldest_enhanced(OrderingSystem*);
D1_GAME_ABI void ordering_init_enhanced(OrderingSystem*, uint32_t);
D1_GAME_ABI void ordering_list_memory_enhanced(OrderingSystem*, GfxContext**);
D1_GAME_ABI void ordering_end_label_enhanced(OrderingSystem*, uint32_t, uint32_t, CmdListRecord*, GfxContext*);
D1_GAME_ABI bool worker_device_init_enhanced(GfxDevice*, GfxGlobals*);
}  // namespace d1::engine::gfx

using namespace d1::engine::gfx;
extern "C" {
uint64_t probe_hook(int i) {
    const void* f[] = {(const void*)&r_new, (const void*)&r6b100, (const void*)&r6b150, (const void*)&r7ef560, (const void*)&rb49b0,
                       (const void*)&r6b190, (const void*)&r7ef8b0, (const void*)&rf7d2f0, (const void*)&r6b0c0, (const void*)&rf80c90,
                       (const void*)&rf8a990, (const void*)&rb48f0, (const void*)&rf8eba0, (const void*)&report,
                       (const void*)&r57e60, (const void*)&r57fb0, (const void*)&r_usleep, (const void*)&r6aef0};
    return uint64_t(f[i]);
}
void probe_case(uint64_t seed) { g_seed = seed, g_n = 0; }
uint32_t probe_log(uint64_t* out) { std::memcpy(out, g_log, g_n * 8); return g_n; }
uint64_t probe_pool() { return uint64_t(g_pool); }
// ordering_retire_oldest: side 0 the original's code, 1 ours, 2 the PC's. After it `out` holds the calls, then the system and labels' hash.
uint32_t probe_retire(uint64_t original, int side, uint64_t seed, uint64_t* out) {
    static ListLabel labels[kOrderingLabels];
    static OrderingSystem o;
    static int32_t reached;
    g_seed = seed, g_n = 0;
    for (uint32_t i = 0; i < kOrderingLabels; ++i) labels[i] = {int32_t(mix(100 + i)), int32_t(mix(1000 + i))};
    for (size_t i = 0; i < sizeof o; ++i) reinterpret_cast<uint8_t*>(&o)[i] = uint8_t(mix(2000 + i));
    const uint32_t oldest = mix(1) % 4 ? uint32_t(mix(2) % kOrderingLabels) : mix(2) % 2 ? 0 : kOrderingLabels - 1;
    if (mix(3) % 5 == 0) labels[oldest].block = side == 2 || mix(4) % 2 ? -1 : kLabelFreed;
    if (mix(5) % 6 == 0) labels[oldest].value = int32_t(0x80000000u + uint32_t(mix(6) % 5));  // (the count goes round)
    o.labels = labels, o.oldest = oldest, o.next = uint32_t(mix(7) % kOrderingLabels), o.reached = &reached;
    o.shared = reinterpret_cast<uint8_t*>(&o), o.waits_to_report = int32_t(mix(8) % 5);
    g_reached = &reached, g_steps = 1 + int32_t(mix(9) % 3), g_taken = side != 2 && mix(10) % 5 == 0;
    reached = int32_t(uint32_t(labels[oldest].value) + 3u - uint32_t(mix(11) % 12));
    side == 0 ? reinterpret_cast<decltype(&ordering_retire_oldest)>(original)(&o) : side == 1 ? ordering_retire_oldest(&o) : ordering_retire_oldest_enhanced(&o);
    uint64_t h = 0;
    auto add = [&](const void* p, size_t n) { for (size_t i = 0; i < n; ++i) h = (h ^ static_cast<const uint8_t*>(p)[i]) * 0x100000001B3ull; };
    add(labels, sizeof labels), add(&o, sizeof o), add(&reached, 4);
    std::memcpy(out, g_log, g_n * 8), out[g_n] = h, out[g_n + 1] = g_taken;
    return g_n;
}
uint32_t device_bytes() { return sizeof(GfxDevice); }
uint64_t call(int side, int which, void* a, uint64_t b, uint32_t slot, void* rec, void* ctx) {
    auto* o = static_cast<OrderingSystem*>(a);
    auto* r = static_cast<CmdListRecord*>(rec);
    auto* c = static_cast<GfxContext*>(ctx);
    if (which == 0) (side ? ordering_init_enhanced : ordering_init)(o, uint32_t(b));
    if (which == 1) (side ? ordering_list_memory_enhanced : ordering_list_memory)(o, reinterpret_cast<GfxContext**>(b));
    if (which == 2) (side ? ordering_end_label_enhanced : ordering_end_label)(o, uint32_t(b), slot, r, c);
    if (which == 3) return (side ? worker_device_init_enhanced : worker_device_init)(static_cast<GfxDevice*>(a), reinterpret_cast<GfxGlobals*>(b));
    return 0;
}
}
