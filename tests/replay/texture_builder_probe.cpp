// The probe for verify_texture_builder.py: the reconstruction (engine/gfx/texture_builder.cpp), a tag table in
// probe memory (block 0: texture objects, block 1: their low-mip memory) and recorders for the build's
// begin and end (000e3d30, 000e3d50), the low-mip handle (000de470), the format query (00f846b0), the mip
// placement (007d6220), the tiling set-up (007d61e0) and the tiler (00f8a330).
#include <cstdint>
#include <cstring>
#include <initializer_list>

#include "engine/gfx/texture_builder.h"

namespace {
constexpr size_t kMem = 0x100000;
alignas(64) uint8_t g_mem[kMem];
uint64_t g_log[8192];
uint32_t g_log_n;
uint64_t g_seed;
uint32_t g_built;  // the texture being built: its low-mip handle always exists (the original reads it unchecked)
void log(std::initializer_list<uint64_t> v) {
    for (uint64_t x : v)
        if (g_log_n < 8192) g_log[g_log_n++] = x;
}
uint64_t rel(const void* p) { return p ? uint64_t(p) - uint64_t(g_mem) : ~0ull; }
uint64_t mix(uint64_t seed, uint64_t a) {
    uint64_t z = seed ^ (a * 0x9E3779B97F4A7C15ull);
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
    return z ^ (z >> 31);
}
// layout: tag cell 0x10, table 0x40; block 0 elements (0x80 bytes, 16 of them) at 0x400; block 1 elements
// (0x8000 bytes, 8 of them) at 0x10000; staging at 0x90000
constexpr uint64_t kTex = 0x400, kLow = 0x10000, kStaging = 0x90000;
D1_GAME_ABI void begin(int32_t owner, uint32_t tag) { log({1, uint64_t(uint32_t(owner)), tag}); }
D1_GAME_ABI void end(int32_t owner, uint32_t tag) { log({2, uint64_t(uint32_t(owner)), tag}); }
D1_GAME_ABI uint32_t low_handle(uint32_t tag) {
    log({3, tag});
    if (tag != g_built && mix(g_seed, 1000 + tag) % 6 == 0) return 0xFFFFFFFF;
    return 1u << 13 | uint32_t(mix(g_seed, 2000 + tag) % 8);
}
D1_GAME_ABI uint8_t format(const void* tex) {
    log({4, rel(tex)});
    return static_cast<const uint8_t*>(tex)[0x32];
}
D1_GAME_ABI void place(void* tex, uint32_t mip, uint64_t* off, uint64_t* size) {
    log({5, rel(tex), mip});
    *off = uint64_t(mip) * 0x2000 + mix(g_seed, 3000 + mip) % 0x100 * 4;
    *size = 0x2000;
}
D1_GAME_ABI bool tiling(void* tex, void* params, uint32_t mip, int32_t z) {
    log({6, rel(tex), mip, uint64_t(uint32_t(z))});
    for (int i = 0; i < 0x28; ++i) static_cast<uint8_t*>(params)[i] = uint8_t(mix(g_seed, 4000 + mip * 64 + i));
    return true;
}
D1_GAME_ABI uint64_t tile(void* dst, const void* src, const void* params) {
    uint64_t h = 0;
    for (int i = 0; i < 0x28; ++i) h = h * 131 + static_cast<const uint8_t*>(params)[i];
    uint64_t sh = 0;
    for (int i = 0; i < 0x2000; ++i) sh = sh * 131 + static_cast<const uint8_t*>(src)[i];
    log({7, rel(dst), rel(src), h, sh});
    return 0;
}
}  // namespace

