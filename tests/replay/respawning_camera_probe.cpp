// The probe for verify_respawning_camera.py: the reconstruction, its enhanced override, and a recorder for every
// callee of 008f7730 that is not a plain copy. Recorders log their calls (memory they are given by value) and
// return values that depend only on the case's seed.
#include <cstdint>
#include <cstring>

#include "omaha/camera/respawning_camera.h"

namespace d1::omaha {
D1_GAME_ABI void respawning_camera_update_enhanced(float seconds, RespawningCamera* camera, int32_t view, CameraResult* result);
}

using namespace d1::omaha;

namespace {
uint32_t g_log[1024], g_log_n;
uint64_t g_seed;
struct Case {  // (verify_respawning_camera.py's Case)
    int32_t watched, tag, target, seat, player, busy, film, own, object;
    float film_speed, tick;
} g_case;
bool g_plain;  // the property's cases: a still view straight ahead, its offset at (10, 0, 0)
alignas(64) uint8_t g_mem[0x3000];
uint8_t* const g_units = g_mem;            // 4 of 0x80
uint8_t* const g_objects = g_mem + 0x400;  // 4 of 0x80
uint8_t* const g_table = g_mem + 0x800;    // the tag table
uint8_t* const g_tag = g_mem + 0x900;      // a tag of 0x400; the definition is at +0x40
uint8_t* const g_input = g_mem + 0x1000;   // 0x300
uint8_t* g_table_ptr = g_table;
const float g_vector[3] = {0.25f, -1.5f, 3.0f};
const void* g_functions[5];

void log(uint32_t v) { if (g_log_n < 1024) g_log[g_log_n++] = v; }
void logf(float f) { uint32_t u; std::memcpy(&u, &f, 4); log(u); }
void log_floats(const void* p, int n) { for (int i = 0; i < n; ++i) { float f; std::memcpy(&f, static_cast<const char*>(p) + 4 * i, 4); logf(f); } }
void log_ptr(const void* p) {
    const uint64_t a = uint64_t(p), m = uint64_t(g_mem);
    log(a >= m && a < m + sizeof g_mem ? uint32_t(a - m) : a < 0x1000 ? 0x80000000u | uint32_t(a) : 0xdeadu);
}
uint64_t mix(uint64_t a) {
    uint64_t z = g_seed ^ (a * 0x9E3779B97F4A7C15ull);
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
    return z ^ (z >> 31);
}
float rf(uint64_t a) { return float(mix(a) >> 40) / float(1 << 23) - 1.0f; }
void fill(float* out, int n, uint64_t a) { for (int i = 0; i < n; ++i) out[i] = rf(a + i) * 3; }

#define R D1_GAME_ABI
R int32_t r_watched(void*) { log(1); return g_case.watched; }
R void r8f8260(int32_t u, float* p, float* o, float* a, float* f, float* up, float* d) {
    log(2), log(u);
    fill(p, 3, 10), fill(o, 3, 20), fill(a, 3, 30), fill(f, 3, 40), fill(up, 3, 50), fill(d, 1, 60);
    if (g_plain) o[0] = 10, o[1] = o[2] = 0;
}
R void r4cbcc0(int32_t u, uint8_t* v) {
    log(3), log(u);
    std::memset(v, 0x11, 0x60);
    auto put = [&](int at, auto x) { std::memcpy(v + at, &x, sizeof x); };
    put(0, int32_t(mix(70) & 3)), put(8, g_case.tag), put(0x10, int64_t(0x40)), put(0x44, g_case.target);
    put(0x48, rf(71)), put(0x4c, g_case.seat);
}
R int32_t r6ed9f0(int32_t t) { log(4), log(t); return t; }
R void r90bc0(float* out, const float* f) { log(5), log_floats(f, 3); out[0] = g_plain ? 1.0f : f[0], out[1] = g_plain ? 0.0f : f[2] * 0.4f; }
R void r8f67a0(float* a) { log(6), log_floats(a, 2); }
R void r90c20(float* out, const float* a) { log(7), log_floats(a, 2); out[0] = a[0], out[1] = a[1], out[2] = mix(72) % 5 ? 0.5f : -0.0f; if (mix(73) % 9 == 0) out[0] = out[1] = out[2] = 0; }
R void ra8ad0(const float* f, float* up) { log(8), log_floats(f, 3); up[0] = f[1], up[1] = f[2], up[2] = f[0]; }
R float r8f26e0() { log(9); return rf(74); }
R float r2faed0(float z, const void* a, const void* b) { log(10), logf(z), log_ptr(a), log_ptr(b); return rf(75) * 90; }
R float r591b80() { return g_case.tick; }  // (not logged: the enhanced function doesn't ask)
R int32_t rbcf8a0(int32_t u) { log(11), log(u); return u ^ 1; }
R int32_t r6ed8f0(int32_t u) { log(12), log(u); return g_case.object < 0 ? -1 : (u + g_case.object) & 3; }
R void r72050(int32_t* r, int32_t o) { log(13), log(o); r[0] = o * 7, r[1] = o; }
R void rbcee10(int32_t u, void* p) { log(14), log(u); std::memset(p, 0x42, 8); }
R bool r906f70() { log(15); return g_case.film; }
R float r93d580() { log(16); return g_case.film_speed; }
R bool r8f94d0(int32_t u) { log(17), log(u); return g_case.own; }
R void rbcf2a0(int32_t u, float* out, int32_t n) { log(18), log(u), log(n); fill(out, 3, 80); }
R void rbceb00(int32_t u, const float* p, float* out) { log(19), log(u), log_floats(p, 3); fill(out, 3, 90); }
R void rbcefb0(int32_t u, float* a, float* b) { log(20), log(u); fill(a, 3, 100), fill(b, 3, 110); }
R int32_t r945900(int32_t v) { log(21), log(v); return g_case.player; }
R bool r8de9d0(int32_t p) { log(22), log(p); return g_case.busy; }
R void* r928560(int32_t p) { log(23), log(p); return g_input; }
R float r527390() { log(24); return 2 + rf(120); }
R void r928590(int32_t p, float* s) { log(25), log(p); fill(s, 2, 121); }
R void r928670(float t, const void* in, const float* s, int32_t z, float* out) { log(26), logf(t), log_ptr(in), log_floats(s, 2), log(z); fill(out, 2, 123); }
R float rpowf(float a, float b) { log(27), logf(a), logf(b); return a + b * b; }
R float r527330() { log(28); return 1 + rf(125); }
R float r5278d0() { log(29); return 0.6f + rf(126); }
R float r527860() { log(30); return rf(127); }
R float r5275c0() { log(31); return 3 + rf(128); }
R void r8ef1c0(const void* r) { log(32), log_floats(r, 0x6e); }
#undef R
}  // namespace

