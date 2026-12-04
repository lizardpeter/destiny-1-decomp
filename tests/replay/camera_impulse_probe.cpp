// The probe for verify_camera_impulse.py: the reconstruction (omaha/player_control/camera_impulse.cpp) and a
// recorder for every callee of 00900ad0, the impulses and the tag table it reads. Recorders log their calls
// (floats as bits, pointers relative to the probe) and return values that depend only on the case's seed.
#include <cmath>
#include <cstdint>
#include <cstring>
#include <initializer_list>

#include "omaha/player_control/camera_impulse.h"

namespace {
uint64_t g_log[4096];
uint32_t g_log_n;
uint64_t g_seed;
alignas(64) uint8_t g_mem[0x8000];
uint8_t* const g_impulses = g_mem;          // CameraImpulses (0x2c0)
uint8_t* const g_table = g_mem + 0x400;     // tag table: 4 pools of 0x40
uint8_t* const g_tags = g_mem + 0x800;      // tag data, 0x40 per tag, 8 per pool
uint8_t* g_table_ptr = g_table;             // *01a238a0 points here

void log(std::initializer_list<uint64_t> v) {
    for (uint64_t x : v)
        if (g_log_n < 4096) g_log[g_log_n++] = x;
}
uint64_t fb(float f) { uint32_t u; std::memcpy(&u, &f, 4); return u; }
uint64_t rel(const void* p) {
    const uint64_t a = uint64_t(p);
    if (a >= uint64_t(g_mem) && a < uint64_t(g_mem) + sizeof g_mem) return 0x1000000000ull + (a - uint64_t(g_mem));
    return 0xdead;
}
uint64_t mix(uint64_t a, uint64_t b = 0, uint64_t c = 0) {
    uint64_t z = g_seed ^ (a * 0x9E3779B97F4A7C15ull) ^ (b * 0xC2B2AE3D27D4EB4Full) ^ (c * 0x165667B19E3779F9ull);
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
    return z ^ (z >> 31);
}
float rf(uint64_t a, uint64_t b = 0, uint64_t c = 0, float lo = -1.0f, float hi = 1.0f) {
    const uint64_t r = mix(a, b, c);
    switch (r % 11) {
    case 0: return 0.0f;
    case 1: return -0.0f;
    default: return lo + (hi - lo) * float(r >> 40) / float(1 << 24);
    }
}
void put(uint8_t* p, float f) { std::memcpy(p, &f, 4); }

#define R D1_GAME_ABI
R bool r906f70() { log({1}); return mix(1) % 8 == 0; }
R int32_t r923110(int32_t s) { log({2, uint32_t(s)}); return mix(2, s) % 5 ? int32_t(mix(3, s) % 100) : -1; }
R uint32_t rbd35b0(int32_t u) { log({3, uint32_t(u)}); return uint32_t(mix(4, u) & 0xffff) | 0xabcd0000u; }  // (upper bits garbage)
R float rbd3740(int32_t u, int32_t z) { log({4, uint32_t(u), uint32_t(z)}); static const float edge[] = {0.00005f, 0.0001f, 0.0005f, 0.00011f};  // (around the 0.0001 cut-off)
    return mix(5) % 3 == 0 ? edge[mix(9) % 4] : rf(6, 0, 0, 0.5f, 4.0f); }
bool g_nominal30 = false;  // (the enhanced test: the console's nominal tick)
R float r591b80() { log({5}); return g_nominal30 || mix(7) % 4 == 0 ? 1.0f / 30.0f : rf(8, 0, 0, 0.001f, 0.05f); }
R float r239650(float x, const void* c) { log({6, fb(x), rel(c)}); return x * x * 1.5f - 0.25f; }
R void rab3c0(float* out, float x, float y) { log({7, rel(out), fb(x), fb(y)}); out[0] = x, out[1] = y; }
R void raa760(float x, float y, float* out) { log({8, fb(x), fb(y), rel(out)}); out[0] = x, out[1] = y; }
R float rfmodf(float a, float b) { log({9, fb(a), fb(b)}); return std::fmod(a, b); }
#undef R
}  // namespace

