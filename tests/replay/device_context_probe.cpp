// The probe for verify_device_context.py: the reconstruction (engine/gfx/device_context.cpp), recorders for
// 0006ac60, 007ef890, 007dc270 and 007ef9c0 (and memset), a device and its globals in probe memory.
#include <cstdint>
#include <cstring>
#include <initializer_list>

#include "engine/gfx/device_context.h"

namespace {
uint64_t g_log[4096];
uint32_t g_log_n;
uint64_t g_seed;
alignas(64) uint8_t g_mem[0x1C000];  // (device, globals to +0x13438, labels, a render view's saved state)
uint8_t* const g_device = g_mem;          // GfxDevice (0x27d4)
uint8_t* const g_globals = g_mem + 0x3000;  // GfxGlobals (0x135e0)
uint8_t* const g_labels = g_mem + 0x16800;  // the ordering system's labels (*026e4840)
uint8_t* const g_saved = g_mem + 0x17000;   // SavedDeviceState (0x2340)

uint32_t g_calls[64];  // calls per recorder (the first logged value), since the last case began
void log(std::initializer_list<uint64_t> v) {
    if (*v.begin() < 64) ++g_calls[*v.begin()];
    for (uint64_t x : v)
        if (g_log_n < 4096) g_log[g_log_n++] = x;
}
uint64_t rel(const void* p) {
    const uint64_t a = uint64_t(p);
    if (a >= uint64_t(g_mem) && a < uint64_t(g_mem) + sizeof g_mem) return 0x1000000000ull + (a - uint64_t(g_mem));
    return a;  // (image addresses are the same on both sides)
}
uint64_t mix(uint64_t a, uint64_t b = 0) {
    uint64_t z = g_seed ^ (a * 0x9E3779B97F4A7C15ull) ^ (b * 0xC2B2AE3D27D4EB4Full);
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
    return z ^ (z >> 31);
}

#define R D1_GAME_ABI
// (each recorder also writes something the rest of the function must not depend on, and returns junk)
R uint64_t r6ac60(uint8_t* rec) { log({1, rel(rec)}); rec[0x10] ^= 0x5A; return mix(1); }
R uint64_t r7ef890(void* order, int32_t* slot) { log({2, rel(order), rel(slot), uint32_t(*slot)}); *slot = int32_t(mix(2)); return mix(3); }
R uint64_t r7dc270(uint8_t* dev, uint32_t a) { log({3, rel(dev), a}); return mix(4); }
R uint64_t r7ef9c0(void* order, uint64_t* ctx) { log({4, rel(order), rel(ctx), rel(reinterpret_cast<void*>(*ctx))}); return mix(5); }
uint32_t g_alloc;  // the allocator's next offset in its 0x2000-byte area, from 0 each case
R uint64_t rf7feb0(uint8_t* ctx, uint32_t need, int32_t k) {
    log({6, rel(ctx), need, uint32_t(k)});
    ctx[0x20] ^= 1;
    // Successive allocations in a case don't overlap (so a later one can't hide what an earlier held);
    // draw_inline's up to 240 * 32 bytes always fit.
    if (g_alloc + need > 0x2000) g_alloc = 0;
    const uint64_t at = uint64_t(g_mem + 0x1A000 + g_alloc);
    g_alloc = (g_alloc + need + 15) & ~15u;
    return at;
}
R uint64_t r7ef3a0(void* order, bool flush, int32_t slot, uint8_t* rec, uint8_t* ctx) { log({7, rel(order), flush, uint32_t(slot), rel(rec), rel(ctx)}); return mix(7); }
R uint64_t rf81220(uint8_t* ctx) { log({8, rel(ctx)}); return mix(8); }
R uint64_t r7db810(uint8_t* rec, uint8_t* ctx, int32_t a, uint32_t b, int32_t c) { log({9, rel(rec), rel(ctx), uint32_t(a), b, uint32_t(c)}); return mix(9); }
// device_submit_queued's callees
uint32_t g_completed;     // *026e4860: the GPU's completion label
int32_t g_submit_result;  // what the submit recorders return
int g_wait_spins;
R void rf2c60(uint32_t id, uint32_t a) { log({10, id, a}); }
R void rf2dc0(uint32_t id, uint32_t a) { log({11, id, a}); }
int g_flip_polls = -1;  // wait_for_flip's cases: the polls left that still report 3 or more flips queued
R int r12aba50(int32_t h, uint8_t* st) {
    log({12, uint32_t(h)});
    for (int i = 0; i < 0x40; ++i) st[i] = uint8_t(mix(200, i));
    int64_t arg = int64_t(mix(201) % 12) - 2;  // (sometimes negative, often one of the samples)
    std::memcpy(st + 0x18, &arg, 8);
    if (g_flip_polls >= 0) {  // (a new status each poll; the queue drains after a few)
        for (int i = 0; i < 0x40; ++i) st[i] = uint8_t(mix(206 + g_flip_polls, i));
        arg = int64_t(mix(205, g_flip_polls) % 12) - 2;
        std::memcpy(st + 0x18, &arg, 8);
        const int32_t queued = g_flip_polls > 0 ? 3 + int32_t(mix(204, g_flip_polls) % 3) : int32_t(mix(204) % 3);
        std::memcpy(st + 0x30, &queued, 4);
        --g_flip_polls;
    }
    return 0;
}
R bool rfb860() { log({13}); if (++g_wait_spins > 2) g_completed += 0x40000000; return mix(202, g_wait_spins) & 1; }
R int r12ab3b0(uint32_t us) { log({14, us}); return 0; }
R int rf84740(int32_t n, void* a, void* b, void* c, void* d) { log({15, uint32_t(n), rel(a), rel(b), rel(c), rel(d)}); return g_submit_result; }
R int rf84750(int32_t n, void* a, void* b, void* c, void* d, int32_t h, int32_t buf, int32_t k, int64_t arg) {
    log({16, uint32_t(n), rel(a), rel(b), rel(c), rel(d), uint32_t(h), uint32_t(buf), uint32_t(k), uint64_t(arg)});
    return g_submit_result;
}
R uint64_t r68e80() { log({17}); return 1000000 + mix(203) % 1000; }
R int64_t r68ea0() { log({18}); return mix(204) % 2 ? 1600000000 : 1000; }
R int r12aba60(int32_t h, int32_t rate) { log({19, uint32_t(h), uint32_t(rate)}); return 0; }
R uint32_t r7efc00(void* o) { log({20, rel(o)}); return 0x10003 + uint32_t(mix(205) % 0x100); }
R void rf7d2f0(void* c, uint64_t a, uint32_t n, int x, int y) { log({21, rel(c), a, n, uint32_t(x), uint32_t(y)}); }
R void rf8ede0(void* c) { log({22, rel(c)}); }
R void rf84db0(void* c) { log({23, rel(c)}); }
R void rf7e5e0(void* c) { log({24, rel(c)}); }
R void rf80c90(void* c, uint32_t a, uint32_t b, uint32_t* l, uint32_t d, uint32_t e, uint32_t f, uint32_t g) {
    log({25, rel(c), a, b, rel(l), d, e, f, g});
}
// cmdlist_begin_inherit's callees
// A pointer into probe memory as its offset; one to the caller's stack (a local descriptor) as its first words.
uint64_t ref(const void* t) {
    const auto p = static_cast<const uint8_t*>(t);
    if (!t || (p >= g_mem && p < g_mem + sizeof g_mem)) return rel(t);
    const uint8_t here = 0;  // (only a pointer into this thread's stack is a local descriptor; others stay values)
    const auto sp = reinterpret_cast<uintptr_t>(&here), at = reinterpret_cast<uintptr_t>(p);
    if (at < sp || at > sp + 0x100000) return rel(t);
    uint64_t a;
    std::memcpy(&a, t, 8);
    return a ^ 0x5EF0000000000000ull;
}
uint32_t fbits(float f) { uint32_t u; std::memcpy(&u, &f, 4); return u; }
R void rf8f0e0(void* c, uint32_t i, const uint32_t* t) {
    const auto p = reinterpret_cast<const uint8_t*>(t);
    if (t && (p < g_mem || p >= g_mem + sizeof g_mem)) {  // (a target on the caller's stack: its words)
        uint64_t a, b;
        std::memcpy(&a, t, 8), std::memcpy(&b, t + 2, 8);
        log({30, rel(c), i, a, b});
    } else {
        log({30, rel(c), i, rel(t)});
    }
}
R void rf7eec0(void* c, const uint32_t* d) { log({31, rel(c), rel(d)}); }
R void rf80340(void* c, uint32_t i, const float* sc, const float* of) {
    log({32, rel(c), i, fbits(sc[0]), fbits(sc[1]), fbits(sc[2]), fbits(of[0]), fbits(of[1]), fbits(of[2])});
}
R void rf80440(void* c, uint32_t a, uint32_t b, uint32_t d, uint32_t e) { log({33, rel(c), a, b, d, e}); }
R void rf7ebb0(void* c, int32_t x, int32_t y) { log({34, rel(c), uint32_t(x), uint32_t(y)}); }
R void rf7ec30(void* c, float x, float y) { log({35, rel(c), fbits(x), fbits(y)}); }
R void r7e0de0(void* d, uint32_t a, uint32_t b) { log({36, rel(d), a, b}); }
R void r7de4a0(void* d, uint32_t a) { log({37, rel(d), a}); }
R void r7de590(void* d, uint32_t a) { log({38, rel(d), a}); }
R void r7de640(void* d, uint32_t a) { log({39, rel(d), a}); }
R void rf81dd0(void* p, uint32_t a) { log({40, rel(p), a & 0xFF}); }
R void rf7ea80(void* c, float a, float b) { log({41, rel(c), fbits(a), fbits(b)}); }
R void rf7f790(void* c, uint32_t a) { log({42, rel(c), a}); }
R void rf7f840(void* c, uint32_t a) { log({43, rel(c), a}); }
R void rf80730(void* c, uint32_t a) { log({44, rel(c), a}); }
R void rf7f7e0(void* c, uint64_t a) { log({45, rel(c), rel(reinterpret_cast<void*>(a))}); }
R void rf8b500(void* q, uint32_t a, uint32_t b, uint32_t d, uint64_t e) {
    uint64_t lo = e, hi = 0;  // (a V# on the caller's stack: its contents)
    if (e > 0x10000) std::memcpy(&lo, reinterpret_cast<void*>(e), 8), std::memcpy(&hi, reinterpret_cast<uint8_t*>(e) + 8, 8);
    log({46, rel(q), a, b, d, lo, hi});
}
R void rf8b8c0(void* q, uint64_t n) { log({47, rel(q), n}); }
R void rf8b790(void* q, const void* t, uint32_t n, uint64_t x) { log({48, rel(q), rel(t), n, x}); }
R void rf7fe20(void* c, uint32_t m) { log({49, rel(c), m}); }
R void rf7fa90(void* c, uint32_t a, uint32_t b) { log({50, rel(c), a, b}); }
R void rf8b410(void* q, int32_t st, int32_t sl, uint32_t k, const void* t) { log({51, rel(q), uint32_t(st), uint32_t(sl), k, rel(t)}); }
R void rf8afd0(void* q, int32_t st, int32_t sl, uint32_t k, const void* t) { log({52, rel(q), uint32_t(st), uint32_t(sl), k, ref(t)}); }
R bool rf84710(const void* smp) { log({53, rel(smp)}); return mix(400, uint64_t(smp)) % 3 != 0; }
R bool r7dd060(void* d) { log({54, rel(d)}); return true; }
// set_render_targets' callees: the format checks answer from the probe's seed
R uint32_t rf82b00(const uint32_t* rt) {
    log({55, rel(rt)});
    const uint64_t m = mix(700, uint64_t(rt));
    const uint32_t f = m % 4 == 0 ? uint32_t(m >> 8) : uint32_t(1 + (m >> 8) % 0x18) | uint32_t(m >> 16) << 8;
    return f;
}
R bool rf7d980(uint32_t* f, uint32_t a) { log({56, *f, a}); return mix(701, *f) % 5 != 0; }
R bool rf7d780(uint32_t* f, uint32_t a) { log({57, *f, a}); if (mix(703, *f) % 7 == 0) *f &= ~0xFFu; return mix(702, *f) % 5 != 0; }
R int rf7e440(const uint32_t* d) { log({58, rel(d)}); return int(mix(704) % 3); }
R void r7dfac0(void* dev, uint32_t x, uint32_t y, uint32_t w, uint32_t h, float z0, float z1) {
    log({59, rel(dev), x, y, w, h, fbits(z0), fbits(z1)});
}
// bind_single_rt's and restore_viewport_and_targets' callees: register builders write values from the seed
R void r992780(uint32_t* r) { log({60}); *r = uint32_t(mix(720)); }
R void rf81d60(uint32_t* r, uint32_t a, uint32_t b) { log({61, *r, a, b}); *r = *r * 3 + a + b * 7; }
R void rf81ec0(uint32_t* r, uint32_t a) { log({62, *r, a}); *r ^= a << 4; }
R void rf81b40(uint32_t* r, uint32_t a) { log({63, *r, a}); *r += a + 1; }
R void rf81b30(uint32_t* r, uint32_t a) { log({64, *r, a}); *r = (*r << 1) | a; }
R void rf7e950(void* c, uint32_t v) { log({65, rel(c), v}); }
R void rf819f0(uint32_t* r, uint32_t a) { log({66, *r, a}); *r = ~*r + a; }
R void rf7e7c0(void* c, uint32_t i, uint32_t v) { log({67, rel(c), i, v}); }
R void rf7e740(void* c, uint32_t v) { log({68, rel(c), v}); }
R uint32_t r263ef0(const void* t) { log({69, ref(t)}); return uint32_t(mix(721) % 8192); }
R uint32_t rf82690(const void* t) { log({70, ref(t)}); return uint32_t(mix(722) % 8192); }
R void rf8f4b0(void* c, uint32_t x, uint32_t y, uint32_t w, uint32_t h, float a, float b) {
    log({71, rel(c), x, y, w, h, fbits(a), fbits(b)});
}
// the draws' callees
R void rf7f1e0(void* c, uint32_t t) { log({72, rel(c), t}); }
R void rf8df60(void* q, void* c, void* b) { log({75, rel(q), rel(c), rel(b)}); }
R void rf7f320(void* c, uint32_t n, uint64_t a) { log({76, rel(c), n, rel(reinterpret_cast<void*>(a))}); }
R void rf8e880(void* q, void* c, void* b) { log({77, rel(q), rel(c), rel(b)}); }
R void rf7f890(void* c, uint32_t n) { log({78, rel(c), n}); }
R void rf7f260(void* c, uint32_t n) { log({79, rel(c), n}); }
R void rf7cf90(uint8_t* v, const uint8_t* a, uint32_t f, int32_t st, int32_t n) {
    log({80, rel(a), f, uint32_t(st), uint32_t(n)});
    for (int i = 0; i < 16; ++i) v[i] = uint8_t(mix(740, i) ^ f ^ uint64_t(a));
}
R void rf8b600(void* q, uint32_t st, uint32_t sl, uint32_t k, const uint8_t* v) {
    uint64_t a, b;
    std::memcpy(&a, v, 8), std::memcpy(&b, v + 8, 8);
    log({81, rel(q), st, sl, k, a, b});
}
R void rf7d010(uint8_t* v, uint32_t a) { log({82, a}); v[3] ^= uint8_t(a); }
R const void* r057f80(const uint8_t* tag) {
    log({83, rel(tag)});
    return mix(800, uint64_t(tag)) % 5 == 0 ? nullptr : g_mem + 0x18C00 + (mix(801, uint64_t(tag)) % 8) * 0x20;
}
R void rf7d180(uint8_t* v, void* a, uint32_t n) { log({84, rel(a), n}); std::memset(v, int(n & 0xFF), 16); }
// render-state setters' callees: register builders fold their arguments into the word
#define REG3(name, code) R void name(uint32_t* r, uint32_t a, uint32_t b, uint32_t c) { log({code, *r, a, b, c}); *r = *r * 31 + a * 7 + b * 3 + c; }
#define REG2(name, code) R void name(uint32_t* r, uint32_t a, uint32_t b) { log({code, *r, a, b}); *r = *r * 17 + a * 5 + b; }
#define REG1(name, code) R void name(uint32_t* r, uint32_t a) { log({code, *r, a}); *r = (*r ^ a) * 13 + 1; }
#define CTX1(name, code) R void name(void* c, uint32_t v) { log({code, rel(c), v}); }
#define CTXF(name, code) R void name(void* c, float a, float b) { log({code, rel(c), fbits(a), fbits(b)}); }
REG3(rf81a10, 90) REG3(rf81a30, 91) REG1(rf7e410, 92) REG2(rf81a90, 93) REG1(rf7e100, 94) REG2(rf81c50, 95)
CTX1(rf80790, 96) CTX1(rf80640, 97) REG2(rf81ad0, 98) CTXF(rf808a0, 99) CTXF(rf80910, 100) CTX1(rf80830, 101)
REG1(rf81b80, 102) REG1(rf81d90, 103) REG3(rf81e50, 104) REG3(rf81e70, 105) CTX1(rf7e840, 106) CTX1(rf7e9b0, 107)
CTX1(rf806d0, 108)
R uint32_t r7e2200(void* d, uint32_t m) { log({116, rel(d), m}); return uint32_t(mix(840, m)) & m; }
R int r079280(const void* d) { log({117, rel(d)}); return int(mix(850) % 3); }
R void rf7eb50(void* c, uint32_t v) { log({118, rel(c), v}); }
R void rf80550(void* c, uint32_t v) { log({119, rel(c), v}); }
R void rf7eaf0(void* c, float v) { log({120, rel(c), fbits(v)}); }
R bool rf7e4c0(const void* d) { log({121, rel(d)}); return mix(870) % 4 != 0; }
R void rf7fcd0(void* c, uint32_t v) { log({122, rel(c), v}); }
R void rf7ea20(void* c) { log({123, rel(c)}); }
R void rf81b70(uint32_t* r, uint32_t a) { log({124, *r, a}); *r = *r * 9 + a; }
R void rf81b60(uint32_t* r, uint32_t a) { log({125, *r, a}); *r = *r * 11 + a; }
R void rf7e8d0(void* c, uint32_t a, uint32_t b) { log({126, rel(c), a, b}); }
R bool rf82b70(const void* t) { log({127, rel(t)}); return mix(880) % 4 != 0; }
R uint32_t r057e60(const void* t) { log({128, rel(t)}); return uint32_t(mix(881)); }
R uint32_t rf7d730(uint32_t* f) { log({129, *f}); return uint32_t(1 + mix(882) % 16); }
R uint32_t rf82ae0(const void* t) { log({130, rel(t)}); return uint32_t(mix(883) % 4096); }
R uint8_t rf826c0(const void* t) { log({131, rel(t)}); return uint8_t(mix(884) % 4); }
R void rf7fd40(void* c, uint32_t a, uint32_t b, uint32_t d, uint32_t e, uint32_t f, uint32_t g) { log({132, rel(c), a, b, d, e, f, g}); }
R void rf83e80(uint8_t* t, const void* src, uint32_t k) { log({133, rel(src), k}); for (int i = 0; i < 32; ++i) t[i] = uint8_t(mix(890, i) ^ uint64_t(src)); }
R int32_t rf7e540(const void* d) { log({134, rel(d)}); return int32_t(mix(900, uint64_t(d)) % 512); }
R uint32_t rf7e2e0(const void* d) { log({135, rel(d)}); return uint32_t(mix(901, uint64_t(d))); }
R void rf83530(uint8_t* t, uint32_t w, uint32_t h, uint32_t a, uint32_t b, uint32_t f) {
    log({136, w, h, a, b, f}); for (int i = 0; i < 32; ++i) t[i] = uint8_t(w * 3 + h + i);
}
R void rf841b0(uint8_t* t, uint32_t a) { log({137, t[0], a}); t[1] ^= uint8_t(a); }
R void rf81f80(uint8_t* t, uint32_t w, uint32_t h, uint32_t a, uint32_t f, uint32_t b) {
    log({138, w, h, a, f, b}); for (int i = 0; i < 48; ++i) t[i] = uint8_t(w + h * 5 + i);
}
R void rc2e290(uint8_t* t, uint32_t a) { log({139, t[0], a}); t[2] ^= uint8_t(a); }
R int32_t rf7e550(const void* d) { log({140, rel(d)}); return int32_t(mix(902, uint64_t(d)) % 512); }
R uint32_t r066dc0(const void* d) { log({141, rel(d)}); return uint32_t(mix(903, uint64_t(d))); }
R void rf80ae0(void* c, uint32_t a, void* p) { log({142, rel(c), a, rel(p)}); }
R void rf805c0(void* c, uint32_t a, uint32_t b, uint32_t d) { log({143, rel(c), a, b, d}); }
R void rf839a0(uint8_t* t, uint32_t k) { log({144, t[0], k}); t[3] = uint8_t(k); }
R void rf8b1f0(void* q, uint32_t st, uint32_t sl, uint32_t k, const void* t) { log({145, rel(q), st, sl, k, ref(t)}); }
R void rf7ed40(void* c, uint32_t t, const uint32_t* p) { log({149, rel(c), t, p[0], p[1]}); }
R void rf7d0a0(uint8_t* v, const void* a, uint32_t f, uint32_t n) { log({150, rel(a), f, n}); for (int i = 0; i < 16; ++i) v[i] = uint8_t(n + i * 7); }
R void rf8b2e0(void* q, uint32_t a, uint32_t b, uint32_t d, const void* v) { log({151, rel(q), a, b, d, ref(v)}); }
R void rf8b0c0(void* q, uint32_t a, uint32_t b, uint32_t d, const void* v) { log({152, rel(q), a, b, d, ref(v)}); }
R uint32_t r2836d0(const void* t) { log({153, rel(t)}); return uint32_t(mix(940)); }
R int32_t rf82ba0(const void* t) { log({154, rel(t)}); return int32_t(mix(941) % 4096); }
R uint32_t rf7d710(uint32_t* f) { log({155, *f}); return uint32_t(8 << (mix(942) % 5)); }
R void rf811c0(void* c, int32_t h, int32_t b) { log({156, rel(c), uint32_t(h), uint32_t(b)}); }
R void rf81c70(uint32_t* r) { log({157}); *r = uint32_t(mix(960)); }
R void rf81c80(uint32_t* r, uint32_t a) { log({158, *r, a}); *r += a + 3; }
R void rf804f0(void* c, uint32_t v) { log({159, rel(c), v}); }
uint16_t g_resolution[3];
R const uint16_t* r818ec0(uint32_t a) { log({160, a}); return g_resolution; }
R void r818240() { log({161}); }
R void r818250(uint64_t v) { log({162, v}); }
R void r818300() { log({163}); }
R void r818e20(const void* t) { log({164, rel(t)}); }
R void rf81a70(uint32_t* r) { log({115, *r}); *r = *r * 5 + 3; }
R void rf8b980(void* q, const void* cs) { log({109, rel(q), rel(cs)}); }
R void rf8e680(void* q, void* c, void* b) { log({110, rel(q), rel(c), rel(b)}); }
R void rf7f4a0(void* c, uint32_t x, uint32_t y, uint32_t z) { log({111, rel(c), x, y, z}); }
R void rf81090(void* c, uint32_t e, uint64_t* l, uint32_t k) { log({112, rel(c), e, *l, k}); }
R void rf80e00(void* c, uint64_t* l, uint32_t m, uint32_t f, uint32_t k) { log({113, rel(c), *l, m, f, k}); }
R void rf80f10(void* c, uint32_t e, uint32_t a, uint32_t k) { log({114, rel(c), e, a, k}); }
// wait_for_flip / frame_submit_done's callees
R int r12abaf0(void* q, void* ev, int32_t n, int32_t* out, uint32_t* timeout) {
    log({174, rel(q), rel(ev) != 0, uint32_t(n), timeout == nullptr});
    std::memset(ev, 0x5A, 32);
    *out = 1;
    return 0;
}
R int r12abb10() { log({175}); return 0; }
int g_pending_polls;  // gfx_shutdown's cases: the polls that still report a flip pending
R int r12abae0(int32_t h) { log({178, uint32_t(h)}); return g_pending_polls-- > 0 ? int(mix(207, g_pending_polls) % 3 + 1) : 0; }
R int r12abb00(int32_t h) { log({179, uint32_t(h)}); return 0; }
R void r0b0850(uint16_t h) { log({180, h}); }
R int rf84810() { log({176}); return 0; }
R void r92bae0() { log({177}); }
// predicate_begin / predicate_end / cmdlist_end_and_submit's callees
R void rf809f0(void* c, uint64_t* a, uint32_t x, uint32_t y) { log({170, rel(c), rel(a), x, y}); }
R void rf80a80(void* c) { log({171, rel(c)}); }
R void rf80d70(void* c, uint32_t a, uint32_t b) { log({172, rel(c), a, b}); }
R void r7dcec0(void* d, uint64_t, int32_t k) { log({173, rel(d), uint32_t(k)}); }
// memcpy (import thunk 012aa7c0): done, not logged
R void* r12aa7c0(void* d, const void* src, size_t n) { return std::memcpy(d, src, n); }
// memset (import thunk 012aa980; imports are not bound here): done, not logged (the memory is compared)
R void* r12aa980(void* d, int c, size_t n) { return std::memset(d, c, n); }
#undef R
}  // namespace

