// The probe for verify_resource_moves.py: the reconstruction (engine/gfx/resource_moves.cpp), a tag table in probe
// memory, recorders for the container and pool functions, the size query (*0254ee98), the memory-link notice
// (000e00d0) and the GPU copy queue (007da960). Containers are 0x40-byte records in probe memory.
#include <cstdint>
#include <cstring>
#include <initializer_list>

#include "engine/gfx/resource_moves.h"

namespace {
constexpr uint32_t kPools = 4, kElements = 16, kStride = 0x40, kContainers = 64;
alignas(64) uint8_t g_mem[0x40 + kPools * 0x40 + kPools * kElements * kStride + kContainers * 0x40];
uint8_t* const g_cell = g_mem;
uint8_t* const g_table = g_mem + 0x40;
uint8_t* const g_elements = g_mem + 0x40 + kPools * 0x40;
uint8_t* const g_containers = g_elements + kPools * kElements * kStride;
uint64_t g_log[512];
uint32_t g_log_n, g_calls;
uint64_t g_seed;
void log(std::initializer_list<uint64_t> v) {
    for (uint64_t x : v)
        if (g_log_n < 512) g_log[g_log_n++] = x;
}
uint64_t rel(uint64_t a) { return a >= uint64_t(g_mem) && a < uint64_t(g_mem) + sizeof g_mem ? 0x1000000000ull + (a - uint64_t(g_mem)) : a; }
uint64_t mix(uint64_t a, uint64_t b = 0) {
    uint64_t z = g_seed ^ (a * 0x9E3779B97F4A7C15ull) ^ (b * 0xC2B2AE3D27D4EB4Full);
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
    return z ^ (z >> 31);
}
uint32_t ret32(uint32_t id) { return uint32_t(mix(id, g_calls++)); }
// (each recorder changes a table header, so a resolution before or after a call shows)
void touch() { g_elements[(mix(99, g_calls) % (kPools * kElements)) * kStride + 8] ^= 0x8; }
#define R D1_GAME_ABI
R uint32_t rde720(uint32_t t) { log({1, t}); touch(); return ret32(1); }
R uint32_t rde660(uint32_t t) { log({2, t}); touch(); return ret32(2); }
R uint8_t* rde6f0(uint32_t c) { log({3, c}); touch(); return g_containers + (c % kContainers) * 0x40; }
R uint8_t* rdeb60(uint8_t* c, uint32_t a, uint32_t b, uint32_t* out) {
    log({4, rel(uint64_t(c)), a, b});
    *out = ret32(4);
    return g_containers + (mix(5, g_calls) % kContainers) * 0x40;
}
R void rde1d0(uint32_t t) { log({5, t}); touch(); }
R uint32_t rde760(uint32_t t) { log({6, t}); return ret32(6); }
R uint32_t rde790(uint32_t t) { log({7, t}); return ret32(7); }
R void rded70(uint8_t* c) { log({8, rel(uint64_t(c))}); }
R void rded80(uint8_t* c) { log({9, rel(uint64_t(c))}); }
R void re00d0(uint32_t a, uint32_t b, uint32_t c) { log({10, a, b, c}); }
R uint64_t r6fb60(uint32_t p) { log({11, p}); return mix(11, g_calls++); }
R uint32_t r6dbd0(uint32_t* t) { log({12, *t}); return ret32(12); }
R void r6f5a0(uint32_t t, uint64_t a, uint32_t f) { log({13, t, rel(a), f}); touch(); }
R void rde1e0(uint32_t a, uint32_t b) { log({14, a, b}); }
R bool r7da960(uint64_t d, uint64_t s, uint64_t n, uint64_t cb, const uint64_t* a, const uint64_t* b, uint64_t r) {
    log({15, rel(d), rel(s), n, cb, *a, *b, r});
    return true;
}
R uint64_t rquery(uint32_t a, uint32_t b, uint32_t k, uint32_t x) { log({16, a, b, k, x}); touch(); return mix(16, g_calls++) % 0x10000; }
#undef R
}  // namespace

extern "C" {
uint64_t probe_hook(int i) {
    const void* f[] = {(const void*)&rde720, (const void*)&rde660, (const void*)&rde6f0, (const void*)&rdeb60,
                       (const void*)&rde1d0, (const void*)&rde760, (const void*)&rde790, (const void*)&rded70,
                       (const void*)&rded80, (const void*)&re00d0, (const void*)&r6fb60, (const void*)&r6dbd0,
                       (const void*)&r6f5a0, (const void*)&rde1e0, (const void*)&r7da960, (const void*)&rquery};
    return uint64_t(f[i]);
}
uint64_t probe_mem() { return uint64_t(g_mem); }
uint64_t probe_mem_size() { return sizeof g_mem; }
uint64_t probe_tag_cell() { return uint64_t(g_cell); }
uint32_t probe_log(uint64_t* out) {
    std::memcpy(out, g_log, g_log_n * 8);
    return g_log_n;
}
// A case: the table (odd pools subtract a small header), random containers; returns two tags (the first
// sometimes -1).
uint64_t probe_case(uint64_t seed) {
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
        const uint64_t header = mix(20, i) % 0x30;
        std::memcpy(g_elements + i * kStride + 8, &header, 8);
    }
    for (uint32_t i = 0; i < kContainers * 0x40; ++i) g_containers[i] = uint8_t(mix(21, i));
    auto tag = [](uint64_t r) { return uint32_t(r % kPools) << 13 | uint32_t((r >> 8) % kElements); };
    const uint32_t a = mix(22) % 8 == 0 ? 0xFFFFFFFF : tag(mix(23));
    return uint64_t(a) << 32 | tag(mix(24));
}
void recon(uint32_t i, uint32_t a, uint32_t b, const uint64_t* x, const uint64_t* y) {
    using namespace d1::engine::gfx;
    switch (i) {
    case 0: gfx_resource_move_copy(a, b); break;
    case 1: gfx_resource_move_copied(x, y, 0, 0); break;
    case 2: gfx_resource_move_commit(a, b); break;
    default: gfx_resource_move_committed(x, y, 0, 0); break;
    }
}
}
