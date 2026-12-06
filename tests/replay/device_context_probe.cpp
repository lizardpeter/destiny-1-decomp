// The probe for verify_device_context.py: the reconstruction (engine/gfx/device_context.cpp), recorders for
// 0006ac60, 007ef890, 007dc270 and 007ef9c0 (and memset), a device and its globals in probe memory.
#include <cstdint>
#include <cstring>
#include <initializer_list>

#include "engine/gfx/device_context.h"

namespace {
uint64_t g_log[64];
uint32_t g_log_n;
uint64_t g_seed;
alignas(64) uint8_t g_mem[0x16000];  // (device, globals to +0x13438, labels)
uint8_t* const g_device = g_mem;          // GfxDevice (0x1d20)
uint8_t* const g_globals = g_mem + 0x2000;  // GfxGlobals (0x135e0)
uint8_t* const g_labels = g_mem + 0x15800;  // the ordering system's labels (*026e4840)

void log(std::initializer_list<uint64_t> v) {
    for (uint64_t x : v)
        if (g_log_n < 64) g_log[g_log_n++] = x;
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
R uint64_t rf7feb0(uint8_t* ctx, uint32_t need, int32_t k) { log({6, rel(ctx), need, uint32_t(k)}); ctx[0x20] ^= 1; return mix(6); }
R uint64_t r7ef3a0(void* order, bool flush, int32_t slot, uint8_t* rec, uint8_t* ctx) { log({7, rel(order), flush, uint32_t(slot), rel(rec), rel(ctx)}); return mix(7); }
R uint64_t rf81220(uint8_t* ctx) { log({8, rel(ctx)}); return mix(8); }
R uint64_t r7db810(uint8_t* rec, uint8_t* ctx, int32_t a, uint32_t b, int32_t c) { log({9, rel(rec), rel(ctx), uint32_t(a), b, uint32_t(c)}); return mix(9); }
// device_submit_queued's callees
uint32_t g_completed;     // *026e4860: the GPU's completion label
int32_t g_submit_result;  // what the submit recorders return
int g_wait_spins;
R void rf2c60(uint32_t id, uint32_t a) { log({10, id, a}); }
R void rf2dc0(uint32_t id, uint32_t a) { log({11, id, a}); }
R int r12aba50(int32_t h, uint8_t* st) {
    log({12, uint32_t(h)});
    for (int i = 0; i < 0x40; ++i) st[i] = uint8_t(mix(200, i));
    int64_t arg = int64_t(mix(201) % 12) - 2;  // (sometimes negative, often one of the samples)
    std::memcpy(st + 0x18, &arg, 8);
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
// memset (import thunk 012aa980; imports are not bound here): done, not logged (the memory is compared)
R void* r12aa980(void* d, int c, size_t n) { return std::memset(d, c, n); }
#undef R
}  // namespace

extern "C" {
uint64_t probe_hook(int i) {
    const void* f[] = {(const void*)&r6ac60, (const void*)&r7ef890, (const void*)&r7dc270, (const void*)&r7ef9c0, (const void*)&r12aa980, (const void*)&rf7feb0, (const void*)&r7ef3a0, (const void*)&rf81220, (const void*)&r7db810,
                       (const void*)&rf2c60, (const void*)&rf2dc0, (const void*)&r12aba50, (const void*)&rfb860, (const void*)&r12ab3b0,
                       (const void*)&rf84740, (const void*)&rf84750, (const void*)&r68e80, (const void*)&r68ea0, (const void*)&r12aba60,
                       (const void*)&r7efc00, (const void*)&rf7d2f0, (const void*)&rf8ede0, (const void*)&rf84db0, (const void*)&rf7e5e0,
                       (const void*)&rf80c90};
    return uint64_t(f[i]);
}
uint64_t probe_mem() { return uint64_t(g_mem); }
uint64_t probe_mem_size() { return sizeof g_mem; }
uint64_t probe_device() { return uint64_t(g_device); }
void probe_case(uint64_t seed) {
    g_seed = seed, g_log_n = 0;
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
uint64_t recon(void* device) {
    return uint64_t(d1::engine::gfx::cmdlist_begin(static_cast<d1::engine::gfx::GfxDevice*>(device)));
}
}
