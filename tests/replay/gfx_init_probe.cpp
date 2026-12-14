// The probe for verify_gfx_init.py: the reconstruction of gfx_device_init (007e40a0, in
// engine/gfx/device_context.cpp) and a recorder for each of its callees. Recorders log their calls (pointers
// relative to the probe's memory or the image) and return what the case's seed decides; the allocators hand
// out probe memory, and some of the built-in shaders' allocations fail.
#include <cstdarg>
#include <cstdint>
#include <cstring>
#include <initializer_list>

#include "engine/gfx/device_context.h"

namespace {
uint64_t g_log[4096];
uint32_t g_log_n;
uint64_t g_seed, g_image;
alignas(64) uint8_t g_mem[0x60000];  // device (0x3000), globals (0x13438 at 0x3000), then the allocations
uint8_t* const g_device = g_mem;
uint8_t* const g_globals = g_mem + 0x3000;
uint8_t* const g_arena = g_mem + 0x17000;
uint32_t g_used, g_ordinal;
bool g_after_indices;
uint32_t g_reports;  // (error reports since the start: the cases where video out failed to open, both sides)
alignas(16) uint8_t g_blob[0x400];  // (what 00f8e910 points its parse at: header, then code)

void log(std::initializer_list<uint64_t> v) {
    for (uint64_t x : v)
        if (g_log_n < 4096) g_log[g_log_n++] = x;
}
uint64_t rel(const void* p) {
    const uint64_t a = uint64_t(p);
    if (a >= uint64_t(g_mem) && a < uint64_t(g_mem) + sizeof g_mem) return 0x1000000000ull + (a - uint64_t(g_mem));
    if (a >= uint64_t(g_blob) && a < uint64_t(g_blob) + sizeof g_blob) return 0x2000000000ull + (a - uint64_t(g_blob));
    if (a >= g_image && a < g_image + 0x10000000) return a - g_image;
    return a ? 0x3000000000ull : 0;  // (the caller's stack: only whether it is set)
}
uint64_t mix(uint64_t a, uint64_t b = 0) {
    uint64_t z = g_seed ^ (a * 0x9E3779B97F4A7C15ull) ^ (b * 0xC2B2AE3D27D4EB4Full);
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
    return z ^ (z >> 31);
}
void* allocate(uint64_t bytes, uint32_t kind, int code) {
    ++g_ordinal;
    log({uint64_t(code), bytes, kind});
    if (g_after_indices && mix(500, g_ordinal) % 9 == 0) return nullptr;  // (a built-in shader's allocation fails)
    if (bytes == 0x20000) g_after_indices = true;
    if (g_used + bytes + 64 > 0x48000) return nullptr;
    uint8_t* p = g_arena + g_used;
    g_used = (g_used + uint32_t(bytes) + 63) & ~63u;
    return p;
}

#define R D1_GAME_ABI
R uint32_t rf7d5a0(uint32_t a) { log({1, a}); return uint32_t(mix(1)); }
R uint32_t rf8a990() { log({2}); return uint32_t(mix(2) % 0x1000 + 0x100); }
R void* rb48f0(uint64_t bytes, uint32_t kind) { return allocate(bytes, kind, 3); }
R uint32_t rf2bb0(const void* name) { log({4, rel(name)}); return uint32_t(mix(4)); }
R void rf6550() { log({5}); }
R void rf8eba0(void* c, void* dcb, void* mem, uint32_t bytes, uint64_t a, uint64_t b, uint64_t s0, uint32_t s1) {
    log({6, rel(c), rel(dcb), uint64_t(mem), bytes, a, b, s0, s1});
    for (int i = 0; i < 0x40; ++i) static_cast<uint8_t*>(c)[i] = uint8_t(mix(6, i + uint64_t(c)));
}
R void rf859b0(uint32_t* out, uint32_t a, uint32_t b, uint32_t c) { log({7, rel(out) != 0, a, b, c}); *out = uint32_t(mix(7, a ^ b)); }
R void r7ed1c0(uint8_t* out) { log({8, rel(out) != 0}); for (int i = 0; i < 6; ++i) out[i] = uint8_t(mix(8, i)); }
R void r8180f0(void* d, uint64_t a, uint64_t b, uint64_t c) { log({9, rel(d), a, b, c}); }
R uint32_t rf81f80(uint32_t* rt, uint32_t w, uint32_t h, uint32_t a, uint32_t f, uint32_t cf, uint32_t s0, uint32_t s1, uint64_t s2, uint64_t s3) {
    log({10, rel(rt), w, h, a, f, cf, s0, s1, s2, s3});
    for (int i = 0; i < 11; ++i) rt[i] = uint32_t(mix(10, i + uint64_t(rt)));
    return uint32_t(mix(11, uint64_t(rt)) % 0x300 + 0x40);
}
R void* rb4a60(uint64_t bytes, uint32_t kind) { return allocate(bytes, kind, 12); }
R void rc2e290(void* rt, uint32_t base) { log({13, rel(rt), base - uint32_t(uint64_t(g_mem) >> 8)}); }
R void rf82aa0(void* rt, uint32_t a) { log({14, rel(rt), a}); }
R void r417af0(void* rt, uint32_t a) { log({15, rel(rt), a}); }
R int32_t r12aba90(int32_t a, int32_t b, int32_t c, const void* d) {
    log({16, uint32_t(a), uint32_t(b), uint32_t(c), rel(d)});
    return mix(16) % 4 == 0 ? -int32_t(mix(17) % 0x7FFFFF + 1) : int32_t(mix(18) % 3);
}
R void rreport(int a, const char* msg, ...) {
    va_list ap;
    va_start(ap, msg);
    const int v = va_arg(ap, int);
    va_end(ap);
    log({17, uint32_t(a), rel(msg), uint32_t(v)});
    ++g_reports;
}
R int32_t r12abaa0(void** q, const char* name) { log({18, rel(q), rel(name)}); *q = reinterpret_cast<void*>(0x7150 + (mix(18) & 0xF0)); return 0; }
R int32_t rf84780(void* q, uint64_t id, void* u) { log({19, uint64_t(q), id, uint64_t(u)}); return 0; }
R int32_t r12abab0(void* q, int32_t h, void* u) { log({20, uint64_t(q), uint32_t(h), uint64_t(u)}); return 0; }
R void r12abac0(uint32_t* attr, uint32_t f, uint32_t t, uint32_t a, uint32_t w, uint32_t h, uint32_t pitch) {
    log({21, rel(attr) != 0, f, t, a, w, h, pitch});
    const uint32_t v[10] = {f, t, a, w, h, pitch, 0, 0, 0, 0};
    std::memcpy(attr, v, 40);
}
R int32_t r12aba60(int32_t h, int32_t rate) { log({22, uint32_t(h), uint32_t(rate)}); return 0; }
R uint32_t r263ef0(const uint32_t* rt) { log({23, rel(rt)}); return rt[2] & 0x3FFF; }
R uint32_t rf82690(const uint32_t* rt) { log({24, rel(rt)}); return rt[3] & 0x3FFF; }
R int32_t rf82ad0(const uint32_t* rt) { log({25, rel(rt)}); return int32_t(rt[4] & 0x7FF); }
R int32_t r12abad0(int32_t h, int32_t start, const uint64_t* addrs, int32_t n, const uint32_t* attr) {
    log({26, uint32_t(h), uint32_t(start), rel(reinterpret_cast<void*>(addrs[0])), rel(reinterpret_cast<void*>(addrs[1])),
         rel(reinterpret_cast<void*>(addrs[2])), uint32_t(n), attr[0], attr[1], attr[2], attr[3], attr[4], attr[5]});
    return 0;
}
R uint16_t rb0730(uint32_t a, uint32_t b, uint32_t c, uint32_t d, const char* name) { log({27, a, b, c, d, rel(name)}); return uint16_t(mix(27)); }
R void* r7e4fd0(const void* blob) { log({28, rel(blob)}); return reinterpret_cast<void*>(0x9000 + (mix(28, uint64_t(blob)) & 0xFF0)); }
R void rf8e910(void** out, const void* blob) {
    log({29, rel(out) != 0, rel(blob)});
    const uint64_t k = uint64_t(blob);
    uint8_t* header = g_blob + (mix(29, k) % 4) * 0x40;
    for (int i = 0; i < 0x40; ++i) header[i] = uint8_t(mix(30, k + i));
    header[3] = uint8_t(mix(31, k) % 8);  // (header[0] >> 24: user registers)
    out[0] = header;
    out[1] = g_blob + 0x100 + (mix(32, k) % 8) * 0x20;
    const uint32_t bytes = uint32_t(mix(33, k) % 0x100 + 4);
    std::memcpy(&out[2], &bytes, 4);
}
R void* rb49b0(uint64_t bytes, uint32_t kind) { return allocate(bytes, kind, 34); }
R void r7e5220(void* d) { log({35, rel(d)}); }
R void r7dc7b0(void* d) { log({36, rel(d)}); }
R void r5c750(const char* msg, int v) { log({37, rel(msg), uint32_t(v)}); }
R void* r12aa980(void* d, int c, size_t n) { return std::memset(d, c, n); }
R void* r12aa7c0(void* d, const void* s, size_t n) { return std::memcpy(d, s, n); }
#undef R
}  // namespace

