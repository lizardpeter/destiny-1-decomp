// The probe for verify_dead_camera.py: the reconstruction, its enhanced override, and a recorder for every callee
// of 008e1330 that is not a plain copy. Recorders log their calls (memory they are given by value) and return
// values that depend only on the case's seed.
#include <immintrin.h>

#include <cstdint>
#include <cstring>

#include "omaha/camera/dead_camera.h"

namespace d1::omaha {
D1_GAME_ABI void dead_camera_update_enhanced(float seconds, DeadCamera* camera, void* unused, CameraResult* result);
}

using namespace d1::omaha;

namespace {
uint64_t g_log[512];
uint32_t g_log_n;
uint64_t g_seed;
int32_t g_body, g_unit, g_hidden, g_killer;
float g_point[4];  // where the body's middle is
alignas(64) uint8_t g_mem[0x4000];
uint8_t* const g_settings = g_mem;            // the camera settings tag
uint8_t* const g_view = g_mem + 0x100;        // the view's state
uint8_t* const g_part = g_mem + 0x200;        // the unit's part 3
uint8_t* const g_objects = g_mem + 0x400;     // 4 objects of 0x100
uint8_t* const g_units = g_mem + 0x1000;      // 2 of 0xc20
uint8_t* const g_table = g_mem + 0x2c00;      // the tag table
uint8_t* const g_tags = g_mem + 0x3000;       // 2 tags of 0x740
uint8_t* g_table_ptr = g_table;
const float g_vector[3] = {0.25f, -1.5f, 3.0f};
const void* g_functions[5];

void log(uint64_t v) { if (g_log_n < 512) g_log[g_log_n++] = v; }
void log_floats(const void* p, int n) { for (int i = 0; i < n; ++i) { uint32_t u; std::memcpy(&u, static_cast<const char*>(p) + 4 * i, 4); log(u); } }
uint64_t mix(uint64_t a) {
    uint64_t z = g_seed ^ (a * 0x9E3779B97F4A7C15ull);
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
    return z ^ (z >> 31);
}
float rf(uint64_t a) { return float(mix(a) >> 40) / float(1 << 23) - 1.0f; }

#define R D1_GAME_ABI
R int32_t r_unit(void*) { log(1); return g_unit; }
R int32_t r_body(void*) { log(2); return g_body; }
R void* r526f80() { log(3); return g_settings; }
R void* r8f2610(int32_t view) { log(4), log(uint32_t(view)); return g_view; }
R int32_t r71f60(const ObjectReference* r) { log(5), log_floats(r, 2); return g_killer; }
R void r72050(ObjectReference* r, int32_t o) { log(6), log(uint32_t(o)); r->identifier = o * 7, r->object = o; }
R __m128 r2dd940(int32_t o, const __m128* c) { log(7), log(uint32_t(o)), log_floats(c, 4); return _mm_loadu_ps(g_point); }
R __m128 r2dd860(int32_t o) { log(8), log(uint32_t(o)); return _mm_setr_ps(rf(20) * 9, rf(21) * 9, rf(22) * 9, 1.0f); }
R void* rbcf4a0(int32_t u, int32_t part) { log(9), log(uint32_t(u)), log(uint32_t(part)); return mix(30) % 4 ? g_part : nullptr; }
R bool r133a80(const __m128* p) { log(10), log_floats(p, 4); return g_hidden; }
R __m128 r99f80(const __m128* a, const __m128* b) { log(11), log_floats(a, 4), log_floats(b, 4); return *a; }
R void r90bc0(float* out, const float* f) { log(12), log_floats(f, 3); out[0] = f[0] * 0.5f, out[1] = f[2] * 0.25f; }
R void r90c20(float* out, const float* a) { log(13), log_floats(a, 2); out[0] = a[0], out[1] = a[1], out[2] = a[0] * a[1]; }
R void ra8ad0(const float* f, float* up) { log(14), log_floats(f, 3); up[0] = f[1], up[1] = f[2], up[2] = f[0]; }
R void r8ef1c0(const void* r) { log(15), log_floats(r, 0x6e); }
#undef R
}  // namespace

extern "C" {
uint64_t probe_hook(int i) {
    const void* fns[] = {(const void*)&r526f80, (const void*)&r8f2610, (const void*)&r71f60, (const void*)&r72050,
                         (const void*)&r2dd940, (const void*)&r2dd860, (const void*)&rbcf4a0, (const void*)&r133a80,
                         (const void*)&r99f80, (const void*)&r90bc0, (const void*)&r90c20, (const void*)&ra8ad0,
                         (const void*)&r8ef1c0};
    return uint64_t(fns[i]);
}
void* probe_objects() { return g_objects; }
void* probe_units() { return g_units; }
void* probe_table_ptr() { return &g_table_ptr; }
const void* probe_vector() { return g_vector; }
void probe_functions(void* camera) {
    g_functions[3] = (const void*)&r_unit, g_functions[4] = (const void*)&r_body;
    const void* p = g_functions;
    std::memcpy(camera, &p, 8);
}
void probe_case(uint64_t seed, int32_t body, int32_t unit, int32_t hidden, int32_t killer) {
    g_seed = seed, g_body = body, g_unit = unit, g_hidden = hidden, g_killer = killer, g_log_n = 0;
    for (uint32_t i = 0; i < sizeof g_mem / 4; ++i) { const float f = rf(1000 + i); std::memcpy(g_mem + 4 * i, &f, 4); }
    for (int i = 0; i < 4; ++i) g_point[i] = rf(40 + i) * 10;
    auto put = [](uint8_t* p, auto v) { std::memcpy(p, &v, sizeof v); };
    put(g_part + 0x18, int32_t(mix(31) & 1));
    for (int i = 0; i < 2; ++i) {
        put(g_units + i * 0xc20 + 8, uint64_t(0));
        put(g_units + i * 0xc20 + 0xc0c, mix(32 + i) % 3 ? int32_t(mix(34 + i) & 1) : -1);
        put(g_tags + i * 0x740 + 8, uint64_t(0));
        put(g_tags + i * 0x740 + 0x718, uint32_t(mix(36 + i) % 3 == 0));
    }
    put(g_table + 0x10, uint64_t(g_tags)), put(g_table + 0x30, uint32_t(0x740)), put(g_table + 0x34, int32_t(0));
    const float effect[] = {0.0f, 0.0001f, 0.5f};
    put(g_settings + 0x6c, effect[mix(50) % 3]), put(g_settings + 0x70, effect[mix(51) % 3]);
}
void probe_point(float x) { g_point[0] = x; }
uint32_t probe_log(uint64_t* out) { std::memcpy(out, g_log, g_log_n * 8); return g_log_n; }
void recon(int enhanced, float seconds, void* camera, void* result) {
    auto* c = static_cast<DeadCamera*>(camera);
    auto* r = static_cast<CameraResult*>(result);
    if (enhanced) dead_camera_update_enhanced(seconds, c, nullptr, r);
    else dead_camera_update(seconds, c, nullptr, r);
}
}
