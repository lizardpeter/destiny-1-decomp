// The probe for verify_resource_callbacks.py: the reconstruction (engine/gfx/resource_callbacks.cpp), a tag table
// and resource objects in probe memory, and recorders for what the leaves call (the T#, vertex and index buffer
// setters, the V# setter, the empty address check) and, for the dispatchers' cases, for the leaves themselves.
#include <cstdint>
#include <cstring>
#include <initializer_list>

#include "engine/gfx/resource_callbacks.h"

namespace d1::engine::gfx {  // the enhanced overrides (P0073)
D1_GAME_ABI bool gfx_resource_rebind_enhanced(uint32_t, uint32_t, uint64_t);
D1_GAME_ABI bool texture_bind_enhanced(uint32_t, uint64_t);
D1_GAME_ABI bool texture_rebind_enhanced(uint32_t, uint64_t);
D1_GAME_ABI bool vertex_buffer_bind_enhanced(uint32_t, uint64_t);
D1_GAME_ABI bool vertex_buffer_rebind_enhanced(uint32_t, uint64_t);
D1_GAME_ABI bool index_buffer_bind_enhanced(uint32_t, uint64_t);
D1_GAME_ABI bool index_buffer_rebind_enhanced(uint32_t, uint64_t);
D1_GAME_ABI bool pixel_shader_bind_enhanced(uint32_t, uint64_t);
D1_GAME_ABI bool vertex_shader_bind_enhanced(uint32_t, uint64_t);
D1_GAME_ABI void gfx_texture_set_resident_mips_enhanced(uint32_t, uint64_t, uint64_t);
D1_GAME_ABI void texture_release_enhanced(uint32_t);
D1_GAME_ABI bool texture_resident_enhanced(uint32_t);
}  // namespace d1::engine::gfx

