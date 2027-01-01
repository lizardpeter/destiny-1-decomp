// The probe for verify_player_control_player.py: the reconstruction (omaha/player_control/
// player_control_player.cpp) and a recorder for every callee of 0091b500. Each recorder logs its call
// (pointers as image-relative or probe-relative addresses, floats as bits) and returns values that depend only
// on the case's seed and its arguments; out-parameters get the same. Recorders return full registers
// zero-extended, as the original callees do.
#include <xmmintrin.h>

#include <cmath>
#include <cstdint>
#include <cstring>
#include <initializer_list>

#include "engine/input/input_abstraction.h"

namespace d1::omaha {
D1_GAME_ABI void player_control_update_player(float dt, float f2, int32_t slot, uint32_t player,
                                              d1::engine::InputAbstractionPlayer* state, uint8_t* control, float* action);
}

namespace {
uint64_t g_log[16384];
uint32_t g_log_n;
uint64_t g_seed;

// Probe-owned memory the recorders hand out (logged relative to this block).
alignas(64) uint8_t g_mem[0x10000];
uint8_t* const g_pcg = g_mem;            // player-control globals (*0273eb28): +0x20 + slot * 0x1a0
uint8_t* const g_tuning = g_mem + 0x800; // 00526f80
uint8_t* const g_curves = g_mem + 0xa00; // curve records for 00920990
uint8_t* const g_defs = g_mem + 0x1000;  // object definitions (02692228)
uint8_t* const g_objs = g_mem + 0x3000;  // objects (026897f8)
uint8_t* const g_misc = g_mem + 0x8000;  // 00102980, 00bcead0, 00958d30

void log(std::initializer_list<uint64_t> v) {
    for (uint64_t x : v)
        if (g_log_n < 16384) g_log[g_log_n++] = x;
}
uint64_t fb(float f) { uint32_t u; std::memcpy(&u, &f, 4); return u; }
uint64_t db(double d) { uint64_t u; std::memcpy(&u, &d, 8); return u; }
uint64_t rel(const void* p) {
    const uint64_t a = uint64_t(p);
    if (a >= uint64_t(g_mem) && a < uint64_t(g_mem) + sizeof g_mem) return 0x1000000000ull + (a - uint64_t(g_mem));
    if (a >= d1::kImageBase && a < d1::kImageBase + 0x4000000) return a - d1::kImageBase;
    return 0xdead;  // a stack pointer: equal on both sides only by role, so not logged by value
}
uint64_t mix(uint64_t a, uint64_t b = 0, uint64_t c = 0) {
    uint64_t z = g_seed ^ (a * 0x9E3779B97F4A7C15ull) ^ (b * 0xC2B2AE3D27D4EB4Full) ^ (c * 0x165667B19E3779F9ull);
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
    return z ^ (z >> 31);
}
float rf(uint64_t a, uint64_t b = 0, uint64_t c = 0, float lo = -1.0f, float hi = 1.0f) {
    const uint64_t r = mix(a, b, c);
    switch (r % 9) {
    case 0: return 0.0f;
    case 1: return -0.0f;
    default: return lo + (hi - lo) * float(r >> 40) / float(1 << 24);
    }
}
bool rb(uint64_t a, uint64_t b = 0, int odds = 2) { return mix(a, b) % uint64_t(odds) == 0; }

#define R D1_GAME_ABI
R uint32_t r9230f0(int32_t s) { log({1, uint32_t(s)}); return uint32_t(mix(1, s) % 4); }
R void r928520(uint8_t* out, uint32_t p) {
    log({2, p});
    for (int i = 0; i < 0xa8; ++i) out[i] = uint8_t(mix(2, p, i));
    const uint16_t layout = uint16_t(mix(3, p) % 5);
    std::memcpy(out + 0x98, &layout, 2);
    out[0x9b] = rb(4, p), out[0x9c] = rb(5, p), out[0x9d] = rb(6, p);
}
R void r926320(uint32_t p, int16_t* s, float* out) {
    log({3, p, rel(s)});
    for (int i = 0; i < 4; ++i) out[i] = mix(7, p, i) % 4 == 0 ? float(s[i]) / 32767.0f : rf(8, p, i);
}
R float raa520(const float* v) { log({4, fb(v[0]), fb(v[1])}); const float r = std::sqrt(v[0] * v[0] + v[1] * v[1]); return r; }
R void raa760(float x, float y, float* out) { log({5, fb(x), fb(y)}); out[0] = x * 0.875f, out[1] = y * 0.875f; }
R uint32_t r920990(int32_t s, uint32_t p, int32_t w, uint8_t** q) {
    log({6, uint32_t(s), p, uint32_t(w)});
    if (!rb(9, s * 8 + p * 2 + w, 4)) {
        const int k = int(mix(10, s, p * 4 + w) % 4);
        q[0] = k & 1 ? g_curves + 0x100 * (w + 1) : nullptr;
        q[1] = k == 2 ? g_curves + 0x80 : nullptr;
        q[3] = g_curves + 0x400;
        return 1;
    }
    return 0;
}
R float r239650(float len, const void* c) { log({7, fb(len), rel(c)}); return len * 1.25f - 0.125f; }
R uint32_t r14d0() { log({8}); return uint32_t(mix(11) & 1); }
R uint32_t r900ad0(float f2, int32_t s, float* kick, float* rc, uint8_t* block) {
    log({9, fb(f2), uint32_t(s)});
    kick[0] = rf(12), kick[1] = rf(13);
    rc[0] = rb(14) ? 0.0f : rf(15, 0, 0, -0.1f, 0.1f);
    rc[1] = rb(16) ? 0.0f : rf(17, 0, 0, -0.1f, 0.1f);
    for (int i = 0; i < 8; ++i) block[i] = uint8_t(mix(18, i));
    return uint32_t(mix(19) & 1);
}
bool g_sway = true;  // (B0007: off in per-frame look cases, where the original reads an unwritten local)
R uint64_t r743be0() { log({10}); const float h = rf(20, 0, 0, 0.0f, 3.0f); return (g_sway ? mix(21) & 0x10101 : 0) | (fb(h) << 32); }
R float r91690(float a, float b, float c, float d, float e) { log({11, fb(a), fb(b), fb(c), fb(d), fb(e)}); return e * 0.5f + 0.25f; }
R void rbd3a50(int32_t u, float* y, float* p) { log({12, uint32_t(u)}); *y = rf(22, 0, 0, 0.2f, 1.0f), *p = rf(23, 0, 0, 0.2f, 1.0f); }
R float rbd3740(int32_t u, int32_t z) { log({13, uint32_t(u), uint32_t(z)}); return rf(24, 0, 0, 0.5f, 3.0f); }
R uint32_t rbd3540(int32_t u) { log({14, uint32_t(u)}); return mix(25) % 5 ? uint32_t(mix(26) % 100) : 0xffffffffu; }
R uint32_t rbc9890(int32_t w) { log({15, uint32_t(w)}); return uint32_t(mix(27, w) & 1); }
R void rbc9960(int32_t w, float* a, float* b) { log({16, uint32_t(w)}); *a = rf(28, w), *b = rf(29, w); }
R float rbd36a0(int32_t u) { log({17, uint32_t(u)}); return rf(30, u, 0, 0.0f, 2.0f); }
R float r915e0(float a, float b, float c) { log({18, fb(a), fb(b), fb(c)}); return a + (b - a) * c; }
R float r915f0(float a, float b, float c) { log({19, fb(a), fb(b), fb(c)}); return a - c > b ? a - c : b; }
R float r91710(float a, float b, float c, float d) { log({20, fb(a), fb(b), fb(c), fb(d)}); return a * 0.5f + c * d * 0.01f; }
R uint32_t rbc99e0(int32_t w, float* q) {
    log({21, uint32_t(w)});
    const float x = rf(31, w), y = rf(32, w), z = rf(33, w), ww = 0.5f;
    const float n = 1.0f / std::sqrt(x * x + y * y + z * z + ww * ww);
    q[0] = x * n, q[1] = y * n, q[2] = z * n, q[3] = ww * n;
    return uint32_t(mix(34, w) & 1);
}
R void r928590(uint32_t p, float* out) { log({22, p}); out[0] = 2.0943952f, out[1] = 1.0471976f; }
static float g_slowing = 1.0f;  // what it makes of the turn speeds while the unit moves (probe_slowing)
R void r91da30(int32_t id, uint8_t k, const uint8_t* block, float* sp, void* st, uint8_t* c, float* a) {
    log({23, uint32_t(id), k, block[0], fb(sp[0]), fb(sp[1]), rel(st), rel(c), rel(a)});
    sp[0] *= g_slowing, sp[1] *= g_slowing;
}
extern "C" void probe_slowing(float f) { g_slowing = f; }
R uint8_t* r526f80() { log({24}); return g_tuning; }
R d1::engine::InputAbstractionPlayer* r928560(uint32_t p) {
    log({25, p});
    return &d1::engine::input_abstraction_player(int(p & 3));
}
R uint32_t r591b30() { log({26}); return uint32_t(mix(35) % 4 == 0); }
bool g_own_rates = false;
R void r928670(float dt, void* look, const float* sp, int32_t z, float* rate) {
    log({27, fb(dt), rel(look), fb(sp[0]), uint32_t(z)});
    if (g_own_rates) {  // (the function's own arithmetic for a mouse)
        const float* ax = static_cast<const d1::engine::InputAbstractionPlayer*>(look)->axes;
        rate[0] = dt > 0.0001f ? ax[2] / dt * sp[0] : 0.0f, rate[1] = dt > 0.0001f ? ax[4] / dt * sp[1] : 0.0f;
        return;
    }
    rate[0] = rf(36, 0, 0, -6.0f, 6.0f), rate[1] = rf(37, 0, 0, -6.0f, 6.0f);
}
struct F2 { float v[2]; };
// (starts near the original's 0.0001 cut-off as well as across the usual range)
float start_value(uint64_t k) {
    static const float edge[] = {0.0001f, 0.00005f, 0.0005f, 0.000101f, 0.0f};
    return mix(k, 1) % 3 == 0 ? edge[mix(k, 2) % 5] : rf(k, 0, 0, -0.5f, 2.0f);
}
R F2 r91acb0(uint8_t** q) { log({28, rel(q[0]), rel(q[1])}); return {{start_value(38), start_value(39)}}; }
R F2 r91abd0(uint8_t** q) { log({29, rel(q[0])}); return {{rf(40, 0, 0, 0.0f, 0.5f), rf(41, 0, 0, 0.0f, 0.5f)}}; }
R double rab190(const double* v) { log({30, db(v[0]), db(v[1])}); return std::sqrt(v[0] * v[0] + v[1] * v[1]); }
R uint32_t r8e3ae0(int32_t s) { log({31, uint32_t(s)}); return uint32_t(mix(42) % 5 == 0); }
R uint32_t r8e3b10(int32_t s) { log({32, uint32_t(s)}); return uint32_t(mix(43) % 5 == 0); }
R void* r958d30() { log({33}); return g_misc; }
R uint32_t r959fc0(void* e, uint32_t p) { log({34, rel(e), p}); return uint32_t(mix(44) % 5 == 0); }
R uint32_t r9299b0() { log({35}); return uint32_t(mix(45) % 5 == 0); }
R uint32_t r3f6ff0() { log({36}); return uint32_t(mix(46) % 5 == 0); }
R void r920b90(float a, float b, float c, int32_t s) { log({37, fb(a), fb(b), fb(c), uint32_t(s)}); }
R void r914460(float a, float b, int32_t id, float* out) {
    log({38, fb(a), fb(b), uint32_t(id)});
    for (int i = 0; i < 4; ++i) out[i] = rf(47, i);
}
R __m128 r90ae0(const float* in) { log({39, fb(in[0]), fb(in[3])}); return _mm_setr_ps(in[0], in[1], in[2], 0.0f); }
R void r8e7990(float* out, int32_t u, int32_t z) {
    log({40, uint32_t(u), uint32_t(z)});
    const float x = rf(48), y = rf(49), zz = rf(50), w = 0.75f;
    const float n = 1.0f / std::sqrt(x * x + y * y + zz * zz + w * w);
    out[0] = x * n, out[1] = y * n, out[2] = zz * n, out[3] = w * n;
    for (int i = 4; i < 8; ++i) out[i] = rf(48, i);  // (and the place it is at)
}
R void r901580(int32_t s, uint8_t* pc, int32_t one, const float* basis, float* move, float* a0, float* a1) {
    log({41, uint32_t(s), rel(pc), uint32_t(one), fb(basis[0]), fb(basis[1]), fb(basis[2]), fb(basis[3]), rel(a0), rel(a1)});
    move[0] = rf(51), move[1] = rf(52);
    move[2] = rb(53) ? 0.0f : rf(54, 0, 0, 0.0f, 1.0f);
    move[3] = rb(55) ? 0.0f : rf(56, 0, 0, 0.0f, 1.0f);
    a0[0] = rf(57), a0[1] = rf(58);
}
R uint32_t r6167a0(int32_t u) { log({42, uint32_t(u)}); return uint32_t(mix(59) % 3 == 0); }
bool g_platforms = true;  // (the enhanced test turns moving platforms off where it checks the look's scale)
R uint32_t rbcf9e0(int32_t u) { log({43, uint32_t(u)}); return uint32_t(g_platforms && mix(60) % 3 != 0); }
R void rab3c0(float a, float b, uint8_t* out) { log({44, fb(a), fb(b)}); std::memset(out, 0x5a, 8); }
R uint32_t r6ed8f0(int32_t u) { log({45, uint32_t(u)}); return uint32_t(mix(61, u) % 8); }
// (a valid object for a valid handle: the original indexes the object table with the result unchecked)
R uint32_t r6ed9f0(int32_t h) { log({46, uint32_t(h)}); return uint32_t(mix(63, h) % 8); }
R uint8_t* r102980(const uint8_t* d) { log({47, rel(d)}); g_misc[0x1ba] = uint8_t(mix(64)); return g_misc + 0x100; }
R uint8_t* rbcead0(int32_t o, int32_t seat) { log({48, uint32_t(o), uint32_t(seat)}); return g_misc + 0x200 + (o & 7) * 0x40; }
struct V3 { float x, y, z; };
R V3 r90760(const float* v) { log({49, fb(v[0]), fb(v[1]), fb(v[2])}); return {v[0] * 2.0f, v[1] * 2.0f, v[2] * 2.0f}; }
R void ra7520(const uint8_t* kept, float* v) { log({50, rel(kept), kept[0], fb(v[0])}); v[0] += float(kept[1]) / 255.0f; }
R void ra7d00(const uint8_t* rec, const float* v, float* out) { log({51, rec[0], fb(v[0])}); out[0] = v[0] + float(rec[1]) / 64.0f, out[1] = v[1], out[2] = v[2]; }
R void ra8030(const float* m, const float* c0, float* out) { log({52, fb(m[0]), fb(c0[0])}); out[0] = m[0] - c0[0], out[1] = m[1] + c0[1], out[2] = m[2]; }
R void r90bc0(float* out, const float* in) { log({53, fb(in[0]), fb(in[1])}); out[0] = std::atan2(in[1], in[0]), out[1] = in[2]; }
R float rfmodf(float a, float b) { log({54, fb(a), fb(b)}); return std::fmod(a, b); }
R float ratan2f(float y, float x) { log({55, fb(y), fb(x)}); return std::atan2(y, x); }
R float rfsin(float a, int32_t q, int32_t s) { log({56, fb(a), uint32_t(q), uint32_t(s)}); return q ? std::cos(a) : std::sin(a); }
#undef R
}  // namespace