extern "C" {
uint64_t probe_hook(int i) {
    const void* f[] = {(const void*)&rf7d5a0, (const void*)&rf8a990, (const void*)&rb48f0, (const void*)&rf2bb0, (const void*)&rf6550,
                       (const void*)&rf8eba0, (const void*)&rf859b0, (const void*)&r7ed1c0, (const void*)&r8180f0, (const void*)&rf81f80,
                       (const void*)&rb4a60, (const void*)&rc2e290, (const void*)&rf82aa0, (const void*)&r417af0, (const void*)&r12aba90,
                       (const void*)&r12abaa0, (const void*)&rf84780, (const void*)&r12abab0, (const void*)&r12abac0,
                       (const void*)&r12aba60, (const void*)&r263ef0, (const void*)&rf82690, (const void*)&rf82ad0, (const void*)&r12abad0,
                       (const void*)&rb0730, (const void*)&r7e4fd0, (const void*)&rf8e910, (const void*)&rb49b0, (const void*)&r7e5220,
                       (const void*)&r7dc7b0, (const void*)&r5c750, (const void*)&r12aa980, (const void*)&r12aa7c0};
    return uint64_t(f[i]);
}
uint64_t probe_report() { return uint64_t(&rreport); }
uint32_t probe_reports() { return g_reports; }
uint64_t probe_mem() { return uint64_t(g_mem); }
uint64_t probe_mem_size() { return sizeof g_mem; }
void probe_case(uint64_t seed, uint64_t image) {
    g_seed = seed, g_image = image, g_log_n = 0, g_used = 0, g_ordinal = 0, g_after_indices = false;
    for (size_t i = 0; i < sizeof g_mem; ++i) g_mem[i] = uint8_t(i * 7 + (seed & 0xFF));
    for (size_t i = 0; i < sizeof g_blob; ++i) g_blob[i] = uint8_t(i * 13 + (seed >> 8 & 0xFF));  // (a header copy reads past its slot)
    const uint64_t mem0 = 0x5000 + (mix(40) & 0xFF00), mem1 = 0x6000 + (mix(41) & 0xFF00);
    const uint32_t bytes = uint32_t(mix(42) % 0x10000);
    std::memcpy(g_globals + 8, &mem0, 8), std::memcpy(g_globals + 0x10, &mem1, 8), std::memcpy(g_globals + 0x18, &bytes, 4);
}
uint32_t probe_log(uint64_t* out) {
    std::memcpy(out, g_log, g_log_n * 8);
    return g_log_n;
}
bool recon_init() {
    return d1::engine::gfx::gfx_device_init(reinterpret_cast<d1::engine::gfx::GfxDevice*>(g_device),
                                             reinterpret_cast<d1::engine::gfx::GfxGlobals*>(g_globals));
}
uint64_t probe_device() { return uint64_t(g_device); }
uint64_t probe_globals() { return uint64_t(g_globals); }
}
