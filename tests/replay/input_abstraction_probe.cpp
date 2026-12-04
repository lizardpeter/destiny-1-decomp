// The probe for verify_input_abstraction.py: the reconstruction (engine/input/input_abstraction.cpp) and
// recorders for every callee of 00926910. They return full 32-bit registers, zero-extended, as the original
// callees do (the original tests the whole register). The test hooks the original callees (and the atan2f, _FSin and
// stack-guard slots) to these, so both sides call the same ones. Each recorder logs its call and returns a
// value that depends only on the case's seed and its arguments; the logs are compared.
#include <cmath>
#include <cstdint>
#include <cstring>
#include <initializer_list>

#include "d1/image.h"

namespace d1::engine {
D1_GAME_ABI void input_abstraction_update();
}

namespace {
uint64_t g_log[8192];
uint32_t g_log_n;
uint64_t g_seed;

void log(std::initializer_list<uint64_t> v) {
    for (uint64_t x : v)
        if (g_log_n < 8192) g_log[g_log_n++] = x;
}
uint64_t bits(float f) { uint32_t u; std::memcpy(&u, &f, 4); return u; }
uint64_t bits(double d) { uint64_t u; std::memcpy(&u, &d, 8); return u; }
uint64_t rel(const void* p) { return uint64_t(p) - d1::kImageBase; }
uint64_t mix(uint64_t a, uint64_t b = 0, uint64_t c = 0) {
    uint64_t z = g_seed ^ (a * 0x9E3779B97F4A7C15ull) ^ (b * 0xC2B2AE3D27D4EB4Full) ^ (c * 0x165667B19E3779F9ull);
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
    return z ^ (z >> 31);
}

// Per-case state built by probe_case: four pad states, stick settings, a remap table with records.
alignas(16) uint8_t g_pads[4][0xc0];
alignas(16) uint8_t g_cfg[4][16];
alignas(16) uint8_t g_table[4][0x400];
int32_t g_region_kind = 7, g_swipe_kind = 9;  // what 019b3300 / 019b3308 point at
uint64_t g_guard = 0x1234;                     // what the stack-guard slot points at
uint8_t g_connected, g_custom_cfg, g_table_mask;
bool g_keys_off;  // the keyboard and mouse readers report nothing (enhanced test)

D1_GAME_ABI uint32_t reset_players() { log({1}); return mix(1) & 1; }
D1_GAME_ABI void reset_player(int32_t p) { log({2, uint32_t(p)}); }
D1_GAME_ABI void take_input() { log({3}); }
D1_GAME_ABI void release_input() { log({4}); }
D1_GAME_ABI uint8_t* pad_state(int32_t p) { log({5, uint32_t(p)}); return (g_connected >> p) & 1 ? g_pads[p] : nullptr; }
D1_GAME_ABI const uint8_t* stick_cfg(int32_t p) { log({6, uint32_t(p)}); return (g_custom_cfg >> p) & 1 ? g_cfg[p] : nullptr; }
D1_GAME_ABI float atan2f_(float y, float x) { log({7, bits(y), bits(x)}); return std::atan2(y, x); }
D1_GAME_ABI float fsin(float a, int32_t q, int32_t s) { log({8, bits(a), uint32_t(q), uint32_t(s)}); return q ? std::cos(a) : std::sin(a); }
D1_GAME_ABI double vlen(const double* v) { log({9, bits(v[0]), bits(v[1])}); return std::sqrt(v[0] * v[0] + v[1] * v[1]); }
D1_GAME_ABI void set_stick(int16_t* s, int32_t x, int32_t y) { log({10, rel(s), uint32_t(x), uint32_t(y)}); s[0] = int16_t(x), s[1] = int16_t(y); }
D1_GAME_ABI float smooth(float a, float b, float c) { log({11, bits(a), bits(b), bits(c)}); return a + (b - a) * c; }
D1_GAME_ABI const int64_t* remap_table(int32_t p) { log({12, uint32_t(p)}); return (g_table_mask >> p) & 1 ? reinterpret_cast<int64_t*>(g_table[p]) : nullptr; }
D1_GAME_ABI uint32_t remap_bit(int32_t p) { log({13, uint32_t(p)}); return uint8_t(mix(13, p) % 10); }
D1_GAME_ABI uint32_t remap_button(uint8_t id) { log({14, id}); return id % 23 < 21 ? id % 23 : 17 + id % 4; }
D1_GAME_ABI void sticks_to_axes(int32_t p, int16_t* s, float* out) {
    log({15, uint32_t(p), rel(s)});
    for (int i = 0; i < 4; ++i) out[i] = float(s[i]) / 32767.0f + float(mix(15, p, i) % 7);
}
D1_GAME_ABI uint32_t look_default() { log({16}); return mix(16) & 1; }
D1_GAME_ABI uint32_t all_zero(const void* p, uint64_t n) {
    log({17, rel(p), n});
    for (uint64_t i = 0; i < n; ++i)
        if (static_cast<const uint8_t*>(p)[i]) return false;
    return true;
}
D1_GAME_ABI uint32_t key_frames(int32_t k) { log({18, uint32_t(k)}); return g_keys_off || mix(18, k) % 3 ? 0 : uint8_t(mix(19, k)); }
D1_GAME_ABI uint32_t key_held(int32_t k) { log({20, uint32_t(k)}); return g_keys_off ? 0 : uint16_t(mix(20, k)); }
alignas(16) int32_t g_mouse[3];
D1_GAME_ABI const int32_t* mouse() { log({21}); return !g_keys_off && mix(21) % 4 ? g_mouse : nullptr; }
D1_GAME_ABI uint32_t mouse_frames(int32_t b) { log({22, uint32_t(b)}); return g_keys_off || mix(22, b) % 2 ? 0 : uint8_t(mix(23, b)); }
D1_GAME_ABI uint32_t mouse_held(int32_t b) { log({24, uint32_t(b)}); return g_keys_off ? 0 : uint16_t(mix(24, b) % 3 ? 0 : mix(25, b)); }

void build_table(int p) {
    uint8_t* t = g_table[p];
    std::memset(t, 0, sizeof(g_table[p]));
    const int64_t count = int64_t(mix(30, p) % 6);
    std::memcpy(t, &count, 8);
    const int64_t first = 8;  // entries start at (t + 8) + 8 + 0x10
    std::memcpy(t + 8, &first, 8);
    uint8_t* entries = t + 8 + first + 0x10;
    uint8_t* records = t + 0x200;
    for (int64_t k = 0; k < count; ++k) {
        uint8_t* e = entries + k * 0x18;
        e[0] = uint8_t(mix(31, p, k));
        e[0x10] = uint8_t(mix(32, p, k));
        uint8_t* rec = records + k * 0x40;
        int32_t kind = (mix(33, p, k) % 3 == 0) ? g_region_kind : (mix(33, p, k) % 3 == 1 ? g_swipe_kind : 3);
        std::memcpy(rec - 4, &kind, 4);
        float box[8];
        for (int i = 0; i < 8; ++i) box[i] = float(int(mix(34, p, k * 8 + i) % 200) - 100) / 100.0f;
        std::memcpy(rec, box, 32);
        rec[0] = kind == g_swipe_kind ? uint8_t(mix(35, p, k) % 3) : rec[0];
        rec[0x20] = uint8_t(mix(36, p, k) % 2);
        const int64_t off = rec - (e + 8);
        std::memcpy(e + 8, &off, 8);
    }
}
}  // namespace

