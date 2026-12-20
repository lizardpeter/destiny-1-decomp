// The probe for verify_tag_resource_event.py: the reconstruction (engine/tag/tag_resource_event.cpp) and its
// enhanced override (P0071, its native calls recorded), a tag
// table in probe memory and recorders for the mip-handle functions it calls and the graphics bind callback.
#include <cstdint>
#include <cstring>
#include <initializer_list>

#include "engine/tag/tag_resource_event.h"

namespace d1::engine::tag {
D1_GAME_ABI uint64_t tag_resource_event_enhanced(int32_t kind, uint32_t tag);
}

namespace {
constexpr uint32_t kPools = 4, kElements = 16, kStride = 0x40;
alignas(64) uint8_t g_mem[0x40 + kPools * 0x40 + kPools * kElements * kStride];
uint8_t* const g_cell = g_mem;
uint8_t* const g_table = g_mem + 0x40;
uint8_t* const g_elements = g_mem + 0x40 + kPools * 0x40;
uint64_t g_log[1024];
uint32_t g_log_n, g_calls;
uint64_t g_seed;
void log(std::initializer_list<uint64_t> v) {
    for (uint64_t x : v)
        if (g_log_n < 1024) g_log[g_log_n++] = x;
}
uint64_t rel(uint64_t a) { return a >= uint64_t(g_mem) && a < uint64_t(g_mem) + sizeof g_mem ? 0x1000000000ull + (a - uint64_t(g_mem)) : a; }
uint64_t mix(uint64_t a, uint64_t b = 0) {
    uint64_t z = g_seed ^ (a * 0x9E3779B97F4A7C15ull) ^ (b * 0xC2B2AE3D27D4EB4Full);
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
    return z ^ (z >> 31);
}
uint32_t a_tag(uint64_t r) { return uint32_t(r % kPools) << 13 | uint32_t((r >> 8) % kElements); }
#define R D1_GAME_ABI
// (the recorders change the table's headers, so the order of a resolution and a call shows)
R uint32_t rde510(uint32_t t) {
    log({1, t});
    g_elements[(mix(30, g_calls) % (kPools * kElements)) * kStride + 8] ^= 0x10;
    const uint64_t r = mix(1, g_calls++);
    return r % 4 == 0 ? 0xFFFFFFFF : a_tag(r >> 4);
}
R bool re0290(uint32_t t) { log({2, t}); return mix(2, g_calls++) & 1; }
R void rde3b0(uint32_t t, uint32_t x) { log({3, t, x}); g_elements[(mix(31, g_calls++) % (kPools * kElements)) * kStride + 8] ^= 0x20; }
R void re01e0(uint32_t a, uint32_t b, uint32_t c) { log({4, a, b, c}); }
R void rde2a0(uint32_t a, uint32_t b) { log({5, a, b}); }
R uint32_t rde470(uint32_t t) { log({6, t}); return uint32_t(mix(6, g_calls++)); }
R void rde960(uint32_t a, uint32_t b) { log({7, a, b}); }
R bool rbind(uint32_t type, uint32_t tag, uint64_t data) { log({8, type, tag, rel(data)}); return mix(8, g_calls++) & 1; }
#undef R
}  // namespace
namespace d1 {  // (the enhanced function's native calls, P0071)
void native_texture_mips_pair_begin() { log({0x90000}); }
void native_texture_mips_pair_end() { log({0xA0000}); }
}  // namespace d1

extern "C" {
uint64_t probe_hook(int i) {
    const void* f[] = {(const void*)&rde510, (const void*)&re0290, (const void*)&rde3b0, (const void*)&re01e0,
                       (const void*)&rde2a0, (const void*)&rde470, (const void*)&rde960, (const void*)&rbind};
    return uint64_t(f[i]);
}
uint64_t probe_mem() { return uint64_t(g_mem); }
uint64_t probe_mem_size() { return sizeof g_mem; }
uint64_t probe_tag_cell() { return uint64_t(g_cell); }
uint32_t probe_log(uint64_t* out) {
    std::memcpy(out, g_log, g_log_n * 8);
    return g_log_n;
}
// A case: the table (odd pools subtract a small header), random elements whose flags have bit 0x20 often and
// whose resource tag (+0x10) is often a valid tag, sometimes -1; returns the tag to report.
uint32_t probe_case(uint64_t seed) {
    g_seed = seed, g_log_n = 0, g_calls = 0;
    const uint64_t table = uint64_t(g_table);
    std::memcpy(g_cell, &table, 8);
    for (uint32_t p = 0; p < kPools; ++p) {
        uint8_t* b = g_table + p * 0x40;
        const uint64_t base = uint64_t(g_elements + p * kElements * kStride);
        const uint32_t stride = kStride;
        const int32_t mask = (p & 1) ? -1 : 0;
        std::memcpy(b + 0x10, &base, 8), std::memcpy(b + 0x30, &stride, 4), std::memcpy(b + 0x34, &mask, 4);
    }
    for (uint32_t i = 0; i < kPools * kElements; ++i) {
        uint8_t* el = g_elements + i * kStride;
        for (uint32_t k = 0; k < kStride; ++k) el[k] = uint8_t(mix(10 + i, k));
        if (mix(20, i) % 3) el[4] |= 0x20;
        const uint32_t res = mix(21, i) % 5 == 0 ? 0xFFFFFFFF : a_tag(mix(22, i));
        std::memcpy(el + 0x10, &res, 4);
        const uint64_t header = mix(23, i) % 0x30;
        std::memcpy(el + 8, &header, 8);
    }
    return a_tag(mix(24));
}
uint64_t recon(int32_t kind, uint32_t tag) { return d1::engine::tag::tag_resource_event(kind, tag); }
uint64_t recon_enhanced(int32_t kind, uint32_t tag) { return d1::engine::tag::tag_resource_event_enhanced(kind, tag); }
}
