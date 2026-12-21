// The probe for verify_device_defaults.py: the reconstruction of device_default_resources (007dc7b0, in
// engine/gfx/device_context.cpp) and a recorder for each of its callees. Recorders log their calls
// (pointers relative to the probe's memory or the image) and return what the case's seed decides; the
// allocator hands out probe memory, which the fill (012aa980) really fills.
#include <cstdint>
#include <cstring>
#include <initializer_list>

#include "engine/gfx/device_context.h"

namespace {
uint64_t g_log[256];
uint32_t g_log_n;
uint64_t g_seed, g_image;
alignas(256) uint8_t g_mem[0x3000 + 0x2000];  // the device, then the two textures' memory
uint8_t* const g_device = g_mem;
uint32_t g_used;

void log(std::initializer_list<uint64_t> v) {
    for (uint64_t x : v)
        if (g_log_n < 256) g_log[g_log_n++] = x;
}
uint64_t rel(const void* p) {
    const uint64_t a = uint64_t(p);
    if (a >= uint64_t(g_mem) && a < uint64_t(g_mem) + sizeof g_mem) return 0x1000000000ull + (a - uint64_t(g_mem));
    if (a >= g_image && a < g_image + 0x10000000) return a - g_image;
    return a;
}
uint64_t mix(uint64_t a, uint64_t b = 0) {
    uint64_t z = g_seed ^ (a * 0x9E3779B97F4A7C15ull) ^ (b * 0xC2B2AE3D27D4EB4Full);
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
    return z ^ (z >> 31);
}

#define R D1_GAME_ABI
R uint8_t rf848f0() { log({1}); return uint8_t(mix(1)); }
R uint32_t rf83530(uint32_t* t, uint32_t w, uint32_t h, uint32_t d, uint32_t m, uint32_t f, uint32_t tile, uint32_t a, uint32_t b) {
    log({2, rel(t), w, h, d, m, f, tile, a, b});
    for (int i = 0; i < 8; ++i) t[i] = uint32_t(mix(2, i + uint64_t(t)));
    return uint32_t(mix(3, uint64_t(t)) % 0xF00 + 1);
}
R void* rb4a60(uint64_t bytes, uint32_t kind) {
    log({4, bytes, kind});
    uint8_t* p = g_mem + 0x3000 + g_used;
    g_used += 0x1000;
    return p;
}
R void* r12aa980(void* d, int c, size_t n) { log({5, rel(d), uint32_t(c), n}); return std::memset(d, c, n); }
R void rf841b0(uint32_t* t, uint32_t base) { log({6, rel(t), base - uint32_t(uint64_t(g_mem) >> 8)}); t[0] ^= base; }
R void rf839a0(uint32_t* t, uint32_t a) { log({7, rel(t), a}); t[3] ^= a; }
R void rf82bd0(uint32_t* s) { log({8, rel(s)}); for (int i = 0; i < 4; ++i) s[i] = uint32_t(mix(8, i)); }
R void rf82c00(uint32_t* s, uint32_t a) { log({9, rel(s), a}); s[0] += a; }
R void rf82d00(uint32_t* s, uint32_t a, uint32_t b) { log({10, rel(s), a, b}); s[1] += a * 3 + b; }
R void rf82cb0(uint32_t* s, uint32_t a, uint32_t b, uint32_t c) { log({11, rel(s), a, b, c}); s[2] += a + b * 5 + c * 7; }
R void rf82da0(uint32_t* s, uint32_t a, uint32_t b) { log({12, rel(s), a, b}); s[3] ^= a + b + 1; }
R void rf82d20(uint32_t* s, uint32_t a) { log({13, rel(s), a}); s[0] ^= a << 8; }
R void rf81ee0(uint32_t* s, uint32_t a) { log({14, rel(s), a}); s[1] ^= a + 0x100; }
R void rf82d40(uint32_t* s, uint32_t a) { log({15, rel(s), a}); s[2] ^= a + 0x1000; }
R void rf82c20(uint32_t* s, uint32_t a, uint32_t b) { log({16, rel(s), a, b}); s[3] += b - a; }
#undef R
}  // namespace

namespace d1 {  // the enhanced function's native calls (P0078): 30 a texture described, 31 its rows written
bool native_engine_texture_create(void* o, uint32_t h, uint32_t f, uint32_t w, uint32_t ht, uint32_t m) {
    log({30, rel(o), h, f, w, ht, m});
    return true;
}
void native_engine_texture_write(const void* o, const uint8_t* src, uint32_t stride, uint32_t row_bytes, uint32_t rows) {
    bool same = true;
    for (uint32_t k = 0; k < row_bytes; ++k) same = same && src[k] == src[0];
    log({31, rel(o), stride, row_bytes, rows, same ? src[0] : 0x1FFu});
}
namespace engine::gfx {
D1_GAME_ABI void device_default_resources_enhanced(GfxDevice*);
}
}  // namespace d1

extern "C" {
uint64_t probe_hook(int i) {
    const void* f[] = {(const void*)&rf848f0, (const void*)&rf83530, (const void*)&rb4a60, (const void*)&r12aa980,
                       (const void*)&rf841b0, (const void*)&rf839a0, (const void*)&rf82bd0, (const void*)&rf82c00,
                       (const void*)&rf82d00, (const void*)&rf82cb0, (const void*)&rf82da0, (const void*)&rf82d20,
                       (const void*)&rf81ee0, (const void*)&rf82d40, (const void*)&rf82c20};
    return uint64_t(f[i]);
}
uint64_t probe_mem() { return uint64_t(g_mem); }
uint64_t probe_mem_size() { return sizeof g_mem; }
uint64_t probe_device() { return uint64_t(g_device); }
void probe_case(uint64_t seed, uint64_t image) {
    g_seed = seed, g_image = image, g_log_n = 0, g_used = 0;
    for (size_t i = 0; i < sizeof g_mem; ++i) g_mem[i] = uint8_t(i * 7 + (seed & 0xFF));
}
uint32_t probe_log(uint64_t* out) {
    std::memcpy(out, g_log, g_log_n * 8);
    return g_log_n;
}
void recon_defaults() { d1::engine::gfx::device_default_resources(reinterpret_cast<d1::engine::gfx::GfxDevice*>(g_device)); }
void recon_defaults_enhanced() {
    d1::engine::gfx::device_default_resources_enhanced(reinterpret_cast<d1::engine::gfx::GfxDevice*>(g_device));
}
}