extern "C" {
uint64_t probe_hook(int i) {
    const void* fns[] = {(const void*)&r906f70, (const void*)&r923110, (const void*)&rbd35b0, (const void*)&rbd3740,
                         (const void*)&r591b80, (const void*)&r239650, (const void*)&rab3c0,  (const void*)&raa760,
                         (const void*)&rfmodf};
    return uint64_t(fns[i]);
}
uint64_t probe_mem() { return uint64_t(g_mem); }
void probe_nominal30(int on) { g_nominal30 = on != 0; }
uint64_t probe_mem_size() { return sizeof g_mem; }
uint64_t probe_impulses() { return uint64_t(g_impulses); }
uint64_t probe_table_ptr() { return uint64_t(&g_table_ptr); }
void probe_case(uint64_t seed) {
    g_seed = seed;
    g_log_n = 0;
    for (size_t i = 0; i < sizeof g_mem; ++i) g_mem[i] = uint8_t(mix(100, i));
    // the tag table: pool p's tags at g_tags + p * 0x200, stride 0x40, a header mask on pools 1 and 3
    for (int p = 0; p < 4; ++p) {
        uint8_t* rec = g_table + p * 0x40;
        const uint64_t base = uint64_t(g_tags + p * 0x200 + 0x40);
        const uint32_t stride = 0x40;
        const int32_t mask = p & 1 ? -1 : 0;
        std::memcpy(rec + 0x10, &base, 8), std::memcpy(rec + 0x30, &stride, 4), std::memcpy(rec + 0x34, &mask, 4);
    }
    for (int p = 0; p < 4; ++p)
        for (int t = 0; t < 7; ++t) {
            uint8_t* tag = g_tags + p * 0x200 + 0x40 + t * 0x40;
            const uint64_t header = p & 1 ? 0x20 : uint64_t(mix(101, p, t));  // (masked out where the mask is 0)
            std::memcpy(tag + 8, &header, 8);
            // the definition the engine reads: 0x20 below on masked pools (header 0x20)
            uint8_t* def = p & 1 ? tag - 0x20 : tag;
            put(def + 0x08, mix(102, p, t) % 9 == 0 ? -0.5f : rf(103, p, t, 0.05f, 1.5f));
        }
    // the impulses
    auto* imp = reinterpret_cast<d1::omaha::CameraImpulses*>(g_impulses);
    for (int i = 0; i < 8; ++i) {
        auto& e = imp->slots[i];
        const uint32_t pool = uint32_t(mix(110, i) % 4), idx = uint32_t(mix(111, i) % 7);
        e.definition = mix(112, i) % 4 == 0 ? -1 : int32_t((pool << 13) | idx);
        e.direction[0] = rf(113, i), e.direction[1] = rf(114, i);
        e.amplitude = rf(115, i, 0, 0.0f, 3.0f);
        e.duration_scale = rf(116, i, 0, 0.2f, 2.0f);
        e.scale = rf(117, i, 0, 0.0f, 2.0f);
        e.secondary = uint8_t(mix(118, i) & 1);
        e.looping = uint8_t(mix(119, i) % 3 == 0);
        imp->elapsed[i] = mix(120, i) % 7 == 0 ? -0.1f : rf(121, i, 0, 0.0f, 3.0f);
    }
}
// The enhanced test's property cases: every impulse lasts one second (definition duration 1, scale 1) and
// doesn't loop, so a second of ticks samples the whole curve at any rate.
void probe_long_impulses() {
    for (int p = 0; p < 4; ++p)
        for (int t = 0; t < 7; ++t) {
            uint8_t* tag = g_tags + p * 0x200 + 0x40 + t * 0x40;
            put((p & 1 ? tag - 0x20 : tag) + 0x08, 1.0f);
        }
    auto* imp = reinterpret_cast<d1::omaha::CameraImpulses*>(g_impulses);
    for (auto& e : imp->slots) e.duration_scale = 1.0f, e.looping = 0;
}
uint32_t probe_log(uint64_t* out) {
    std::memcpy(out, g_log, g_log_n * 8);
    return g_log_n;
}
uint32_t recon(float tick, int32_t slot, float* total, float* kick, float* third) {
    return d1::omaha::camera_impulse_sample(tick, slot, total, kick, third);
}
}
