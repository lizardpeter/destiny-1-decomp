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
alignas(64) uint8_t g_mem[0x16000];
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
// memset (import thunk 012aa980; imports are not bound here): done, not logged (the memory is compared)
R void* r12aa980(void* d, int c, size_t n) { return std::memset(d, c, n); }
#undef R
}  // namespace

extern "C" {
uint64_t probe_hook(int i) {
    const void* f[] = {(const void*)&r6ac60, (const void*)&r7ef890, (const void*)&r7dc270, (const void*)&r7ef9c0, (const void*)&r12aa980, (const void*)&rf7feb0, (const void*)&r7ef3a0, (const void*)&rf81220, (const void*)&r7db810};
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
uint32_t probe_log(uint64_t* out) {
    std::memcpy(out, g_log, g_log_n * 8);
    return g_log_n;
}
void recon_end(void* device, uint64_t unused, int32_t kind) {
    d1::engine::gfx::cmdlist_end(static_cast<d1::engine::gfx::GfxDevice*>(device), unused, kind);
}
uint64_t recon(void* device) {
    return uint64_t(d1::engine::gfx::cmdlist_begin(static_cast<d1::engine::gfx::GfxDevice*>(device)));
}
}