extern "C" {
uint64_t probe_hook(int i) {
    const void* f[] = {reinterpret_cast<const void*>(&begin), reinterpret_cast<const void*>(&end),
                       reinterpret_cast<const void*>(&low_handle), reinterpret_cast<const void*>(&format),
                       reinterpret_cast<const void*>(&place), reinterpret_cast<const void*>(&tiling),
                       reinterpret_cast<const void*>(&tile)};
    return uint64_t(f[i]);
}
uint64_t probe_mem() { return uint64_t(g_mem); }
uint64_t probe_mem_size() { return kMem; }
uint64_t probe_tag_cell() { return uint64_t(g_mem + 0x10); }
uint64_t probe_staging() { return uint64_t(g_mem + kStaging); }
uint64_t probe_parts() { return uint64_t(g_mem + 0x8000); }
// Patterned memory, the tag table, texture objects (sometimes matching their part), up to 4 parts.
// args: owner, texture tag, count, first mip.
void probe_case(uint64_t seed, int64_t* args) {
    g_seed = seed, g_log_n = 0;
    for (size_t i = 0; i < kMem; ++i) g_mem[i] = uint8_t(mix(seed, i >> 3) >> ((i & 7) * 8));
    const uint64_t table = uint64_t(g_mem + 0x40);
    std::memcpy(g_mem + 0x10, &table, 8);
    for (int b = 0; b < 2; ++b) {
        const uint64_t base = uint64_t(g_mem + (b ? kLow : kTex));
        const int32_t size = b ? 0x8000 : 0x80, mask = 0;
        std::memcpy(g_mem + 0x40 + b * 0x40 + 0x10, &base, 8);
        std::memcpy(g_mem + 0x40 + b * 0x40 + 0x30, &size, 4);
        std::memcpy(g_mem + 0x40 + b * 0x40 + 0x34, &mask, 4);
    }
    const uint32_t count = uint32_t(mix(seed, 1) % 5);
    auto* parts = reinterpret_cast<d1::engine::gfx::TextureBuildPart*>(g_mem + 0x8000);
    for (uint32_t i = 0; i < count; ++i) {
        auto& p = parts[i];
        p.source = mix(seed, 10 + i) % 5 == 0 ? 0xFFFFFFFF : uint32_t(mix(seed, 11 + i) % 16);
        p.width = uint32_t(mix(seed, 12 + i) % 32 + 1);
        p.height = uint32_t(mix(seed, 13 + i) % 32 + 1);
        p.pitch = uint32_t(mix(seed, 14 + i) % 64 + 1);
        p.x = uint32_t(mix(seed, 15 + i) % 32);
        p.y = uint32_t(mix(seed, 16 + i) % 32);
        p.format = uint32_t(mix(seed, 17 + i) % 4);
        if (p.source != 0xFFFFFFFF && mix(seed, 18 + i) % 3 != 0) {  // a source that matches the part
            uint8_t* t = g_mem + kTex + p.source * 0x80;
            const uint16_t w = uint16_t(p.width), h = uint16_t(p.height);
            std::memcpy(t + 0x28, &w, 2), std::memcpy(t + 0x2a, &h, 2);
            const uint32_t dw = p.format == 1 ? 4 : p.format == 3 ? 0 : 2;
            t[0x30] = uint8_t(mix(seed, 19 + i) % 8 == 0 ? 3 : dw * 2);
            t[0x31] = uint8_t(mix(seed, 20 + i) % 8 == 0 ? 4 : 5);
            t[0x32] = uint8_t(mix(seed, 21 + i) % 8 == 0 ? 0 : p.format == 1 ? 0x27 : p.format == 3 ? 0 : 0x23);
        }
    }
    args[0] = int64_t(uint32_t(mix(seed, 2)));
    args[1] = int64_t(uint32_t(mix(seed, 3) % 16));
    g_built = uint32_t(args[1]);
    args[2] = count;
    args[3] = int64_t(mix(seed, 4) % 6);
}
uint32_t probe_log(uint64_t* out) {
    std::memcpy(out, g_log, g_log_n * 8);
    return g_log_n;
}
void recon_build(const int64_t* a) {
    d1::engine::gfx::texture_build(int32_t(a[0]), g_mem + kStaging, uint32_t(a[1]),
                                   reinterpret_cast<const d1::engine::gfx::TextureBuildPart*>(g_mem + 0x8000),
                                   int32_t(a[2]), int32_t(a[3]));
}
}
