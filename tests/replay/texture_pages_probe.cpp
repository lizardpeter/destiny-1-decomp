// The probe for verify_texture_pages.py: the reconstruction (engine/gfx/texture_pages.cpp), a tag table in probe
// memory and recorders for the console library's format conversion (007e3c40), format check (00f7dab0), tile mode
// (00f859b0), texture description (00f83530) and base address (00f841b0), and the tag allocator (000cdf40) and
// publish (000ce4b0). Recorders fail sometimes and write junk the callers must not depend on.
#include <cstdint>
#include <cstring>
#include <initializer_list>

#include "engine/gfx/texture_pages.h"

namespace {
constexpr size_t kMem = 0x10000;
alignas(64) uint8_t g_mem[kMem];
uint64_t g_log[4096];
uint32_t g_log_n;
uint64_t g_seed;
uint32_t g_calls;
void log(std::initializer_list<uint64_t> v) {
    for (uint64_t x : v)
        if (g_log_n < 4096) g_log[g_log_n++] = x;
}
// probe memory relative; anything else (a stack temporary) as 1
uint64_t rel(const void* p) {
    const uint64_t a = uint64_t(p);
    return a >= uint64_t(g_mem) && a < uint64_t(g_mem) + kMem ? 0x100000000ull + (a - uint64_t(g_mem)) : p ? 1 : 0;
}
uint64_t mix(uint64_t seed, uint64_t a) {
    uint64_t z = seed ^ (a * 0x9E3779B97F4A7C15ull);
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
    return z ^ (z >> 31);
}
uint64_t next() { return mix(g_seed, 1000 + g_calls++); }
D1_GAME_ABI uint32_t r_format(uint32_t f) { log({1, f}); return uint32_t(next()); }
D1_GAME_ABI bool r_valid(const uint32_t* df) { log({2, *df}); return next() % 6 != 0; }
D1_GAME_ABI void r_tile(uint32_t* tile, uint32_t mode, uint32_t df, uint32_t one) {
    log({3, mode, df, one});
    *tile = uint32_t(next());
}
D1_GAME_ABI uint64_t r_build(uint8_t* t, uint32_t w, uint32_t h, uint32_t d, uint32_t mips, uint32_t df, uint32_t tile, uint32_t a,
                             uint32_t b) {
    log({4, rel(t), w, h, d, mips, df, tile, a, b});
    for (int i = 0; i < 32; ++i) t[i] = uint8_t(next());
    const uint32_t align = 1u << (next() % 17);
    return uint64_t(align) << 32 | uint32_t(next() % 0x1000000);
}
D1_GAME_ABI void r_base(uint8_t* t, uint32_t base) {
    log({5, rel(t), base});
    std::memcpy(t + 8, &base, 4);
}
D1_GAME_ABI uint32_t r_alloc(int32_t a, int32_t b, uint64_t* at, int32_t d, int32_t e, int32_t f) {
    log({6, uint64_t(a), uint64_t(b), rel(at), uint64_t(d), uint64_t(e), uint64_t(f)});
    const uint64_t r = next();
    if (at) *at = mix(g_seed, 7) % 3 == 0 ? 0 : next();
    if (r % 9 == 0) return 0xFFFFFFFF;
    return uint32_t((r >> 8) % 4) << 13 | uint32_t((r >> 16) % 0x30);
}
D1_GAME_ABI void r_publish(uint32_t tag) { log({7, tag}); }
D1_GAME_ABI void* r_memory(uint64_t n, uint32_t kind) { log({10, n, kind}); return g_mem + 0x9000; }
D1_GAME_ABI void* r_copy(void* d, const void* s, uint64_t n) { log({11, rel(d), rel(s), n}); return d; }
D1_GAME_ABI void r_linear(uint8_t* t, uint32_t v) { log({12, rel(t), v}), t[15] ^= uint8_t(v); }
}  // namespace

namespace d1 {  // the enhanced functions' native calls (P0086, P0093), logged 8, 9 and 13
uint64_t native_texture_bytes(uint32_t format, uint32_t width, uint32_t height, uint32_t mips) {
    log({9, format, width, height, mips});
    return mix(g_seed, 9000) % 5 == 0 ? 0 : mix(g_seed, 9001) % 0x1000000 + 1;
}
void native_engine_texture_write(const void* object, const uint8_t* src, uint32_t stride, uint32_t row_bytes, uint32_t rows) {
    log({13, rel(object), rel(src), stride, row_bytes, rows});
}
bool native_engine_texture_create(void* object, uint32_t handle, uint32_t format, uint32_t width, uint32_t height, uint32_t mips) {
    log({8, rel(object), handle, format, width, height, mips});
    return next() % 5 != 0;
}
namespace engine::gfx {
D1_GAME_ABI uint32_t tag_texture_create_enhanced(int32_t dim, uint64_t flags, uint64_t a3, uint32_t format, uint64_t a5,
                                                 uint8_t mips, uint16_t w, uint16_t h, uint64_t memory);
D1_GAME_ABI uint64_t tag_texture_size_enhanced(int32_t, uint64_t, uint64_t, uint32_t, uint64_t, uint8_t, uint16_t, uint16_t);
D1_GAME_ABI bool strip_texture_build_enhanced(const uint8_t*, int32_t, const uint32_t*);
}
}  // namespace d1