namespace d1 {
void native_vertex_stream(uint64_t device, uint32_t stream, uint32_t handle, const void* buffer, uint32_t offset, uint32_t vertices) {
    log({300, rel(reinterpret_cast<const void*>(device)), stream, handle, rel(buffer), offset, vertices});
}
void native_index_buffer(uint64_t device, uint32_t handle, const void* buffer) {
    log({301, rel(reinterpret_cast<const void*>(device)), handle, rel(buffer)});
}
// The enhanced texture setters (P0078): an object is described natively (logged 302) in mode 1 for a third
// of the probe's textures, never in mode 0; the texture bound is handed to the native context (303).
int g_described_mode;
bool native_engine_texture_described(const void* object) {
    const bool yes = g_described_mode == 1 && mix(410, uint64_t(object)) % 3 == 0;
    log({302, rel(object), uint64_t(yes)});
    return yes;
}
void native_ctx_texture(uint64_t device, uint32_t stage, uint32_t slot, const void* texture) {
    log({303, rel(reinterpret_cast<const void*>(device)), stage, slot, rel(texture)});
}
namespace engine::gfx {
D1_GAME_ABI void set_texture_enhanced(GfxDevice*, int32_t, uint32_t, const void*);
D1_GAME_ABI void set_vertex_stream_enhanced(GfxDevice*, uint32_t, uint16_t, uint32_t, int32_t);
D1_GAME_ABI void set_index_buffer_enhanced(GfxDevice*, uint32_t);
}  // namespace engine::gfx
}  // namespace d1