extern "C" {
uint64_t probe_hook(int i) {
    const void* fns[] = {
        reinterpret_cast<const void*>(&reset_players), reinterpret_cast<const void*>(&reset_player),
        reinterpret_cast<const void*>(&take_input),    reinterpret_cast<const void*>(&release_input),
        reinterpret_cast<const void*>(&pad_state),     reinterpret_cast<const void*>(&stick_cfg),
        reinterpret_cast<const void*>(&vlen),          reinterpret_cast<const void*>(&set_stick),
        reinterpret_cast<const void*>(&smooth),        reinterpret_cast<const void*>(&remap_table),
        reinterpret_cast<const void*>(&remap_bit),     reinterpret_cast<const void*>(&remap_button),
        reinterpret_cast<const void*>(&sticks_to_axes), reinterpret_cast<const void*>(&look_default),
        reinterpret_cast<const void*>(&all_zero),      reinterpret_cast<const void*>(&key_frames),
        reinterpret_cast<const void*>(&key_held),      reinterpret_cast<const void*>(&mouse),
        reinterpret_cast<const void*>(&mouse_frames),  reinterpret_cast<const void*>(&mouse_held),
        reinterpret_cast<const void*>(&atan2f_),       reinterpret_cast<const void*>(&fsin),
        &g_guard, &g_region_kind, &g_swipe_kind};
    return uint64_t(fns[i]);
}
void probe_case(uint64_t seed) {
    g_seed = seed;
    g_log_n = 0;
    g_connected = uint8_t(mix(40));
    g_custom_cfg = uint8_t(mix(41));
    g_table_mask = uint8_t(mix(42));
    for (int p = 0; p < 4; ++p) {
        for (int i = 0; i < 0xc0; ++i) g_pads[p][i] = uint8_t(mix(43, p, i));
        if (mix(44, p) % 3 == 0) std::memset(g_pads[p], 0, 0xc0);  // an idle pad
        // Realistic sticks some of the time: tiny (near the square-to-circle threshold), zero or extreme.
        for (int i = 0; i < 4; ++i) {
            const uint64_t r = mix(51, p, i);
            int16_t v;
            switch (r % 5) {
            case 0: v = int16_t(int(mix(52, p, i) % 81) - 40); break;
            case 1: v = 0; break;
            case 2: v = (r >> 8) & 1 ? int16_t(32767) : int16_t(-32768); break;
            default: v = int16_t(mix(53, p, i));
            }
            std::memcpy(g_pads[p] + 0x44 + 2 * i, &v, 2);
        }
        // Touch points in the pad's range, usually active and not yet consumed.
        for (int t = 0; t < 2; ++t) {
            uint8_t* tp = g_pads[p] + 0x50 + 0x30 * t;
            if (mix(54, p, t) % 4 == 0) continue;
            for (int i = 0; i < 8; ++i) {
                const float f = float(int(mix(55, p, t * 8 + i) % 241) - 120) / 100.0f;
                std::memcpy(tp + 4 * i, &f, 4);
            }
            tp[0x21] = uint8_t(mix(56, p, t) % 4 != 0);
            tp[0x22] = uint8_t(mix(57, p, t) % 5 == 0);
        }
        for (int i = 0; i < 16; ++i) g_cfg[p][i] = uint8_t(mix(45, p, i));
        g_cfg[p][1] = uint8_t(mix(46, p) % 4);
        const float dz = float(int(mix(47, p) % 130) - 10) / 100.0f, radial = float(int(mix(48, p) % 130) - 10) / 100.0f;
        std::memcpy(g_cfg[p] + 4, &dz, 4);
        std::memcpy(g_cfg[p] + 8, &radial, 4);
        build_table(p);
    }
    g_mouse[0] = int32_t(mix(49) % 2001) - 1000;
    g_mouse[1] = int32_t(mix(50) % 2001) - 1000;
}
uint32_t probe_log(uint64_t* out) {
    std::memcpy(out, g_log, g_log_n * 8);
    return g_log_n;
}
void recon_update() { d1::engine::input_abstraction_update(); }
void probe_keys_off(int off) { g_keys_off = off != 0; }
}
