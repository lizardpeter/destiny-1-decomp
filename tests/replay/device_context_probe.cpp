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
// memset (import thunk 012aa980; imports are not bound here): done, not logged (the memory is compared)
R void* r12aa980(void* d, int c, size_t n) { return std::memset(d, c, n); }
#undef R
}  // namespace

extern "C" {
uint64_t probe_hook(int i) {
    const void* f[] = {(const void*)&r6ac60, (const void*)&r7ef890, (const void*)&r7dc270, (const void*)&r7ef9c0, (const void*)&r12aa980};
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
uint32_t probe_log(uint64_t* out) {
    std::memcpy(out, g_log, g_log_n * 8);
    return g_log_n;
}
uint64_t recon(void* device) {
    return uint64_t(d1::engine::gfx::cmdlist_begin(static_cast<d1::engine::gfx::GfxDevice*>(device)));
}
}
