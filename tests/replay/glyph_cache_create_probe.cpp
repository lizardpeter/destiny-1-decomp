// The probe for verify_glyph_cache_create.py: the reconstruction of glyph_cache_create (008bdc10, in
// engine/gfx/glyph_cache.cpp) and a recorder for each of its callees. Allocations come from probe memory
// (or fail, as the case's seed decides), the descriptor init returns a size or none, and the free of the
// cache not installed (008bdfb0) logs the cache it was handed, field by field.
#include <cstdint>
#include <cstring>
#include <initializer_list>

#include "engine/gfx/glyph_cache.h"

namespace d1::engine::gfx {
D1_GAME_ABI bool glyph_cache_create_enhanced(int32_t width, int32_t height, uint32_t entries, GlyphCache* cache);
}

namespace {
uint64_t g_log[512];
uint32_t g_log_n;
uint64_t g_seed;
uint32_t g_calls;
alignas(256) uint8_t g_mem[0x4000];  // the cache at 0, allocations from 0x100
uint32_t g_used;

void log(std::initializer_list<uint64_t> v) {
    for (uint64_t x : v)
        if (g_log_n < 512) g_log[g_log_n++] = x;
}
uint64_t rel(const void* p) {
    const uint64_t a = uint64_t(p);
    return a >= uint64_t(g_mem) && a < uint64_t(g_mem) + sizeof g_mem ? 0x1000000000ull + (a - uint64_t(g_mem)) : a;
}
uint64_t mix(uint64_t a) {
    uint64_t z = g_seed ^ (a * 0x9E3779B97F4A7C15ull);
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
    return z ^ (z >> 31);
}

#define R D1_GAME_ABI
R void* rb4bd0(uint64_t bytes, uint32_t kind) {
    const uint32_t k = g_calls++;
    log({1, bytes, kind});
    if (bytes != 0x28 && mix(100 + k) % 9 == 0) return nullptr;  // (the original writes a texture object unchecked)
    uint8_t* p = g_mem + 0x100 + g_used;
    g_used += 0x100;
    return p;
}
R uint64_t rf83530(uint32_t* t, uint32_t w, uint32_t h, uint32_t d, uint32_t m, uint32_t f, uint32_t tile, uint32_t a, uint32_t b) {
    const uint32_t k = g_calls++;
    log({2, rel(t), w, h, d, m, f, tile, a, b});
    for (int i = 0; i < 8; ++i) t[i] = uint32_t(mix(200 + k * 8 + i));
    const uint64_t r = mix(300 + k);
    return r % 5 == 0 ? 0 : r % 7 == 0 ? r << 32 : r;
}
R void rb4c00(void* p) { log({3, rel(p)}); }
R uint64_t r7e3a00(uint64_t a) { log({4, a}); return mix(400 + g_calls++); }
R uint64_t rb4a60(uint32_t bytes, uint32_t kind) { log({5, bytes, kind}); return mix(500 + g_calls++); }
R void rf841b0(uint32_t* t, uint32_t base) { log({6, rel(t), base}); if (t) t[0] ^= base; }
R uint32_t rf7d320(uint32_t a, uint32_t b, uint32_t c, uint32_t d, uint32_t e, uint32_t f) {
    log({7, a, b, c, d, e, f});
    return uint32_t(mix(700));
}
R void r8bdfb0(const uint8_t* c) {
    log({8});
    for (int i = 0; i < 0x38; i += 4) {
        uint32_t v;
        std::memcpy(&v, c + i, 4);
        log({v});
    }
    for (int i = 0x10; i < 0x30; i += 8) {
        uint64_t p;
        std::memcpy(&p, c + i, 8);
        log({rel(reinterpret_cast<void*>(p))});
    }
}
#undef R
}  // namespace
// The enhanced function's native call (P0078), logged 9: the object, format, size and mips; refused sometimes.
namespace d1 {
bool native_engine_texture_create(void* o, uint32_t handle, uint32_t f, uint32_t w, uint32_t h, uint32_t m) {
    const bool ok = mix(900 + g_calls++) % 6 != 0;
    log({9, rel(o), handle >> 20, f, w, h, m, ok});
    return ok;
}
}  // namespace d1

extern "C" {
uint64_t probe_hook(int i) {
    const void* f[] = {(const void*)&rb4bd0, (const void*)&rf83530, (const void*)&rb4c00, (const void*)&r7e3a00,
                       (const void*)&rb4a60, (const void*)&rf841b0, (const void*)&rf7d320, (const void*)&r8bdfb0};
    return uint64_t(f[i]);
}
uint64_t probe_mem() { return uint64_t(g_mem); }
uint64_t probe_mem_size() { return sizeof g_mem; }
uint64_t probe_cache() { return uint64_t(g_mem); }
void probe_case(uint64_t seed) {
    g_seed = seed, g_log_n = 0, g_calls = 0, g_used = 0;
    for (size_t i = 0; i < sizeof g_mem; ++i) g_mem[i] = uint8_t(mix(i >> 3) >> ((i & 7) * 8));
}
uint32_t probe_log(uint64_t* out) {
    std::memcpy(out, g_log, g_log_n * 8);
    return g_log_n;
}
bool recon_create(int32_t w, int32_t h, uint32_t n) {
    return d1::engine::gfx::glyph_cache_create(w, h, n, reinterpret_cast<d1::engine::gfx::GlyphCache*>(g_mem));
}
bool recon_create_enhanced(int32_t w, int32_t h, uint32_t n) {
    return d1::engine::gfx::glyph_cache_create_enhanced(w, h, n, reinterpret_cast<d1::engine::gfx::GlyphCache*>(g_mem));
}
}
