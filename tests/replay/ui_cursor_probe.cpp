// The probe for verify_ui_cursor.py: the reconstruction (ui/ui_cursor.cpp), recorders for 00237710 (a curve)
// and 008b6c60 (the screen size), the cursor, its tuning and a tag table with curve definitions.
#include <cmath>
#include <cstdint>
#include <cstring>
#include <initializer_list>

#include "ui/ui_cursor.h"

namespace {
uint64_t g_log[256];
uint32_t g_log_n;
uint64_t g_seed;
alignas(64) uint8_t g_mem[0x1000];
uint8_t* const g_cursor = g_mem;          // UiCursor
uint8_t* const g_tuning = g_mem + 0x100;  // UiCursorTuning
uint8_t* const g_table = g_mem + 0x200;   // tag table (2 pools)
uint8_t* const g_tags = g_mem + 0x400;    // curve definitions
uint8_t* g_table_ptr = g_table;

void log(std::initializer_list<uint64_t> v) {
    for (uint64_t x : v)
        if (g_log_n < 256) g_log[g_log_n++] = x;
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
float rf(uint64_t a, uint64_t b, float lo, float hi) {
    const uint64_t r = mix(a, b);
    switch (r % 13) {
    case 0: return 0.0f;
    case 1: return -0.0f;
    case 2: return 0.0001f;
    case 3: return -0.0001f;
    default: return lo + (hi - lo) * float(r >> 40) / float(1 << 24);
    }
}

#define R D1_GAME_ABI
// A curve: a different shape per definition (which one is read from the definition), the input logged.
R void r237710(const uint8_t* def, const float* in, int32_t z, float* out) {
    log({1, rel(def), fb(in[0]), fb(in[1]), fb(in[2]), fb(in[3]), uint32_t(z)});
    float k;
    std::memcpy(&k, def + 0x10, 4);
    out[0] = in[0] * k + 0.05f * k, out[1] = 7.0f, out[2] = 8.0f, out[3] = 9.0f;
}
R void r8b6c60(float* w, float* h) {
    log({2, fb(*w), fb(*h)});
    *w = mix(3) % 2 ? 1920.0f : 1280.0f, *h = mix(4) % 2 ? 1080.0f : 720.0f;
}
#undef R
}  // namespace

extern "C" {
uint64_t probe_hook(int i) {
    const void* f[] = {(const void*)&r237710, (const void*)&r8b6c60};
    return uint64_t(f[i]);
}
uint64_t probe_mem() { return uint64_t(g_mem); }
uint64_t probe_mem_size() { return sizeof g_mem; }
uint64_t probe_cursor() { return uint64_t(g_cursor); }
uint64_t probe_tuning() { return uint64_t(g_tuning); }
uint64_t probe_table_ptr() { return uint64_t(&g_table_ptr); }
void probe_case(uint64_t seed) {
    g_seed = seed, g_log_n = 0;
    for (size_t i = 0; i < sizeof g_mem; ++i) g_mem[i] = uint8_t(mix(100, i));
    for (int p = 0; p < 2; ++p) {
        uint8_t* rec = g_table + p * 0x40;
        const uint64_t base = uint64_t(g_tags + p * 0x200 + 0x40);
        const uint32_t stride = 0x40;
        const int32_t mask = p ? -1 : 0;
        std::memcpy(rec + 0x10, &base, 8), std::memcpy(rec + 0x30, &stride, 4), std::memcpy(rec + 0x34, &mask, 4);
        for (int t = 0; t < 6; ++t) {
            uint8_t* tag = g_tags + p * 0x200 + 0x40 + t * 0x40;
            const uint64_t header = p ? 0x20 : mix(101, t);
            std::memcpy(tag + 8, &header, 8);
            uint8_t* def = p ? tag - 0x20 : tag;
            const float k = rf(102, p * 8 + t, 0.0f, 2.0f);
            std::memcpy(def + 8 + 0x10, &k, 4);
        }
    }
    auto* t = reinterpret_cast<d1::ui::UiCursorTuning*>(g_tuning);
    int32_t* handles[] = {&t->slow_left, &t->slow_right, &t->slow_down, &t->slow_up, &t->damping};
    for (int k = 0; k < 5; ++k)
        *handles[k] = mix(103, k) % 4 == 0 ? -1 : int32_t(((mix(104, k) % 2) << 13) | (mix(105, k) % 6));
    auto* c = reinterpret_cast<d1::ui::UiCursor*>(g_cursor);
    const float minx = rf(106, 0, 0.0f, 300.0f), miny = rf(106, 1, 0.0f, 200.0f);
    c->region_min = _mm_setr_ps(minx, miny, rf(106, 2, -5.0f, 5.0f), rf(106, 3, -5.0f, 5.0f));
    c->region_size = _mm_setr_ps(rf(107, 0, 100.0f, 1600.0f), rf(107, 1, 100.0f, 900.0f), 1.0f, 2.0f);
    c->velocity = _mm_setr_ps(rf(108, 0, -3.0f, 3.0f), rf(108, 1, -3.0f, 3.0f), rf(108, 2, -1.0f, 1.0f), rf(108, 3, -1.0f, 1.0f));
    c->position = _mm_setr_ps(rf(109, 0, -100.0f, 2000.0f), rf(109, 1, -100.0f, 1200.0f), rf(109, 2, -5.0f, 5.0f), 1.0f);
    c->stick[0] = rf(110, 0, 0.0f, 1.0f), c->stick[1] = rf(110, 1, 0.0f, 1.0f);
    c->state = int8_t(mix(111) % 5);
}
uint32_t probe_log(uint64_t* out) {
    std::memcpy(out, g_log, g_log_n * 8);
    return g_log_n;
}
void recon(float dt, void* c, void* t) {
    d1::ui::ui_cursor_update(dt, static_cast<d1::ui::UiCursor*>(c), static_cast<const d1::ui::UiCursorTuning*>(t));
}
}
