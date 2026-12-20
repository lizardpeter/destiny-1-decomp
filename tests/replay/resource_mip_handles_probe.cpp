// The probe for verify_resource_mip_handles.py: the reconstruction (engine/tag/resource_mip_handles.cpp), a tag
// table in probe memory, and recorders for the memory-link walk (000de860, which calls back for two resources)
// and the graphics mip callback (*0254ee80).
#include <cstdint>
#include <cstring>
#include <initializer_list>

#include "engine/tag/resource_mip_handles.h"

namespace {
constexpr uint32_t kPools = 4, kElements = 16, kStride = 0x40;
alignas(64) uint8_t g_mem[0x40 + kPools * 0x40 + kPools * kElements * kStride];
uint8_t* const g_cell = g_mem;
uint8_t* const g_table = g_mem + 0x40;
uint8_t* const g_elements = g_mem + 0x40 + kPools * 0x40;
uint64_t g_log[256];
uint32_t g_log_n;
uint64_t g_seed;
void log(std::initializer_list<uint64_t> v) {
    for (uint64_t x : v)
        if (g_log_n < 256) g_log[g_log_n++] = x;
}
uint64_t rel(uint64_t a) { return a >= uint64_t(g_mem) && a < uint64_t(g_mem) + sizeof g_mem ? 0x1000000000ull + (a - uint64_t(g_mem)) : a; }
uint64_t mix(uint64_t a, uint64_t b = 0) {
    uint64_t z = g_seed ^ (a * 0x9E3779B97F4A7C15ull) ^ (b * 0xC2B2AE3D27D4EB4Full);
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
    return z ^ (z >> 31);
}
#define R D1_GAME_ABI
R void rmips(uint64_t r, uint64_t low, uint64_t high) { log({1, r, rel(low), rel(high)}); }
using Link = D1_GAME_ABI void(uint64_t, const uint64_t*);
R void rde860(uint64_t tag, Link* cb, const uint64_t* memory) {
    log({2, tag, uint64_t(cb), rel(memory[0]), rel(memory[1])});
    for (uint64_t k = 0; k < mix(3) % 3; ++k) cb(mix(4, k), memory);
}
#undef R
}  // namespace

extern "C" {
uint64_t probe_hook(int i) { return i == 0 ? uint64_t(&rmips) : uint64_t(&rde860); }
uint64_t probe_tag_cell() { return uint64_t(g_cell); }
uint32_t probe_log(uint64_t* out) {
    std::memcpy(out, g_log, g_log_n * 8);
    return g_log_n;
}
// A case: the table (odd pools subtract a small header); returns two handles (sometimes -1) in one value.
uint64_t probe_case(uint64_t seed) {
    g_seed = seed, g_log_n = 0;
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
        const uint64_t header = mix(5, i) % 0x30;
        std::memcpy(g_elements + i * kStride + 8, &header, 8);
    }
    auto handle = [](uint64_t r) { return r % 5 == 0 ? 0xFFFFFFFFu : uint32_t(r % kPools) << 13 | uint32_t((r >> 8) % kElements); };
    return uint64_t(handle(mix(6))) << 32 | handle(mix(7));
}
void recon(uint32_t i, uint64_t r, uint32_t low, uint32_t high) {
    using namespace d1::engine::tag;
    if (i == 0) resource_apply_mip_handles(r, low, high);
    else resource_notify_mip_memory_links(r, low, high);
}
void recon_link(uint64_t r, const uint64_t* memory) { d1::engine::tag::resource_invoke_mip_callback(r, memory); }
}