namespace {
constexpr size_t kObject = 0x600, kElements = 8, kPools = 4;
alignas(64) uint8_t g_mem[0x40 + kPools * 0x40 + kPools * kElements * kObject + 0x100];
uint8_t* const g_cell = g_mem;            // what *01a238a0 points at: the table's address
uint8_t* const g_table = g_mem + 0x40;    // kPools blocks of 0x40 bytes
uint8_t* const g_objects = g_mem + 0x40 + kPools * 0x40;
uint64_t g_log[4096];
uint32_t g_log_n, g_calls;
uint64_t g_seed;
void log(std::initializer_list<uint64_t> v) {
    for (uint64_t x : v)
        if (g_log_n < 4096) g_log[g_log_n++] = x;
}
uint64_t rel(const void* p) {
    const uint64_t a = uint64_t(p);
    return a >= uint64_t(g_mem) && a < uint64_t(g_mem) + sizeof g_mem ? 0x1000000000ull + (a - uint64_t(g_mem)) : a;
}
uint64_t mix(uint64_t a, uint64_t b = 0) {
    uint64_t z = g_seed ^ (a * 0x9E3779B97F4A7C15ull) ^ (b * 0xC2B2AE3D27D4EB4Full);
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
    return z ^ (z >> 31);
}
// (each recorder changes the object, so a write the leaf makes after the call is told from one before it)
#define R D1_GAME_ABI
R void r7d59f0(uint64_t a) { log({1, a}); }
R uint64_t r7d61a0(uint8_t* t, uint64_t a) { log({2, rel(t), a}); t[0x30] ^= 0x11; return mix(2, g_calls++); }
R uint64_t r7d64a0(uint8_t* b, uint64_t a) { log({3, rel(b), a}); b[0x34] ^= 0x22; return mix(3, g_calls++); }
R uint64_t r162b80(uint8_t* b, uint32_t n, uint64_t r) { log({4, rel(b), n, r}); b[0x35] ^= 0x33; return mix(4, g_calls++); }
R uint64_t r7d27d0(uint8_t* b, uint32_t n, uint64_t a, uint32_t w) { log({5, rel(b), n, a, w}); b[0x36] ^= 0x44; return mix(5, g_calls++); }
R uint64_t r781e0(uint8_t* b, uint64_t a) { log({6, rel(b), a}); b[0x37] ^= 0x55; return mix(6, g_calls++); }
R uint64_t rf7d050(uint8_t* b, uint64_t a) { log({7, rel(b), a}); b[0x38] ^= 0x66; return mix(7, g_calls++); }
// the leaves, for the dispatchers' cases (the log's first value: 20 + the leaf's index in kLeaves)
template <int I>
R bool rleaf(uint32_t h, uint64_t a) { log({uint64_t(20 + I), h, a}); return mix(20 + I, g_calls++) & 1; }
R uint64_t r73d50(uint8_t* o, uint64_t a) { log({40, rel(o), a}); return mix(40, g_calls++); }
// the T# functions gfx_texture_set_resident_mips and texture_release call (logged 60-70)
R void rf82e30(uint8_t* t) { log({60, rel(t)}); t[0x3c] ^= 1; }
R void rf841f0(uint8_t* t) { log({61, rel(t)}); t[0x3d] ^= 2; }
R void rf841d0(uint8_t* t) { log({62, rel(t)}); t[0x3e] ^= 4; }
R uint32_t rf846b0(uint8_t* t) { log({63, rel(t)}); return uint32_t(mix(63, g_calls++)); }
R uint32_t rf84620(uint8_t* t) { log({64, rel(t)}); return uint32_t(mix(64, g_calls++)); }
R uint32_t rf84690(uint8_t* t) { log({65, rel(t)}); return uint32_t(mix(65, g_calls++)); }
R void rf83530(uint8_t* t, uint32_t w, uint32_t h, uint32_t d, uint32_t l, uint32_t a, uint32_t b, uint32_t c, uint32_t f) {
    log({66, rel(t), w, h, d, l, a, b, c, f});
}
R void rf83ab0(uint8_t* t, uint32_t w, uint32_t h, uint32_t d, uint32_t l, uint32_t a, uint32_t b) { log({67, rel(t), w, h, d, l, a, b}); }
R void rf841b0(uint8_t* t, uint32_t base) { log({68, rel(t), base}); }
// (the last mip: often the one the texture's bound count (+0x31) says is the last, so it is fully resident)
R uint32_t rf84640(uint8_t* t) { log({69, rel(t)}); const uint64_t r = mix(69, g_calls++); return r % 2 ? uint32_t(t[0x31] - 1) | uint32_t(r & ~0xFFull) : uint32_t(r); }
R uint32_t r57e60(uint8_t* t) { log({70, rel(t)}); return uint32_t(mix(70, g_calls++)); }
R void r7d4480(uint32_t h, uint64_t low, uint64_t high) { log({71, h, low, high}); }
R void r7d43e0(uint32_t h) { log({72, h}); }
#undef R
}  // namespace
// The enhanced leaves' native calls (logged 50-54). The texture's makes the change the T# setter's recorder
// makes, so the memory compares with the faithful leaf's.
namespace d1 {
namespace button_pictures {
uint64_t bound(uint32_t, uint64_t address) { return address; }
void released(uint32_t) {}
}
void native_texture_bound(void* o, uint32_t h, uint64_t a, bool repoint) {
    log({50, rel(o), h, a, repoint});
    if (o) static_cast<uint8_t*>(o)[0x30] ^= 0x11;
}
void native_buffer_bound(void* o, uint32_t h, bool index, bool repoint) { log({51, rel(o), h, index, repoint}); }
void native_shader_bound(void* o, uint32_t h, uint64_t a, bool vs, bool repoint) { log({52, rel(o), h, a, vs, repoint}); }
void native_resource_publish_begin() { log({53}); }
void native_texture_mips(void* o, uint32_t h, uint64_t low, uint64_t high) { log({55, rel(o), h, low, high}); }
bool native_texture_resident(const void* o) { const bool r = mix(56, g_calls++) & 1; log({56, rel(o), r}); return r; }
void native_resource_publish_end() { log({54}); }
}  // namespace d1