extern "C" {
uint64_t probe_hook(int i) {
    const void* f[] = {(const void*)&r_format, (const void*)&r_valid, (const void*)&r_tile, (const void*)&r_build,
                       (const void*)&r_base, (const void*)&r_alloc, (const void*)&r_publish,
                       (const void*)&r_memory, (const void*)&r_copy, (const void*)&r_linear};
    return uint64_t(f[i]);
}
uint64_t probe_mem() { return uint64_t(g_mem); }
uint64_t probe_mem_size() { return kMem; }
uint64_t probe_tag_cell() { return uint64_t(g_mem + 0x10); }
// Patterned memory, the tag table, and the arguments: dim, flags, format, mips, w, h (sometimes 0), memory
// (sometimes 0), a page kind (0..2, sometimes other).
void probe_case(uint64_t seed, int64_t* args) {
    g_seed = seed, g_log_n = 0, g_calls = 0;
    for (size_t i = 0; i < kMem; ++i) g_mem[i] = uint8_t(mix(seed, i >> 3) >> ((i & 7) * 8));
    const uint64_t table = uint64_t(g_mem + 0x40);
    std::memcpy(g_mem + 0x10, &table, 8);
    for (int b = 0; b < 4; ++b) {
        const uint64_t base = uint64_t(g_mem + 0x400 + b * 0x1000);
        const int32_t size = 0x50, mask = (b & 1) ? -1 : 0;
        std::memcpy(g_mem + 0x40 + b * 0x40 + 0x10, &base, 8);
        std::memcpy(g_mem + 0x40 + b * 0x40 + 0x30, &size, 4);
        std::memcpy(g_mem + 0x40 + b * 0x40 + 0x34, &mask, 4);
        for (int e = 0; e < 0x30; ++e) {
            // (an indirect block's objects lie apart from their entries, which the object's words must not cover)
            const uint64_t gen = (b & 1) ? -(0x8000 + (mix(seed, 50 + e) % 2) * 0x1000) : mix(seed, 60 + e);
            std::memcpy(g_mem + 0x400 + b * 0x1000 + e * 0x50 + 8, &gen, 8);
        }
    }
    args[0] = mix(seed, 1) % 3 == 0 ? int32_t(mix(seed, 2)) : int32_t(mix(seed, 2) % 2);
    args[1] = int64_t(mix(seed, 3) % 4 == 0 ? mix(seed, 4) & ~8ull : mix(seed, 4) | 8);
    args[2] = int64_t(uint32_t(mix(seed, 5)));
    args[3] = int64_t(mix(seed, 6) % 6);
    args[4] = mix(seed, 7) % 8 == 0 ? 0 : int64_t(mix(seed, 8) % 0x10000);
    args[5] = mix(seed, 9) % 8 == 0 ? 0 : int64_t(mix(seed, 10) % 0x10000);
    args[6] = mix(seed, 11) % 2 == 0 ? 0 : int64_t(mix(seed, 12));
    args[7] = mix(seed, 13) % 5 == 0 ? int32_t(mix(seed, 14)) : int32_t(mix(seed, 14) % 3);
}
uint32_t probe_log(uint64_t* out) {
    std::memcpy(out, g_log, g_log_n * 8);
    return g_log_n;
}
uint64_t enhanced_size(const int64_t* a) {
    return d1::engine::gfx::tag_texture_size_enhanced(int32_t(a[0]), uint64_t(a[1]), 3, uint32_t(a[2]), 0, uint8_t(a[3]), uint16_t(a[4]), uint16_t(a[5]));
}
uint32_t strip(int enhanced, int32_t bytes, const uint32_t* tag) {
    using namespace d1::engine::gfx;
    return (enhanced ? strip_texture_build_enhanced : strip_texture_build)(g_mem + 0xA000, bytes, tag);
}
uint64_t probe_object(uint32_t tag) {
    uint64_t gen;
    const uint8_t* e = g_mem + 0x400 + (tag >> 13) * 0x1000 + (tag & 0x1FFF) * 0x50;
    std::memcpy(&gen, e + 8, 8);
    return uint64_t(e - g_mem) - ((tag >> 13 & 1) ? gen : 0);
}
uint64_t recon_size(const int64_t* a) {
    return d1::engine::gfx::tag_texture_size(int32_t(a[0]), uint64_t(a[1]), 3, uint32_t(a[2]), 0, uint8_t(a[3]), uint16_t(a[4]),
                                             uint16_t(a[5]));
}
uint32_t recon_create(const int64_t* a) {
    return d1::engine::gfx::tag_texture_create(int32_t(a[0]), uint64_t(a[1]), 3, uint32_t(a[2]), 0, uint8_t(a[3]), uint16_t(a[4]),
                                               uint16_t(a[5]), uint64_t(a[6]));
}
uint32_t recon_create_enhanced(const int64_t* a) {
    return d1::engine::gfx::tag_texture_create_enhanced(int32_t(a[0]), uint64_t(a[1]), 3, uint32_t(a[2]), 0, uint8_t(a[3]),
                                                        uint16_t(a[4]), uint16_t(a[5]), uint64_t(a[6]));
}
uint64_t recon_page_size(const int64_t* a) {
    return d1::engine::gfx::texture_page_size(int32_t(a[7]), uint16_t(a[4]), uint16_t(a[5]), uint8_t(a[3]));
}
uint32_t recon_page_create(const int64_t* a) {
    return d1::engine::gfx::texture_page_create(int32_t(a[7]), uint16_t(a[4]), uint16_t(a[5]), uint8_t(a[3]), uint64_t(a[6]));
}
}