extern "C" {
uint64_t probe_hook(int i) {
    const void* fns[] = {(const void*)&r8f8260, (const void*)&r4cbcc0, (const void*)&r6ed9f0, (const void*)&r90bc0,
                         (const void*)&r8f67a0, (const void*)&r90c20, (const void*)&ra8ad0, (const void*)&r8f26e0,
                         (const void*)&r2faed0, (const void*)&r591b80, (const void*)&rbcf8a0, (const void*)&r6ed8f0,
                         (const void*)&r72050, (const void*)&rbcee10, (const void*)&r906f70, (const void*)&r93d580,
                         (const void*)&r8f94d0, (const void*)&rbcf2a0, (const void*)&rbceb00, (const void*)&rbcefb0,
                         (const void*)&r945900, (const void*)&r8de9d0, (const void*)&r928560, (const void*)&r527390,
                         (const void*)&r928590, (const void*)&r928670, (const void*)&rpowf, (const void*)&r527330,
                         (const void*)&r5278d0, (const void*)&r527860, (const void*)&r5275c0, (const void*)&r8ef1c0};
    return uint64_t(fns[i]);
}
void* probe_units() { return g_units; }
void* probe_objects() { return g_objects; }
void* probe_table_ptr() { return &g_table_ptr; }
const void* probe_vector() { return g_vector; }
void probe_functions(void* camera) {
    g_functions[3] = (const void*)&r_watched;
    const void* p = g_functions;
    std::memcpy(camera, &p, 8);
}
// living: the units' state; limits: whether the definition limits the offset's speed, to `speed`
void probe_case(uint64_t seed, const Case* c, int32_t living, int32_t limits, float speed, int32_t plain) {
    g_seed = seed, g_case = *c, g_log_n = 0, g_plain = plain;
    for (uint32_t i = 0; i < sizeof g_mem / 4; ++i) { const float f = rf(1000 + i); std::memcpy(g_mem + 4 * i, &f, 4); }
    auto put = [](uint8_t* p, auto v) { std::memcpy(p, &v, sizeof v); };
    for (int i = 0; i < 4; ++i) {
        put(g_units + i * 0x80 + 8, uint64_t(0));
        g_units[i * 0x80 + 0x42] = uint8_t(living ? (mix(130) & 1) : mix(131 + i) % 3 ? 1 + (mix(131 + i) >> 8) % 5 : 32);
    }
    if (!living && c->watched >= 0) g_units[c->watched * 0x80 + 0x42] = uint8_t(2 + mix(135) % 5);
    for (int i = 0; i < 4; ++i) put(g_objects + i * 0x80 + 0x6c, rf(140 + i) * 9);  // (radii on both sides of the limits)
    put(g_table + 0x10, uint64_t(g_tag)), put(g_table + 0x30, uint32_t(0x400)), put(g_table + 0x34, int32_t(0));
    put(g_tag + 0x40 + 0x158, int64_t(limits ? 0x20 : 0));
    put(g_tag + 0x40 + 0x20 + 0x158, speed);
    g_input[4] = uint8_t(mix(136) & 1);
    put(g_input + 0xc, int32_t(5)), put(g_input + 0x10, int32_t(mix(137) % 3 == 0 ? 0x25 : mix(137) % 3 == 1 ? 5 : 6));
}
uint32_t probe_log(uint32_t* out) { std::memcpy(out, g_log, g_log_n * 4); return g_log_n; }
void recon(int enhanced, float seconds, void* camera, int32_t view, void* result) {
    auto* c = static_cast<RespawningCamera*>(camera);
    auto* r = static_cast<CameraResult*>(result);
    if (enhanced) respawning_camera_update_enhanced(seconds, c, view, r);
    else respawning_camera_update(seconds, c, view, r);
}
}