extern "C" {
// 0: 007d59f0, 007d61a0, 007d64a0, 00162b80, 007d27d0, 000781e0, 00f7d050; 7..: the leaves (verify's LEAVES), then 00073d50
uint64_t probe_hook(int i) {
    const void* f[] = {(const void*)&r7d59f0, (const void*)&r7d61a0, (const void*)&r7d64a0, (const void*)&r162b80,
                       (const void*)&r7d27d0, (const void*)&r781e0, (const void*)&rf7d050,
                       (const void*)&rleaf<0>, (const void*)&rleaf<1>, (const void*)&rleaf<2>, (const void*)&rleaf<3>,
                       (const void*)&rleaf<4>, (const void*)&rleaf<5>, (const void*)&rleaf<6>, (const void*)&rleaf<7>,
                       (const void*)&rleaf<8>, (const void*)&rleaf<9>, (const void*)&rleaf<10>, (const void*)&rleaf<11>,
                       (const void*)&rleaf<12>, (const void*)&rleaf<13>, (const void*)&rleaf<14>, (const void*)&r73d50,
                       // 23..: verify's MIP_CALLEES, then 007d4480 and 007d43e0
                       (const void*)&rf82e30, (const void*)&rf841f0, (const void*)&rf841d0, (const void*)&rf846b0,
                       (const void*)&rf84620, (const void*)&rf84690, (const void*)&rf83530, (const void*)&rf83ab0,
                       (const void*)&rf841b0, (const void*)&rf84640, (const void*)&r57e60, (const void*)&r7d4480,
                       (const void*)&r7d43e0};
    return uint64_t(f[i]);
}
uint64_t probe_mem() { return uint64_t(g_mem); }
uint64_t probe_mem_size() { return sizeof g_mem; }
uint64_t probe_tag_cell() { return uint64_t(g_cell); }
uint32_t probe_log(uint64_t* out) {
    std::memcpy(out, g_log, g_log_n * 8);
    return g_log_n;
}
// A case: the tag table (pools 0..3; odd pools subtract the element's +8 from its address, some elements
// resolving to a null object), random objects; returns a handle (sometimes -1, sometimes a null object's). type: the leaf's (1: texture_bind).
uint32_t probe_case(uint64_t seed, uint32_t type) {
    g_seed = seed, g_log_n = 0, g_calls = 0;
    const uint64_t table = uint64_t(g_table);
    std::memcpy(g_cell, &table, 8);
    for (size_t i = 0; i < kPools * kElements * kObject; ++i) g_objects[i] = uint8_t(mix(10, i));
    for (uint32_t p = 0; p < kPools; ++p) {
        uint8_t* b = g_table + p * 0x40;
        const uint64_t base = uint64_t(g_objects + p * kElements * kObject);
        const uint32_t stride = kObject;
        const int32_t mask = (p & 1) ? -1 : 0;
        std::memcpy(b + 0x10, &base, 8), std::memcpy(b + 0x30, &stride, 4), std::memcpy(b + 0x34, &mask, 4);
        for (uint32_t e = 0; e < kElements; ++e) {
            uint8_t* el = g_objects + (p * kElements + e) * kObject;
            // (odd pools: the object is the element less 0x40, or null when the element holds its own address)
            const uint64_t gen = (p & 1) ? (e == 7 ? uint64_t(el) : 0x40) : uint64_t(mix(11, e));
            std::memcpy(el + 8, &gen, 8);
        }
    }
    const uint32_t pool = uint32_t(mix(12) % kPools), element = uint32_t(1 + mix(13) % (kElements - 2));
    uint8_t* obj = g_objects + (pool * kElements + element) * kObject - ((pool & 1) ? 0x40 : 0);
    if (type == 4) {  // (a vertex buffer's stride is never 0: the original divides by it)
        uint32_t stride = 1 + uint32_t(mix(14) % 64);
        std::memcpy(obj + 4, &stride, 4);
    }
    if (type == 9 && mix(16) % 3 == 0) {  // (a vertex shader of kind 2 keeps no address after its program)
        const int32_t kind = 2;
        std::memcpy(obj + 0x10, &kind, 4);
    }
    if (type == 1) {  // (a texture: its kind 1-3 at +0x40, sometimes not streamed (+0x34), +0x35 either way)
        const uint32_t kind = 1 + uint32_t(mix(17) % 3);
        std::memcpy(obj + 0x40, &kind, 4);
        if (mix(18) % 4 == 0) obj[0x34] = 0;
        if (mix(19) % 3 == 0) { obj[0x28] = uint8_t(mix(20) % 6); obj[0x29] = 0; }  // (small widths: the low chain's minimum)
        if (mix(21) % 3 == 0) { obj[0x2c] = uint8_t(mix(22) % 6); obj[0x2d] = 0; }  // (and small depths)
    }
    const uint64_t pick = mix(15) % 10;
    // (-1 only for the leaves that check it first, a null object only for those that check the object: the
    // others resolve it regardless, as the original does)
    const bool checks_handle = type == 4 || type == 6, checks_object = type != 1 && !checks_handle;
    if (pick == 0 && checks_handle) return 0xFFFFFFFF;
    if (pick == 1 && (pool & 1) && checks_object) return pool << 13 | 7;
    return pool << 13 | element;
}
// the leaves in verify's LEAVES order
bool recon_leaf(uint32_t i, uint32_t h, uint64_t a) {
    using namespace d1::engine::gfx;
    D1_GAME_ABI bool (*const f[])(uint32_t, uint64_t) = {
        texture_bind, texture_rebind, vertex_buffer_bind, vertex_buffer_rebind, index_buffer_bind, index_buffer_rebind,
        buffer_bind, pixel_shader_bind, vertex_shader_bind, geometry_shader_bind, geometry_shader_rebind, shader_bind_11,
        shader_bind_12};
    return f[i](h, a);
}
// the enhanced leaves: 0 texture_bind, 1 texture_rebind, 2..5 the buffers' (verify's order), 7 pixel, 8 vertex
// shader; 100: the enhanced re-point callback
bool recon_enhanced(uint32_t i, uint32_t type, uint32_t h, uint64_t a) {
    using namespace d1::engine::gfx;
    switch (i) {
    case 0: return texture_bind_enhanced(h, a);
    case 1: return texture_rebind_enhanced(h, a);
    case 2: return vertex_buffer_bind_enhanced(h, a);
    case 3: return vertex_buffer_rebind_enhanced(h, a);
    case 4: return index_buffer_bind_enhanced(h, a);
    case 5: return index_buffer_rebind_enhanced(h, a);
    case 7: return pixel_shader_bind_enhanced(h, a);
    case 8: return vertex_shader_bind_enhanced(h, a);
    default: return gfx_resource_rebind_enhanced(type, h, a);
    }
}
uint64_t recon_mips_enhanced(uint32_t i, uint32_t h, uint64_t low, uint64_t high) {
    using namespace d1::engine::gfx;
    if (i == 0) gfx_texture_set_resident_mips_enhanced(h, low, high);
    else if (i == 1) texture_release_enhanced(h);
    else return texture_resident_enhanced(h);
    return 0;
}
// the release and mip callbacks: 0 gfx_texture_set_resident_mips, 1 texture_release, 2 texture_resident, 3 resource_flags,
// 4 gfx_resource_release
uint64_t recon_mips(uint32_t i, uint32_t type, uint32_t h, uint64_t low, uint64_t high) {
    using namespace d1::engine::gfx;
    uint32_t a = 0x5A5A5A5A, b = 0xA5A5A5A5;
    switch (i) {
    case 0: gfx_texture_set_resident_mips(h, low, high); return 0;
    case 1: texture_release(h); return 0;
    case 2: return texture_resident(h);
    case 3: resource_flags(h, &a, &b); return uint64_t(a) << 32 | b;
    default: gfx_resource_release(type, h); return 0;
    }
}
bool recon_dispatch(uint32_t rebind, uint32_t type, uint32_t h, uint64_t a) {
    return rebind ? d1::engine::gfx::gfx_resource_rebind(type, h, a) : d1::engine::gfx::gfx_resource_bind(type, h, a);
}
}
