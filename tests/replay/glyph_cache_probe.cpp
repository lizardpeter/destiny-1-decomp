// The probe for verify_glyph_cache.py: the reconstruction (engine/gfx/glyph_cache.cpp) and memory for the
// cache, its staging copies and the textures. The two T# getters run as the original's; memcpy is hooked
// to a recorder that copies and logs its arguments (relative to the probe's memory).
#include <cstdint>
#include <cstring>
#include <initializer_list>
#include <sys/mman.h>

#include "engine/gfx/glyph_cache.h"

namespace {
uint64_t g_log[1 << 16];
uint32_t g_log_n;
// cache at 0, T#s at 0x400, staging at 0x1000.., textures at 0x40000..; below 2^40, as a T#'s base
// (address >> 8 in 32 bits) can only name memory there, and far above where a process may have its heap
constexpr size_t kMem = 0x80000;
uint8_t* const g_mem = [] {
    void* p = mmap(reinterpret_cast<void*>(0x3D00000000ull), kMem, PROT_READ | PROT_WRITE,
                   MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0);
    return static_cast<uint8_t*>(p == MAP_FAILED ? nullptr : p);
}();
void log(std::initializer_list<uint64_t> v) {
    for (uint64_t x : v)
        if (g_log_n < (1u << 16)) g_log[g_log_n++] = x;
}
uint64_t rel(const void* p) { return uint64_t(p) - uint64_t(g_mem); }
D1_GAME_ABI void* rmemcpy(void* d, const void* s, uint64_t n) {
    log({1, rel(d), rel(s), n});
    return std::memmove(d, s, n);
}
uint64_t mix(uint64_t seed, uint64_t a) {
    uint64_t z = seed ^ (a * 0x9E3779B97F4A7C15ull);
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
    return z ^ (z >> 31);
}
}  // namespace

extern "C" {
uint64_t probe_hook() { return uint64_t(&rmemcpy); }
uint64_t probe_mem() { return uint64_t(g_mem); }
uint64_t probe_mem_size() { return kMem; }
uint64_t probe_self() { return uint64_t(g_mem + 0x3F8); }
// A cache with a random atlas size (0 rows or 0 columns sometimes), table size and pitches;
// the textures' memory 256-aligned so the T#'s base (address >> 8) names it.
void probe_case(uint64_t seed) {
    g_log_n = 0;
    for (size_t i = 0; i < kMem; ++i) g_mem[i] = uint8_t(mix(seed, i >> 3) >> ((i & 7) * 8));
    uint8_t* c = g_mem;
    const uint32_t w = mix(seed, 1) % 5 == 0 ? 0 : uint32_t(mix(seed, 2) % 64 + 1);
    const uint32_t h = mix(seed, 3) % 7 == 0 ? 0 : uint32_t(mix(seed, 4) % 48 + 1);
    const uint32_t n = mix(seed, 5) % 6 == 0 ? 0 : uint32_t(mix(seed, 6) % 200 + 1);
    std::memcpy(c, &w, 4), std::memcpy(c + 4, &h, 4), std::memcpy(c + 8, &n, 4);
    const uint64_t atlas_src = uint64_t(g_mem + 0x1000), table_src = uint64_t(g_mem + 0x8000);
    std::memcpy(c + 0x10, &atlas_src, 8), std::memcpy(c + 0x18, &table_src, 8);
    const int32_t index = 0;  // (any other index puts a T# pointer over the index itself at +0x34)
    std::memcpy(c + 0x34, &index, 4);
    uint32_t* ta = reinterpret_cast<uint32_t*>(g_mem + 0x400);
    uint32_t* tt = reinterpret_cast<uint32_t*>(g_mem + 0x440);
    const uint64_t atlas = uint64_t(g_mem + 0x40000), table = uint64_t(g_mem + 0x70000);
    const uint32_t ap = w + uint32_t(mix(seed, 8) % 64), tp = n + uint32_t(mix(seed, 9) % 16);  // (pitch - 1 >= w - 1)
    ta[0] = uint32_t(atlas >> 8), tt[0] = uint32_t(table >> 8);
    ta[4] = (ta[4] & ~(0x3FFFu << 13)) | ((ap & 0x3FFF) << 13);
    tt[4] = (tt[4] & ~(0x3FFFu << 13)) | ((tp & 0x3FFF) << 13);
    const uint64_t pa = uint64_t(ta), pt = uint64_t(tt);
    std::memcpy(c + 0x20 + index * 8, &pa, 8), std::memcpy(c + 0x28 + index * 8, &pt, 8);
    void* cp = c;
    std::memcpy(g_mem + 0x3F8, &cp, 8);
}
uint32_t probe_log(uint64_t* out) {
    std::memcpy(out, g_log, g_log_n * 8);
    return g_log_n;
}
void recon_upload() {
    d1::engine::gfx::glyph_cache_upload(reinterpret_cast<d1::engine::gfx::GlyphCache* const*>(g_mem + 0x3F8));
}
}