extern "C" {
// Recorders in the order the test hooks them (functions), then the import slots (fmodf, atan2f, _FSin).
uint64_t probe_hook(int i) {
    const void* fns[] = {
        (const void*)&r9230f0, (const void*)&r928520, (const void*)&r926320, (const void*)&raa520,
        (const void*)&raa760,  (const void*)&r920990, (const void*)&r239650, (const void*)&r14d0,
        (const void*)&r900ad0, (const void*)&r743be0, (const void*)&r91690,  (const void*)&rbd3a50,
        (const void*)&rbd3740, (const void*)&rbd3540, (const void*)&rbc9890, (const void*)&rbc9960,
        (const void*)&rbd36a0, (const void*)&r915e0,  (const void*)&r915f0,  (const void*)&r91710,
        (const void*)&rbc99e0, (const void*)&r928590, (const void*)&r91da30, (const void*)&r526f80,
        (const void*)&r928560, (const void*)&r591b30, (const void*)&r928670, (const void*)&r91acb0,
        (const void*)&r91abd0, (const void*)&rab190,  (const void*)&r8e3ae0, (const void*)&r8e3b10,
        (const void*)&r958d30, (const void*)&r959fc0, (const void*)&r9299b0, (const void*)&r3f6ff0,
        (const void*)&r920b90, (const void*)&r914460, (const void*)&r90ae0,  (const void*)&r8e7990,
        (const void*)&r901580, (const void*)&r6167a0, (const void*)&rbcf9e0, (const void*)&rab3c0,
        (const void*)&r6ed8f0, (const void*)&r6ed9f0, (const void*)&r102980, (const void*)&rbcead0,
        (const void*)&r90760,  (const void*)&ra7520,  (const void*)&ra7d00,  (const void*)&ra8030,
        (const void*)&r90bc0,  (const void*)&rfmodf,  (const void*)&ratan2f, (const void*)&rfsin};
    return uint64_t(fns[i]);
}
uint64_t probe_mem() { return uint64_t(g_mem); }
uint64_t probe_mem_size() { return sizeof g_mem; }
// Fill the probe memory for a case (the test also fills the image state and the data pointers).
void probe_case(uint64_t seed) {
    g_seed = seed;
    g_log_n = 0;
    for (size_t i = 0; i < sizeof g_mem; ++i) g_mem[i] = uint8_t(mix(100, i));
    // player-control globals: look lock flag, and per slot a unit, zoom, basis angles, the platform state
    g_pcg[0xc] = uint8_t(mix(101) % 4 == 0);
    for (int s = 0; s < 4; ++s) {
        uint8_t* pc = g_pcg + 0x20 + s * 0x1a0;
        const int32_t unit = mix(102, s) % 6 ? int32_t(mix(103, s) % 8) : -1;
        std::memcpy(pc, &unit, 4);
        const int16_t zoom = mix(104, s) % 3 ? int16_t(mix(105, s) % 3) : int16_t(-1);
        std::memcpy(pc + 0x4e, &zoom, 2);
        for (int k = 0; k < 4; ++k) {
            const float v = rf(106, s, k, -0.05f, 0.05f);
            std::memcpy(pc + 0xd0 + 4 * k, &v, 4);
        }
        const float a = rf(107, s), b = rf(108, s);
        std::memcpy(pc + 0x18, &a, 4), std::memcpy(pc + 0x1c, &b, 4);
        const int32_t last = mix(109, s) % 2 ? int32_t(mix(63, mix(62, 0) % 8 == 0 ? 0 : 1) % 8) : -1;
        std::memcpy(pc + 0x134, &last, 4);
        const float zero[4] = {0, 0, 0, 0};
        for (int k = 0; k < 4; ++k)
            if (mix(110, s, k) % 3 == 0) std::memcpy(pc + 0xd0 + 4 * k, zero, 4);
    }
    // tuning: friction scales and limits
    for (int k = 0; k < 5; ++k) {
        const float v = rf(111, k, 0, -0.5f, 2.0f);
        std::memcpy(g_tuning + 0x1c0 + 4 * k, &v, 4);
    }
    // curve records: kind byte, threshold, limit, curve offsets
    for (int r = 0; r < 8; ++r) {
        uint8_t* c = g_curves + 0x80 * r;
        c[0] = uint8_t(mix(112, r) % 3);
        const float th = rf(113, r, 0, 0.0f, 0.5f), lim = rf(114, r, 0, 0.5f, 8.0f);
        std::memcpy(c + 4, &th, 4), std::memcpy(c + 0x30, &lim, 4);
        const int64_t off = mix(115, r) % 3 ? 0x10 : 0;
        std::memcpy(c + 0x38, &off, 8);
    }
    {
        uint8_t* fbk = g_curves + 0x400;
        fbk[0] = uint8_t(mix(116) % 3);
        const float th = rf(117, 0, 0, 0.0f, 0.5f), lim = rf(118, 0, 0, 0.5f, 8.0f);
        std::memcpy(fbk + 4, &th, 4), std::memcpy(fbk + 0x128, &lim, 4);
        const int64_t off = mix(119) % 3 ? 0x10 : 0;
        std::memcpy(fbk + 0x130, &off, 8);
    }
    // object definitions (stride 0x100): +0x40 seat, +0x44 platform object, +0xb0 a quaternion
    for (int d = 0; d < 8; ++d) {
        uint8_t* def = g_defs + d * 0x100;
        const int32_t seat = mix(120, d) % 4 ? int32_t(mix(121, d) % 4) : -1;
        const int32_t plat = mix(122, d) % 4 ? int32_t(mix(123, d) % 8) : -1;
        std::memcpy(def + 0x40, &seat, 4), std::memcpy(def + 0x44, &plat, 4);
        const float x = rf(124, d), y = rf(125, d), z = rf(126, d), w = 0.6f;
        const float n = 1.0f / std::sqrt(x * x + y * y + z * z + w * w);
        const float q[4] = {x * n, y * n, z * n, w * n};
        std::memcpy(def + 0xb0, q, 16);
    }
    // objects (stride 0x800, header mask 0): +0x42 type, +0x68 handle, +0x7a0 handle
    for (int o = 0; o < 8; ++o) {
        uint8_t* obj = g_objs + o * 0x800;
        const uint64_t header = 0;
        std::memcpy(obj + 8, &header, 8);
        obj[0x42] = uint8_t(mix(127, o) % 3);
        const int32_t h = int32_t(mix(128, o) % 8);
        const int32_t h2 = mix(129, o) % 4 ? int32_t(mix(130, o) % 8) : -1;
        std::memcpy(obj + 0x68, &h, 4), std::memcpy(obj + 0x7a0, &h2, 4);
    }
}
uint32_t probe_log(uint64_t* out) {
    std::memcpy(out, g_log, g_log_n * 8);
    return g_log_n;
}
void recon(float dt, float f2, int32_t slot, uint32_t player, void* state, uint8_t* control, float* action) {
    d1::omaha::player_control_update_player(dt, f2, slot, player, static_cast<d1::engine::InputAbstractionPlayer*>(state),
                                            control, action);
}
uint64_t pcg() { return uint64_t(g_pcg); }
void probe_sway(int on) { g_sway = on != 0; }
void probe_platforms(int on) { g_platforms = on != 0; }
uint64_t defs() { return uint64_t(g_defs); }
uint64_t objs() { return uint64_t(g_objs); }
}