extern "C" {
uint64_t probe_hook(int i) {
    const void* f[] = {(const void*)&r6ac60, (const void*)&r7ef890, (const void*)&r7dc270, (const void*)&r7ef9c0, (const void*)&r12aa980, (const void*)&rf7feb0, (const void*)&r7ef3a0, (const void*)&rf81220, (const void*)&r7db810,
                       (const void*)&rf2c60, (const void*)&rf2dc0, (const void*)&r12aba50, (const void*)&rfb860, (const void*)&r12ab3b0,
                       (const void*)&rf84740, (const void*)&rf84750, (const void*)&r68e80, (const void*)&r68ea0, (const void*)&r12aba60,
                       (const void*)&r7efc00, (const void*)&rf7d2f0, (const void*)&rf8ede0, (const void*)&rf84db0, (const void*)&rf7e5e0,
                       (const void*)&rf80c90,
                       (const void*)&rf8f0e0, (const void*)&rf7eec0, (const void*)&rf80340, (const void*)&rf80440, (const void*)&rf7ebb0,
                       (const void*)&rf7ec30, (const void*)&r7e0de0, (const void*)&r7de4a0, (const void*)&r7de590, (const void*)&r7de640,
                       (const void*)&rf81dd0, (const void*)&rf7ea80, (const void*)&rf7f790, (const void*)&rf7f840, (const void*)&rf80730,
                       (const void*)&rf7f7e0, (const void*)&rf8b500, (const void*)&rf8b8c0, (const void*)&rf8b790, (const void*)&rf7fe20,
                       (const void*)&rf7fa90, (const void*)&rf8b410, (const void*)&rf8afd0, (const void*)&rf84710, (const void*)&r12aa7c0, (const void*)&r7dd060,
                       (const void*)&rf82b00, (const void*)&rf7d980, (const void*)&rf7d780, (const void*)&rf7e440, (const void*)&r7dfac0,
                       (const void*)&r992780, (const void*)&rf81d60, (const void*)&rf81ec0, (const void*)&rf81b40, (const void*)&rf81b30,
                       (const void*)&rf7e950, (const void*)&rf819f0, (const void*)&rf7e7c0, (const void*)&rf7e740, (const void*)&r263ef0,
                       (const void*)&rf82690, (const void*)&rf8f4b0,
                       (const void*)&rf7f1e0, (const void*)&rf8df60, (const void*)&rf7f320,
                       (const void*)&rf8e880, (const void*)&rf7f890, (const void*)&rf7f260, (const void*)&rf7cf90, (const void*)&rf8b600,
                       (const void*)&rf7d010, (const void*)&r057f80, (const void*)&rf7d180,
                       (const void*)&rf81a10, (const void*)&rf81a30, (const void*)&rf7e410, (const void*)&rf81a90, (const void*)&rf7e100,
                       (const void*)&rf81c50, (const void*)&rf80790, (const void*)&rf80640, (const void*)&rf81ad0, (const void*)&rf808a0,
                       (const void*)&rf80910, (const void*)&rf80830, (const void*)&rf81b80, (const void*)&rf81d90, (const void*)&rf81e50,
                       (const void*)&rf81e70, (const void*)&rf7e840, (const void*)&rf7e9b0, (const void*)&rf806d0,
                       (const void*)&rf8b980, (const void*)&rf8e680, (const void*)&rf7f4a0, (const void*)&rf81090, (const void*)&rf80e00,
                       (const void*)&rf80f10, (const void*)&rf81a70, (const void*)&r7e2200,
                       (const void*)&r079280, (const void*)&rf7eb50, (const void*)&rf80550, (const void*)&rf7eaf0,
                       (const void*)&rf7e4c0, (const void*)&rf7fcd0, (const void*)&rf7ea20, (const void*)&rf81b70, (const void*)&rf81b60,
                       (const void*)&rf7e8d0, (const void*)&rf82b70, (const void*)&r057e60, (const void*)&rf7d730, (const void*)&rf82ae0,
                       (const void*)&rf826c0, (const void*)&rf7fd40, (const void*)&rf83e80,
                       (const void*)&rf7e540, (const void*)&rf7e2e0, (const void*)&rf83530, (const void*)&rf841b0, (const void*)&rf81f80,
                       (const void*)&rc2e290, (const void*)&rf7e550, (const void*)&r066dc0,
                       (const void*)&rf80ae0, (const void*)&rf805c0, (const void*)&rf839a0, (const void*)&rf8b1f0,
                       (const void*)&rf7ed40, (const void*)&rf7d0a0,
                       (const void*)&rf8b2e0, (const void*)&rf8b0c0,
                       (const void*)&r2836d0, (const void*)&rf82ba0, (const void*)&rf7d710,
                       (const void*)&rf811c0, (const void*)&rf81c70, (const void*)&rf81c80, (const void*)&rf804f0, (const void*)&r818ec0,
                       (const void*)&r818240, (const void*)&r818250, (const void*)&r818300, (const void*)&r818e20,
                       (const void*)&rf809f0, (const void*)&rf80a80, (const void*)&rf80d70, (const void*)&r7dcec0,
                       (const void*)&r12abaf0, (const void*)&r12abb10, (const void*)&rf84810, (const void*)&r92bae0,
                       (const void*)&r12abae0, (const void*)&r12abb00, (const void*)&r0b0850};
    return uint64_t(f[i]);
}
uint64_t probe_mem() { return uint64_t(g_mem); }
uint64_t probe_mem_size() { return sizeof g_mem; }
uint64_t probe_device() { return uint64_t(g_device); }
void probe_case(uint64_t seed) {
    g_seed = seed, g_log_n = 0;
    std::memset(g_calls, 0, sizeof g_calls);
    g_alloc = 0;
    for (size_t i = 0; i < sizeof g_mem; ++i) g_mem[i] = uint8_t(mix(100, i));
    const uint64_t globals = uint64_t(g_globals);
    std::memcpy(g_device, &globals, 8);
    const uint32_t ci = uint32_t(mix(101) & 1), next = uint32_t(mix(102) % 32);
    std::memcpy(g_globals + 0xB4, &ci, 4);
    std::memcpy(g_globals + 0x2DC, &next, 4);
}
// For cmdlist_end: a device in the middle of a list (record, context, command buffer room, ranges).
void probe_case_end(uint64_t seed) {
    probe_case(seed);
    const uint32_t ci = uint32_t(mix(110) & 1);
    const uint64_t ctx = uint64_t(g_device + 0x60 + ci * 0xE60), rec = uint64_t(g_globals + 0x2E0 + (mix(111) % 32) * 0x938);
    std::memcpy(g_device + 0x50, &ctx, 8), std::memcpy(g_device + 0x58, &rec, 8);
    const uint64_t cursor = 0x40000 + (mix(112) & 0xFFFF), room = mix(113) % 4 == 0 ? mix(114) % 0x140 : 0x1000 + mix(115) % 0x1000;
    const uint64_t end = cursor + room;
    std::memcpy(reinterpret_cast<uint8_t*>(ctx) + 0x10, &cursor, 8), std::memcpy(reinterpret_cast<uint8_t*>(ctx) + 0x8, &end, 8);
    const uint32_t slot = uint32_t(mix(116) % 64);
    std::memcpy(reinterpret_cast<uint8_t*>(rec) + 0x1C, &slot, 4);
    const int32_t zero = 0;
    if (mix(117) % 3 == 0) std::memcpy(reinterpret_cast<uint8_t*>(rec) + 0x430, &zero, 4), std::memcpy(reinterpret_cast<uint8_t*>(rec) + 0x530, &zero, 4);
    else if (mix(117) % 3 == 1) std::memcpy(reinterpret_cast<uint8_t*>(rec) + 0x430, &zero, 4);
}
// For cmdlist_begin_inherit: a record, and (most cases) a render view's saved state that partly matches
// what the device last set. Returns the saved state, or 0 for none.
uint64_t probe_case_inherit(uint64_t seed) {
    probe_case(seed);
    if (mix(500) % 8 == 0) return 0;
    uint8_t* sv = g_saved;
    uint8_t* d = g_device;
    auto put32 = [](uint8_t* p, uint32_t v) { std::memcpy(p, &v, 4); };
    auto putf = [](uint8_t* p, float v) { std::memcpy(p, &v, 4); };
    put32(sv + 0x1784, uint32_t(mix(501) & 1));
    // viewport and scissor: screen-sized (a float of a value past 2^31 would not convert back, on either side)
    for (int i = 0; i < 4; ++i) put32(sv + i * 4, uint32_t(mix(502, i) % 4096));
    for (int i = 0; i < 4; ++i) put32(sv + 0x18 + i * 4, uint32_t(mix(503, i) % 4096));
    putf(sv + 0x10, float(mix(504) % 100) / 100.f);
    putf(sv + 0x14, mix(505) % 5 == 0 ? float(mix(504) % 100) / 100.f : 1.f);
    // depth bounds: the enable sometimes the device's, the bounds sometimes the device's
    sv[0x38] = uint8_t(mix(506) % 3 == 0 ? d[0x25C4] : mix(507) & 1);
    if (mix(508) % 2) std::memcpy(sv + 0x3C, d + 0x25C8, 8);
    else putf(sv + 0x3C, float(mix(509) % 10) / 10.f), putf(sv + 0x40, 1.f);
    if (mix(510) % 7 == 0) put32(sv + 0x3C, 0x7FC00000);  // NaN
    // the shaders (VS wrapper, PS) and the primitive-setup mode
    const uint64_t tables[] = {0, 1, uint64_t(g_mem + 0x18000), uint64_t(g_mem + 0x18100)};
    uint64_t table = tables[mix(511) % 4];
    if (mix(512) % 3 == 0) std::memcpy(&table, d + 0x1D28, 8);
    if (table == 1) std::memcpy(d + 0x1D28, &table, 8);  // (1 counts as none, but is read if the device's differs: B0012)
    std::memcpy(sv + 0x170, &table, 8);
    uint64_t count = mix(513) % 4;
    if (mix(514) % 3 == 0) std::memcpy(&count, d + 0x1D30, 8);
    std::memcpy(sv + 0x178, &count, 8);
    const uint32_t modes[] = {0xAD, 0xB0, 0x12, uint32_t(mix(515))};
    uint32_t mode = modes[mix(516) % 4];
    if (mix(517) % 3 == 0) std::memcpy(&mode, d + 0x25F0, 4);
    put32(sv + 0x1A0, mode);
    // textures and samplers: set or not; the device's cache sometimes already names the saved one
    for (int st = 0; st < 7; ++st)
        for (int sl = 0; sl < 16; ++sl) {
            const int k = st * 16 + sl;
            sv[0x8A4 + k] = uint8_t(mix(520, k) % 4 != 0);
            sv[0x1714 + k] = uint8_t(mix(521, k) % 4 != 0);
            const uint64_t t = uint64_t(sv + 0x1A4 + k * 16), smp = uint64_t(sv + 0x914 + k * 32);
            if (mix(522, k) % 3 == 0) std::memcpy(d + 0x21F8 + k * 8, &t, 8);
            if (mix(523, k) % 3 == 0) std::memcpy(d + 0x1E78 + k * 8, &smp, 8);
        }
    return uint64_t(sv);
}
// For cmdlist_end_worker: probe_case_end, with the lists sometimes empty, the submit-as-you-go flag and
// the completion label either side of the last flip's.
void probe_case_worker(uint64_t seed) {
    probe_case_end(seed);
    uint8_t* ctx;
    std::memcpy(&ctx, g_device + 0x50, 8);
    if (mix(600) % 3 == 0) {  // nothing recorded (sometimes a dword's slack in the command buffer's)
        uint64_t cur, cb;
        std::memcpy(&cur, ctx + 0x10, 8);
        cur += mix(601) % 4;
        std::memcpy(ctx + 0x10, &cur, 8);
        uint64_t b = cur - mix(602) % 4;
        std::memcpy(ctx, &b, 8);
        std::memcpy(&cb, ctx + 0x90, 8);
        uint64_t cbb = cb - (mix(603) % 5 == 0 ? 8 : mix(604) % 4);
        std::memcpy(ctx + 0x80, &cbb, 8);
    }
    g_completed = uint32_t(mix(605));
    const uint32_t prev = g_completed + uint32_t(int32_t(mix(606) % 5) - 2);
    std::memcpy(g_globals + 0xBC, &prev, 4);
}
// For cmdlist_reserve: a record to reset and queue.
uint64_t probe_case_reserve(uint64_t seed) {
    probe_case(seed);
    const uint32_t head = uint32_t(mix(610));
    std::memcpy(g_globals + 0x2C8, &head, 4);
    return uint64_t(g_globals + 0x2E0 + (mix(611) % 32) * 0x938);
}
void recon_worker(void* device) { d1::engine::gfx::cmdlist_end_worker(static_cast<d1::engine::gfx::GfxDevice*>(device)); }
void recon_reserve(void* device, void* r) {
    d1::engine::gfx::cmdlist_reserve(static_cast<d1::engine::gfx::GfxDevice*>(device), static_cast<d1::engine::gfx::CmdListRecord*>(r));
}
// For set_render_targets: a target set (in the saved-state area) with targets and depth enabled or not.
uint64_t probe_case_targets(uint64_t seed) {
    probe_case(seed);
    uint8_t* set = g_saved;
    for (int i = 0; i < 4; ++i) {
        const int32_t e = mix(710, i) % 4 ? 1 : int32_t(mix(711, i) % 3);
        std::memcpy(set + 0xC0 + i * 4, &e, 4);
    }
    const int32_t de = mix(712) % 4 ? 1 : 0;
    std::memcpy(set + 0x108, &de, 4);
    const uint16_t w = mix(713) % 3 ? uint16_t(mix(714)) : 0, h = mix(715) % 3 ? uint16_t(mix(716)) : 0;
    std::memcpy(set + 0x1B0, &w, 2), std::memcpy(set + 0x1B2, &h, 2);
    if (mix(717) % 8 == 0) std::memset(g_device + 0x50, 0, 8);  // (no context)
    return uint64_t(set);
}
void recon_targets(void* device, void* set) {
    d1::engine::gfx::set_render_targets(static_cast<d1::engine::gfx::GfxDevice*>(device),
                                        static_cast<const d1::engine::gfx::RenderTargetSet*>(set));
}
// For bind_single_rt and restore_viewport_and_targets: a context, and a blend preset index inside the table (015d16c0, 0x24 bytes each).
void probe_case_restore(uint64_t seed) {
    probe_case(seed);
    const uint32_t preset = uint32_t(mix(730) % 16);
    std::memcpy(g_device + 0x25B4, &preset, 4);
    const uint64_t ctx = uint64_t(g_device + 0x60 + (mix(731) & 1) * 0xE60);
    std::memcpy(g_device + 0x50, &ctx, 8);
}
void recon_single(void* device, void* t) {
    d1::engine::gfx::bind_single_rt(static_cast<d1::engine::gfx::GfxDevice*>(device), static_cast<const d1::engine::gfx::RenderTargetRegs*>(t));
}
void recon_draw(void* device, uint32_t which, uint32_t prim, uint32_t count, int32_t first, uint32_t inst,
                const void* data, int32_t stride) {
    auto* d = static_cast<d1::engine::gfx::GfxDevice*>(device);
    using namespace d1::engine::gfx;
    switch (which) {
    case 0: draw_indexed(d, prim, 0, first, count); break;
    case 1: draw_indexed_instanced(d, prim, count, 0, inst, 0, first); break;
    case 2: draw_instanced(d, prim, count, 0, inst); break;
    case 3: draw(d, prim, count); break;
    case 4: draw_quads(d, prim, uint32_t(first), int32_t(count)); break;
    default: draw_inline(d, prim, int32_t(count), data, stride); break;
    }
}
void recon_restore(void* device) {
    d1::engine::gfx::restore_viewport_and_targets(static_cast<d1::engine::gfx::GfxDevice*>(device));
}
// For the draws: a context, the draw flag, an index buffer, an inline vertex layout (or none) and the quad
// index list, all in probe memory; the command-buffer allocator (f7feb0) answers with probe memory.
void probe_case_draw(uint64_t seed) {
    probe_case_restore(seed);
    g_device[0x26] = uint8_t(mix(750) % 4 != 0);
    uint8_t* ib = g_mem + 0x18000;
    const uint64_t base = 0x123450000ull + (mix(751) & 0xFFFF);
    const uint32_t wide = uint32_t(mix(752) & 1);
    std::memcpy(ib + 0x30, &base, 8), std::memcpy(ib + 0x38, &wide, 4);
    const uint64_t ibp = uint64_t(ib);
    std::memcpy(g_device + 0x1D70, &ibp, 8);
    uint8_t* lay = g_mem + 0x18100;
    const uint32_t n = uint32_t(mix(753) % 17);
    std::memcpy(lay, &n, 4);
    const uint64_t layp = mix(754) % 6 == 0 ? 0 : uint64_t(lay);
    std::memcpy(g_device + 0x1D60, &layp, 8);
    uint8_t* q = g_mem + 0x18200;
    const uint64_t qp = uint64_t(q);
    std::memcpy(g_globals, &qp, 8);
}
// For set_vs / set_ps: the shader to bind (null, the one bound, or a VS wrapper / PS in probe memory).
uint64_t probe_case_shader(uint64_t seed, uint32_t vs) {
    probe_case_restore(seed);
    const uint64_t s = mix(760) % 4 == 0 ? 0 : uint64_t(g_mem + 0x18800 + (mix(761) % 4) * 0x40);
    if (mix(762) % 3 == 0) std::memcpy(g_device + (vs ? 0x1D28 : 0x1D30), &s, 8);
    return s;
}
void recon_shader(void* device, uint32_t vs, void* s) {
    auto* d = static_cast<d1::engine::gfx::GfxDevice*>(device);
    if (vs) d1::engine::gfx::set_vs(d, static_cast<const d1::engine::gfx::VsWrapper*>(s));
    else d1::engine::gfx::set_ps(d, s);
}
// The engine's tag handle table for the buffer setters: *01a238a0 -> cell -> table (4 blocks of 0x40 bytes),
// each block's elements 0x40 bytes apart in probe memory; a block with mask -1 subtracts the element's +8.
uint64_t probe_tag_cell() { return uint64_t(g_mem + 0x189F0); }
void build_tags() {
    uint8_t* table = g_mem + 0x18A00;
    const uint64_t tp = uint64_t(table);
    std::memcpy(g_mem + 0x189F0, &tp, 8);
    for (int b = 0; b < 4; ++b) {
        const uint64_t base = uint64_t(g_mem + 0x19040 + b * 0x200);
        const int32_t size = 0x20, mask = (b & 1) ? -1 : 0;
        std::memcpy(table + b * 0x40 + 0x10, &base, 8);
        std::memcpy(table + b * 0x40 + 0x30, &size, 4);
        std::memcpy(table + b * 0x40 + 0x34, &mask, 4);
    }
    for (int i = 0; i < 0x880 / 8; ++i) {  // elements: random fields, a small "generation" at +8 of each
        uint64_t v = mix(770, i);
        if (i % 4 == 1) v = (v % 2) * 0x20;
        if (i % 4 == 2) v = (v & 0x7FF) | (v & 0x100000000ull);  // (vertices / wide + count: small)
        std::memcpy(g_mem + 0x19000 + i * 8, &v, 8);
    }
}
uint32_t probe_handle() { return uint32_t((mix(771) % 4) << 13 | (1 + mix(772) % 15)); }
// For set_vertex_layout / set_vertex_stream / set_index_buffer.
void probe_case_buffers(uint64_t seed) {
    probe_case_restore(seed);
    build_tags();
    uint8_t* lay = g_mem + 0x18500;
    const uint32_t n = uint32_t(mix(773) % 33);
    std::memcpy(lay, &n, 4);
    for (int i = 0; i < 4; ++i) {
        const uint32_t st = mix(774, i) % 5 == 0 ? 0 : uint32_t(4 + mix(775, i) % 60);
        std::memcpy(lay + 4 + i * 4, &st, 4);
    }
    for (int i = 0; i < 32; ++i) {
        const uint32_t f = uint32_t(mix(776, i));
        std::memcpy(lay + 0x14 + i * 8, &f, 4);
        lay[0x18 + i * 8] = uint8_t(mix(777, i));
        lay[0x19 + i * 8] = uint8_t(mix(778, i) % 5);
    }
    const uint64_t lp = mix(779) % 8 == 0 ? 0 : uint64_t(lay);
    std::memcpy(g_device + 0x1D60, &lp, 8);
    g_device[0x27C0] = uint8_t(mix(780) & 1);
    for (int i = 0; i < 4; ++i)  // (some streams' cache already holds the handle and offset the case binds)
        if (mix(781, i) % 3 == 0) {
            const uint32_t h = probe_handle(), o = uint32_t(mix(782) % 3 == 0 ? 0 : mix(783) % 4096);
            std::memcpy(g_device + 0x1D78 + i * 4, &h, 4), std::memcpy(g_device + 0x1DF8 + i * 4, &o, 4);
        }
    if (mix(784) % 3 == 0) { const uint32_t h = probe_handle(); std::memcpy(g_device + 0x1D68, &h, 4); }
}
void recon_buffers(void* device, uint32_t which, uint64_t a, uint32_t h, uint32_t stream, uint32_t off, int32_t n) {
    auto* d = static_cast<d1::engine::gfx::GfxDevice*>(device);
    if (which == 0) d1::engine::gfx::set_vertex_layout(d, reinterpret_cast<const d1::engine::gfx::VertexLayout*>(a));
    else if (which == 1) d1::engine::gfx::set_vertex_stream(d, h, uint16_t(stream), off, n);
    else d1::engine::gfx::set_index_buffer(d, h);
}
// The enhanced setters (P0069): the same device fields as the faithful ones, and the buffer handed to the
// native context (logged: 300 stream, 301 index) in place of the V#s and index packets.
void recon_buffers_enhanced(void* device, uint32_t which, uint32_t h, uint32_t stream, uint32_t off, int32_t n) {
    auto* d = static_cast<d1::engine::gfx::GfxDevice*>(device);
    if (which == 1) d1::engine::gfx::set_vertex_stream_enhanced(d, h, uint16_t(stream), off, n);
    else d1::engine::gfx::set_index_buffer_enhanced(d, h);
}
// For set_texture: a stage (0..8), a slot, and a texture (null, the one cached, or one in probe memory).
uint64_t probe_case_texture(uint64_t seed, uint32_t stage, uint32_t slot) {
    probe_case_restore(seed);
    const uint64_t t = mix(790) % 4 == 0 ? 0 : uint64_t(g_mem + 0x18C00 + (mix(791) % 8) * 0x20);
    static const int gnm[8] = {0, 1, 2, 3, 5, 0, 6, 4};
    if (stage >= 1 && stage <= 7 && slot < 16 && mix(792) % 3 == 0)
        std::memcpy(g_device + 0x1E78 + (gnm[stage] * 16 + slot) * 8, &t, 8);
    return t;
}
void recon_texture_enhanced(void* device, int32_t stage, uint32_t slot, void* t, int mode) {
    d1::g_described_mode = mode;
    d1::engine::gfx::set_texture_enhanced(static_cast<d1::engine::gfx::GfxDevice*>(device), stage, slot, t);
}
uint64_t probe_described(uint64_t object) { return mix(410, object) % 3 == 0; }
void recon_texture(void* device, int32_t stage, uint32_t slot, void* t) {
    d1::engine::gfx::set_texture(static_cast<d1::engine::gfx::GfxDevice*>(device), stage, slot, t);
}
// For the other texture setters, the sampler setters and alloc_constant_buffer: some cache slots already hold
// what the case binds (textures from probe memory, samplers an array in probe memory, stepped a byte a slot).
uint64_t g_image;  // the mapped image's base (probe_set_image)
void probe_set_image(uint64_t base) { g_image = base; }
uint64_t probe_case_more(uint64_t seed) {
    probe_case_restore(seed);
    build_tags();
    const uint64_t t = mix(810) % 4 == 0 ? 0 : uint64_t(g_mem + 0x18C00 + (mix(811) % 8) * 0x20);
    for (int k = 0; k < 7 * 16; ++k)
        if (mix(812, k) % 3 == 0) {
            const uint64_t tk = mix(813, k) % 2 ? t : uint64_t(g_mem + 0x18C00 + (mix(814, k) % 8) * 0x20);
            std::memcpy(g_device + 0x1E78 + k * 8, &tk, 8);
            const uint64_t sk = uint64_t(g_mem + 0x18D00 + (k % 16) + (mix(815, k) % 2) * 0x80);
            std::memcpy(g_device + 0x21F8 + k * 8, &sk, 8);
        }
    for (int k = 16; k < 32; ++k)  // (the PS stage: some slots hold the dummy pointer or the dummy texture)
        if (mix(816, k) % 3 == 0) {
            const uint64_t dk = mix(817, k) % 2 ? uint64_t(g_mem + 0x18F00) : g_image + 0x026DF2B4;
            std::memcpy(g_device + 0x1E78 + k * 8, &dk, 8);
        }
    return t;
}
void recon_more(void* device, uint32_t which, uint32_t a, uint32_t b, uint32_t c, uint64_t p) {
    using namespace d1::engine::gfx;
    auto* d = static_cast<GfxDevice*>(device);
    const void* q = reinterpret_cast<const void*>(p);
    switch (which) {
    case 0: set_texture_gnm_stage(d, a, b, q); break;
    case 1: set_ps_texture_from_tag(d, a, b); break;
    case 2: set_ps_texture(d, a, q); break;
    case 3: set_ps_texture_null(d, a); break;
    case 4: set_samplers_ps(d, uint16_t(a), b, q); break;
    case 5: set_samplers_vs(d, uint16_t(a), b, q); break;
    case 6: set_samplers_es(d, uint16_t(a), b, q); break;
    case 7: set_samplers_gs(d, uint16_t(a), b, q); break;
    default: g_log[g_log_n++] = uint64_t(alloc_constant_buffer(d, a, b, c)); break;
    }
}
// For the render-state setters: presets, modes and bounds sometimes the device's own; a stencil-state table
// (*01a1f4c0, set by the driver) of random bytes.
void probe_case_state(uint64_t seed, uint32_t may_lack_context) {
    probe_case_restore(seed);
    for (int i = 0; i < 0x400; ++i) g_mem[0x19900 + i] = uint8_t(mix(820, i));
    const uint32_t mode1 = uint32_t(mix(821) & 1);
    std::memcpy(g_device + 0x25B0, &mode1, 4);
    for (int off : {0x25B4, 0x25B8, 0x25BC, 0x25C0, 0x25E8, 0x25F0}) {
        const uint32_t v = uint32_t(mix(822, off) % 6);
        std::memcpy(g_device + off, &v, 4);
    }
    g_device[0x25C4] = uint8_t(mix(823) & 1);
    g_device[0x27C0] = uint8_t(mix(824) & 1);
    g_device[0x24] = uint8_t(mix(825) & 1);
    const float lo = float(mix(826) % 4) / 4.f, hi = 1.f;
    std::memcpy(g_device + 0x25C8, &lo, 4), std::memcpy(g_device + 0x25CC, &hi, 4);
    if (may_lack_context && mix(827) % 8 == 0) std::memset(g_device + 0x50, 0, 8);  // (only setters that test for one)
}
uint64_t probe_stencil_table() { return uint64_t(g_mem + 0x19900); }
void recon_state(void* device, uint32_t which, uint32_t a, uint32_t b, float lo, float hi) {
    using namespace d1::engine::gfx;
    auto* d = static_cast<GfxDevice*>(device);
    switch (which) {
    case 0: set_blend_preset(d, a); break;
    case 1: set_depth_preset(d, a); break;
    case 2: set_poly_offset_preset(d, a); break;
    case 3: set_depth_bounds(d, uint8_t(a), lo, hi); break;
    case 4: set_primitive_setup(d, a); break;
    case 5: set_stencil_preset(d, a, uint8_t(b)); break;
    case 6: set_stencil(d, a); break;
    case 7: set_stencil_ref(d, a); break;
    default: set_index_reset(d, uint8_t(a)); break;
    }
}
void recon_dispatch(void* device, void* cs, uint32_t x, uint32_t y, uint32_t z, int32_t wait) {
    d1::engine::gfx::dispatch(static_cast<d1::engine::gfx::GfxDevice*>(device), cs, x, y, z, wait);
}
void recon_reset(void* device, uint32_t full) {
    d1::engine::gfx::reset_device_state(static_cast<d1::engine::gfx::GfxDevice*>(device), uint8_t(full));
}
void recon_viewport(void* device, uint32_t x, uint32_t y, uint32_t w, uint32_t h, float z0, float z1) {
    d1::engine::gfx::set_viewport_scissor(static_cast<d1::engine::gfx::GfxDevice*>(device), x, y, w, h, z0, z1);
}
// For draw_fullscreen: the built-in shaders (globals +0x132f0/+0x132f8), sometimes the bound ones.
void probe_case_fullscreen(uint64_t seed) {
    probe_case_state(seed, 0);
    const uint64_t vs = mix(830) % 5 == 0 ? 0 : uint64_t(g_mem + 0x18800), ps = mix(831) % 5 == 0 ? 0 : uint64_t(g_mem + 0x18840);
    std::memcpy(g_globals + 0x132F0, &vs, 8), std::memcpy(g_globals + 0x132F8, &ps, 8);
    if (mix(832) % 2) std::memcpy(g_device + 0x1D28, &vs, 8);
    if (mix(833) % 2) std::memcpy(g_device + 0x1D30, &ps, 8);
    g_device[0x26] = uint8_t(mix(834) % 4 != 0);
}
// For clear_color_targets: the built-in clear shaders (globals +0x20 vertex wrapper, +0x28.. pixel).
void probe_case_clear(uint64_t seed) {
    probe_case_fullscreen(seed);
    const uint64_t vs = uint64_t(g_mem + 0x18880);
    std::memcpy(g_globals + 0x20, &vs, 8);
    for (int i = 0; i < 4; ++i) { const uint64_t ps = uint64_t(g_mem + 0x188C0 + i * 0x10); std::memcpy(g_globals + 0x28 + i * 8, &ps, 8); }
}
void recon_clear(float r, float g, float b, float a, void* device, uint32_t mask) {
    d1::engine::gfx::Color4 c = {r, g, b, a};
    d1::engine::gfx::clear_color_targets(c, static_cast<d1::engine::gfx::GfxDevice*>(device), mask);
}
// The original's entry, called with the color in xmm0 (ctypes can't pass a vector).
uint64_t g_clear_entry;
void probe_set_clear_entry(uint64_t e) { g_clear_entry = e; }
void orig_clear(float r, float g, float b, float a, void* device, uint32_t mask) {
    d1::engine::gfx::Color4 c = {r, g, b, a};
    reinterpret_cast<void(D1_GAME_ABI*)(d1::engine::gfx::Color4, void*, uint32_t)>(g_clear_entry)(c, device, mask);
}
void recon_cds(float depth, void* device, uint32_t mask, uint32_t st) {
    d1::engine::gfx::clear_depth_stencil(depth, static_cast<d1::engine::gfx::GfxDevice*>(device), mask, uint8_t(st));
}
void recon_cleardev(void* device, uint32_t mask) { d1::engine::gfx::clear(static_cast<d1::engine::gfx::GfxDevice*>(device), mask); }
void probe_clear_values(uint64_t seed) {  // (the device's clear color, depth, stencil, reversed-depth flag)
    float col[4] = {float(mix(860, seed) % 4) / 4.f, 1.f, 0.f, 0.5f};
    std::memcpy(g_device + 0x40, col, 16);
    const float d = float(mix(861, seed) % 5) / 4.f;
    std::memcpy(g_device + 0x20, &d, 4);
    g_device[0x25] = uint8_t(mix(862, seed));
    g_device[0x24] = uint8_t(mix(863, seed) & 1);
    g_device[0x25EC] = uint8_t(mix(864, seed));
}
void recon_cdbd(void* device, void* t) {
    d1::engine::gfx::clear_depth_by_draw(static_cast<d1::engine::gfx::GfxDevice*>(device), static_cast<const d1::engine::gfx::DepthTargetRegs*>(t));
}
uint32_t recon_decompress(void* device, void* t, uint32_t shift) {
    return d1::engine::gfx::decompress_target(static_cast<d1::engine::gfx::GfxDevice*>(device),
                                              static_cast<const d1::engine::gfx::RenderTargetRegs*>(t), shift);
}
void recon_copy(void* device, void* src, void* t) {
    d1::engine::gfx::copy_texture(static_cast<d1::engine::gfx::GfxDevice*>(device), src, static_cast<const d1::engine::gfx::RenderTargetRegs*>(t));
}
void probe_copy_shaders() {  // (globals +0x48, +0x50, +0x60)
    const uint64_t a = uint64_t(g_mem + 0x18900), b = uint64_t(g_mem + 0x18940), c = uint64_t(g_mem + 0x18980),
                   d = uint64_t(g_mem + 0x189C0);
    std::memcpy(g_globals + 0x48, &a, 8), std::memcpy(g_globals + 0x50, &b, 8), std::memcpy(g_globals + 0x60, &c, 8);
    std::memcpy(g_globals + 0x58, &d, 8);
    if (mix(891) % 3 == 0) std::memset(g_device + 0x1EF8, 0, 8);
}
void recon_resolve(void* device, void* s, void* d) {
    d1::engine::gfx::resolve_depth(static_cast<d1::engine::gfx::GfxDevice*>(device), static_cast<const d1::engine::gfx::DepthTargetRegs*>(s),
                                   static_cast<const d1::engine::gfx::DepthTargetRegs*>(d));
}
void recon_copy_depth(void* device, void* s, void* d) {
    d1::engine::gfx::copy_depth(static_cast<d1::engine::gfx::GfxDevice*>(device), static_cast<const d1::engine::gfx::DepthTargetRegs*>(s),
                                static_cast<const d1::engine::gfx::DepthTargetRegs*>(d));
}
void recon_viewport_only(void* device, uint32_t x, uint32_t y, uint32_t w, uint32_t h, float z0, float z1) {
    d1::engine::gfx::set_viewport(static_cast<d1::engine::gfx::GfxDevice*>(device), x, y, w, h, z0, z1);
}
// For flush_render_targets: a context, and a target set with targets enabled or not (as probe_case_targets).
uint64_t probe_case_flush_targets(uint64_t seed) {
    probe_case_restore(seed);
    uint8_t* set = g_saved;
    for (int i = 0; i < 4; ++i) {
        const int32_t e = mix(710, i) % 4 ? 1 : int32_t(mix(711, i) % 3);
        std::memcpy(set + 0xC0 + i * 4, &e, 4);
    }
    return uint64_t(set);
}
void recon_flush_targets(void* device, void* set) {
    d1::engine::gfx::flush_render_targets(static_cast<d1::engine::gfx::GfxDevice*>(device), static_cast<const d1::engine::gfx::RenderTargetSet*>(set));
}
void recon_flush(void* device) { d1::engine::gfx::gpu_flush_wait(static_cast<d1::engine::gfx::GfxDevice*>(device)); }
void recon_unbind(void* device, void* t) {
    d1::engine::gfx::unbind_texture_everywhere(static_cast<d1::engine::gfx::GfxDevice*>(device), t);
}
void probe_bound_textures(uint64_t dummy) {  // (some slots hold the texture the case unbinds, some the dummy)
    for (int k = 0; k < 7 * 16; ++k) {
        const uint64_t v = mix(910, k) % 3 == 0 ? uint64_t(g_mem + 0x18C00) : mix(910, k) % 3 == 1 ? dummy : uint64_t(g_mem + 0x18C20);
        std::memcpy(g_device + 0x1E78 + k * 8, &v, 8);
    }
}
// For the occlusion pair: a query (pointer at +0x18700 to the query at +0x18710, counters at +0x18780).
uint64_t probe_query(uint64_t seed) {
    probe_case_state(seed, 1);
    uint8_t* q = g_mem + 0x18710;
    const int32_t busy = mix(920) % 3 == 0 ? 1 : 0;
    const uint64_t counters = uint64_t(g_mem + 0x18780), qp = uint64_t(q);
    std::memcpy(q, &busy, 4), std::memcpy(q + 8, &counters, 8), std::memcpy(g_mem + 0x18700, &qp, 8);
    for (int i = 0; i < 0x80; ++i) g_mem[0x18780 + i] = uint8_t(mix(921, i));
    return uint64_t(g_mem + 0x18700);
}
void recon_occlusion(void* device, uint32_t end, void* q) {
    auto* d = static_cast<d1::engine::gfx::GfxDevice*>(device);
    auto* p = static_cast<d1::engine::gfx::OcclusionQuery* const*>(q);
    if (end) d1::engine::gfx::occlusion_end(d, p);
    else d1::engine::gfx::occlusion_begin(d, p);
}
void recon_ccopy(void* device, void* src, int32_t sx, int32_t sy, int32_t w, int32_t h, void* dst, int32_t dx, int32_t dy) {
    d1::engine::gfx::compute_copy(static_cast<d1::engine::gfx::GfxDevice*>(device), src, sx, sy, w, h, dst, dx, dy);
}
void recon_misc(uint32_t which, void* device, float r, float g, float b, float a, uint32_t x, uint32_t y, void* p, void* q) {
    using namespace d1::engine::gfx;
    auto* d = static_cast<GfxDevice*>(device);
    Color4 c = {r, g, b, a};
    if (which == 0) device_frame_reset(d);
    else if (which == 1) set_fast_clear_color(c, d, x, y);
    else clear_by_compute(d, p, x, q, y);
}
uint64_t g_misc_entry;
void probe_set_misc_entry(uint64_t e) { g_misc_entry = e; }
void orig_fast_clear(void* device, float r, float g, float b, float a, uint32_t bits, uint32_t t) {
    d1::engine::gfx::Color4 c = {r, g, b, a};
    reinterpret_cast<void(D1_GAME_ABI*)(d1::engine::gfx::Color4, void*, uint32_t, uint32_t)>(g_misc_entry)(c, device, bits, t);
}
uint32_t recon_fast_clear(void* device, float r, float g, float b, float a, void* t, uint32_t slot) {
    d1::engine::gfx::Color4 c = {r, g, b, a};
    return d1::engine::gfx::fast_clear_target(c, static_cast<d1::engine::gfx::GfxDevice*>(device),
                                              static_cast<const d1::engine::gfx::RenderTargetRegs*>(t), slot);
}
uint64_t g_fast_entry;
void probe_set_fast_entry(uint64_t e) { g_fast_entry = e; }
uint32_t orig_fast_clear_target(void* device, float r, float g, float b, float a, void* t, uint32_t slot) {
    d1::engine::gfx::Color4 c = {r, g, b, a};
    return reinterpret_cast<bool(D1_GAME_ABI*)(d1::engine::gfx::Color4, void*, void*, uint32_t)>(g_fast_entry)(c, device, t, slot);
}
uint32_t recon_frame_begin(void* device) { return d1::engine::gfx::device_frame_begin(static_cast<d1::engine::gfx::GfxDevice*>(device)); }
void probe_frame(uint64_t seed) {  // (sample count non-negative, display buffer 0..3, video handle any)
    const int64_t n = int64_t(mix(950, seed) % 1000);
    std::memcpy(g_globals + 0x13410, &n, 8);
    const int32_t b = int32_t(mix(951, seed) % 4);
    std::memcpy(g_globals + 0xB0, &b, 4);
}
uint32_t recon_present(void* device, void* res) {
    return d1::engine::gfx::present_prepare(static_cast<d1::engine::gfx::GfxDevice*>(device), static_cast<const uint16_t*>(res));
}
uint64_t probe_resolution(uint64_t seed) {  // (the current mode, and a requested one the same or not)
    g_resolution[0] = 1920, g_resolution[1] = 1080, g_resolution[2] = 60;
    uint16_t* r = reinterpret_cast<uint16_t*>(g_mem + 0x18F90);
    r[0] = mix(970, seed) % 3 ? 1920 : 1280, r[1] = mix(971, seed) % 3 ? 1080 : 720, r[2] = uint16_t(mix(972, seed));
    const int32_t b = int32_t(mix(973, seed) % 3);
    std::memcpy(g_globals + 0xB0, &b, 4);
    return uint64_t(r);
}
void probe_ring(uint64_t seed) {  // (the context's constant-engine ring pointer at +0x40: set or not)
    uint8_t* c;
    std::memcpy(&c, g_device + 0x50, 8);
    const uint64_t v = mix(930, seed) % 2 ? uint64_t(g_mem + 0x18F80) : 0;
    std::memcpy(c + 0x40, &v, 8);
}
void recon_fullscreen(float u, float v, void* device, int32_t w, int32_t h) {
    d1::engine::gfx::draw_fullscreen(u, v, static_cast<d1::engine::gfx::GfxDevice*>(device), w, h);
}
void recon_vs_constant_block(void* device) {
    d1::engine::gfx::bind_vs_constant_block(static_cast<d1::engine::gfx::GfxDevice*>(device));
}
void recon_predicate(void* device, uint32_t end, void* q) {
    auto* d = static_cast<d1::engine::gfx::GfxDevice*>(device);
    auto* p = static_cast<d1::engine::gfx::OcclusionQuery* const*>(q);
    if (end) d1::engine::gfx::predicate_end(d, p);
    else d1::engine::gfx::predicate_begin(d, p);
}
void recon_end_and_submit(void* device) { d1::engine::gfx::cmdlist_end_and_submit(static_cast<d1::engine::gfx::GfxDevice*>(device)); }
uint32_t probe_calls(uint32_t code) { return g_calls[code]; }
uint64_t probe_labels() { return uint64_t(g_labels); }
uint64_t probe_completed() { return uint64_t(&g_completed); }
// For device_submit_queued: a ring of queued lists, some ready, some for a flip; flip samples; a lock.
void probe_case_submit(uint64_t seed) {
    probe_case(seed);
    g_wait_spins = 0;
    g_submit_result = mix(300) % 3 == 0 ? int32_t(mix(301) | 1) : 0;
    g_completed = uint32_t(mix(302));
    uint8_t* g = g_globals;
    const uint8_t threaded = uint8_t(mix(303) & 1);
    g[0x2D8] = threaded;
    const uint32_t prev = g_completed + uint32_t(mix(304) % 3 == 0 ? 2 : 0);  // (sometimes the GPU is behind: the wait spins)
    std::memcpy(g + 0xBC, &prev, 4);
    const uint32_t tail = uint32_t(mix(305)), n = uint32_t(mix(306) % 5);
    const uint32_t head = tail + n;
    std::memcpy(g + 0x2CC, &tail, 4), std::memcpy(g + 0x2C8, &head, 4);
    for (uint32_t k = 0; k < n; ++k) {
        uint8_t* rec = g + 0x2E0 + (mix(307, k) % 32) * 0x938;
        const uint64_t r = uint64_t(rec);
        std::memcpy(g + 0xC8 + ((tail + k) & 0x3F) * 8, &r, 8);
        const int32_t ready = mix(308, k) % 6 ? 1 : 0;
        std::memcpy(rec + 0x18, &ready, 4);
        rec[0x28] = uint8_t(mix(309, k) % 3 == 0);
        const uint32_t ci = uint32_t(mix(310, k) & 1), slot = uint32_t(mix(311, k) % 64);
        std::memcpy(rec + 0x20, &ci, 4), std::memcpy(rec + 0x1C, &slot, 4);
    }
    for (int i = 0; i < 8; ++i) {  // flip samples: arguments near the status's, some flipped already
        uint8_t* sm = g + 0x13310 + i * 0x20;
        const int64_t arg = int64_t(mix(312, i) % 12);
        const uint64_t ft = mix(313, i) % 3 == 0 ? 0 : 900000 + mix(314, i) % 200000;
        std::memcpy(sm, &arg, 8), std::memcpy(sm + 0x10, &ft, 8);
    }
    const int64_t last = mix(315) % 4 == 0 ? 2000000 : int64_t(mix(316) % 10);
    std::memcpy(g + 0x13420, &last, 8);
    // the sample and flip counters only grow from 0 (a negative one would index outside the 8 samples on both sides)
    const int64_t samples = int64_t(mix(318) % 100000), flips = int64_t(mix(319) % 100000);
    std::memcpy(g + 0x13410, &samples, 8), std::memcpy(g + 0x13418, &flips, 8);
    const int32_t rate = int32_t(mix(317) & 1);
    std::memcpy(g + 0x13428, &rate, 4);
}
// wait_for_flip / frame_submit_done: the flag, the queue, the samples (some counts past 2^31), the buffers.
void probe_case_flip(uint64_t seed) {
    probe_case_submit(seed);
    uint8_t* g = g_globals;
    g_device[0x28E4] = uint8_t(mix(840) % 4 != 0);
    const int32_t splash = mix(841) % 3 == 0 ? int32_t(mix(842) | 1) : 0;
    std::memcpy(g_device + 0x2840, &splash, 4);
    const uint64_t q = uint64_t(g_mem + 0x18FA0);
    std::memcpy(g + 0xA0, &q, 8);
    const int32_t vo = int32_t(mix(843) % 4);
    std::memcpy(g + 0x80, &vo, 4);
    const int32_t buf = int32_t(mix(844) % 4);  // (3: outside the three, as a stray value would be)
    std::memcpy(g + 0xB0, &buf, 4);
    const uint64_t kinds[] = {mix(845) % 100000, 0x80000000ull + mix(846) % 0x7FFFFFFF, 0x100000000ull + mix(847) % 1000};
    const int64_t n = int64_t(kinds[mix(848) % 3]);
    std::memcpy(g + 0x13410, &n, 8);
    g_flip_polls = int(mix(849) % 4);
}
void probe_flip_done() { g_flip_polls = -1; }
void probe_case_shutdown(uint64_t seed) {
    probe_case_flip(seed);
    const int32_t vo = mix(850) % 4 == 0 ? -int32_t(mix(851) % 5 + 1) : int32_t(mix(852) % 4);
    std::memcpy(g_globals + 0x80, &vo, 4);
    const uint16_t h = uint16_t(mix(853));
    std::memcpy(g_device + 0x28E6, &h, 2);
    for (int off : {0x10, 0x14}) { const uint32_t v = uint32_t(mix(854, off)); std::memcpy(g_device + off, &v, 4); }
    g_pending_polls = int(mix(855) % 4);
}
bool recon_gfx_shutdown(void* device) { return d1::engine::gfx::gfx_shutdown(static_cast<d1::engine::gfx::GfxDevice*>(device)); }
void recon_wait_for_flip(void* device) { d1::engine::gfx::wait_for_flip(static_cast<d1::engine::gfx::GfxDevice*>(device)); }
bool recon_frame_submit_done(void* device) { return d1::engine::gfx::frame_submit_done(static_cast<d1::engine::gfx::GfxDevice*>(device)); }
uint32_t probe_log(uint64_t* out) {
    std::memcpy(out, g_log, g_log_n * 8);
    return g_log_n;
}
void recon_end(void* device, uint64_t unused, int32_t kind) {
    d1::engine::gfx::cmdlist_end(static_cast<d1::engine::gfx::GfxDevice*>(device), unused, kind);
}
bool recon_submit(void* device) {
    return d1::engine::gfx::device_submit_queued(static_cast<d1::engine::gfx::GfxDevice*>(device));
}
void recon_inherit(void* device, void* record, uint64_t unused, void* saved) {
    d1::engine::gfx::cmdlist_begin_inherit(static_cast<d1::engine::gfx::GfxDevice*>(device),
                                           static_cast<d1::engine::gfx::CmdListRecord*>(record), unused,
                                           static_cast<const d1::engine::gfx::SavedDeviceState*>(saved));
}
uint64_t probe_record() { return uint64_t(g_globals + 0x2E0 + (mix(530) % 32) * 0x938); }
uint64_t recon(void* device) {
    return uint64_t(d1::engine::gfx::cmdlist_begin(static_cast<d1::engine::gfx::GfxDevice*>(device)));
}
}
