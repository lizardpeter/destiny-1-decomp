// The probe for verify_control_program.py: control_program_run (00744990) against the original, and its enhanced
// override (P0082). Every callee is a recorder: it logs its call (arguments by value, or by content for the
// caller's buffers) and returns values that depend only on the case's seed. The control programs, the tag and
// object tables, the players' block, the control records and the input state are the probe's. The event, the
// program slots, the program's data, the records and the calls must come out the same.
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>

#include "omaha/player_control/control_program.h"
#include "pc_frontend.h"

using namespace d1::omaha;
using d1::image_global;

namespace d1::omaha {
D1_GAME_ABI void control_program_run_enhanced(float, float, int32_t, uint32_t, ControlEvent*);
}

namespace {
uint64_t g_seed, g_log;
uint32_t g_calls;
uint64_t next() { return g_seed = g_seed * 6364136223846793005ull + 1442695040888963407ull, g_seed >> 11; }
uint64_t below(uint64_t n) { return next() % n; }
void L(uint64_t v) { g_log = (g_log ^ v) * 0x100000001B3ull; }
void C_(uint64_t id) { L(id), L(++g_calls); }
uint64_t bytes(const void* p, size_t n) {
    uint64_t h = 0xcbf29ce484222325ull;
    for (size_t i = 0; i < n; ++i) h = (h ^ static_cast<const uint8_t*>(p)[i]) * 0x100000001B3ull;
    return h;
}
uint64_t fb(float f) { return __builtin_bit_cast(uint32_t, f); }
void noise(void* p, size_t n) { for (size_t i = 0; i < n; ++i) static_cast<uint8_t*>(p)[i] = uint8_t(next()); }
float edge() {
    static const float k[] = {0.0f, -0.0f, 0.5f, -0.5f, 0.50001f, -0.75f, 1.0f};
    return below(2) ? k[below(7)] : float(below(2001)) / 1000.0f - 1.0f;
}

// --- memory the function reads through pointers ---
alignas(64) ControlPrograms g_programs;
alignas(64) uint8_t g_control[4][0x1a0];
alignas(64) uint8_t g_objects[8][0x1000];
alignas(64) uint8_t g_players[4 * 0x2af0];
alignas(64) uint8_t g_record[0x10];
alignas(64) uint8_t g_tags[4][0x200];
alignas(64) uint8_t g_pools[1024][0x40];
alignas(64) uint8_t g_tuning[0x200], g_part[0x40];
const void* g_pool_table = g_pools;
constexpr uint64_t kBlock = 0x40;  // the program's offset in its tag

bool g_menu, g_loading, g_dev, g_screen, g_cinematic, g_keep;
int32_t g_mode, g_unit[4];
bool g_model;
bool g_has[4];

#define R D1_GAME_ABI
R int32_t r923110(int32_t s) { C_(1), L(uint64_t(s)); return g_unit[s & 3]; }
R void r914540(ControlEvent* e) {
    C_(2);
    std::memset(static_cast<void*>(e), 0, sizeof *e);
    e->unknown_3c = e->weapon_set = e->weapon = -1, e->unknown_00[1] = 0xff;
    e->target_ref = ~0ull;
}
R void* r928560(uint32_t p) { C_(3), L(p); return &d1::engine::input_abstraction_player(int(p & 3)); }
R int32_t r10c430() { C_(4); return g_mode; }
R uint32_t r8e3b10(int32_t s) { C_(5), L(uint64_t(s)); return g_menu; }
R uint32_t r1dad30() { C_(6); return g_loading; }
R uint32_t r14d0() { C_(7); return g_dev; }
R void* r958d30() { C_(8); return g_part; }
R int32_t r9230f0(int32_t s) { C_(9), L(uint64_t(s)); return s + 0x40; }
R int32_t r9231e0(int32_t i) { C_(10), L(uint64_t(i)); return i + 7; }
R uint32_t r959fc0(void* s, int32_t p) { C_(11), L(s == g_part), L(uint64_t(p)); return g_screen; }
bool g_finds;
int32_t g_found_tag;
R void r744850(int32_t s) { C_(12), L(uint64_t(s)); if (g_finds) g_programs.slot[s & 3].tag = g_found_tag; }
R void r73d590(ControlEvent* e) { r914540(e); L(13); }
R uint8_t* r91ab30(int32_t s) { C_(14), L(uint64_t(s)); return g_control[s & 3]; }
R void r62a590(void* t) { C_(15); std::memset(t, 0x3c, 0x40); }
R int32_t rbd5bf0(int32_t u) { C_(16), L(uint64_t(u)); return int32_t(below(3)); }
R void rbd5b80(int32_t u, int32_t* out) { C_(17), L(uint64_t(u)); out[0] = int32_t(below(3)), out[1] = int32_t(below(5)) - 1; }
R uint32_t rbd1c50(const uint8_t* p) { C_(18), L(p[0]), L(p[5]); return below(3) == 0; }
R uint32_t rbd51e0(int32_t u, uint8_t* q) { C_(19), L(uint64_t(u)), L(q[0x28]); noise(q, 0x28); return below(4) != 0; }
R int32_t r354cf0(const uint8_t* q) { C_(20), L(bytes(q, 0x28)); return int32_t(below(4)); }
R int32_t r3554c0(const uint8_t* q) { C_(21), L(bytes(q, 0x28)); return int32_t(below(3)); }
R void r928520(uint8_t* out, uint32_t p) { C_(22), L(p); noise(out, 0xa8); out[0x9a] = uint8_t(below(3) ? 1 + below(9) : 0); }
R const uint8_t* rbcf4a0(int32_t u, int32_t k) { C_(23), L(uint64_t(u)), L(uint64_t(k)); return g_part; }
R int32_t rbd3540(int32_t u) { C_(24), L(uint64_t(u)); return below(3) ? int32_t(below(100)) : -1; }
R uint32_t rbd1b80(const uint8_t* b) { C_(25), L(b[0x10]), L(b[0x11]); return below(4) != 0; }
R uint32_t rbc9790(int32_t w) { C_(26), L(uint64_t(w)); return below(3) != 0; }
R void r91b500(float dt, float f2, int32_t s, uint32_t p, d1::engine::InputAbstractionPlayer* in, uint8_t* c, float* a) {
    C_(27), L(fb(dt)), L(fb(f2)), L(uint64_t(s)), L(p), L(in == &d1::engine::input_abstraction_player(int(p & 3)));
    L(c == g_control[s & 3]), L(uint16_t(c[0x4e] | c[0x4f] << 8)), L(bytes(a, 0x80));
    for (int i = 0; i < 12; ++i) a[i] = edge();
    noise(a + 12, 0x44);
    for (float& v : in->axes) v = below(3) ? 0.0f : edge();
    if (below(8) == 0) in->axes[4] = std::nanf("");
    c[0x140] = below(3) == 0;
}
R uint32_t r8e3ae0(int32_t s) { C_(28), L(uint64_t(s)); return below(4) == 0; }
R void r920b90(float a, float b, float c, float d, int32_t s, const float* act) {
    C_(29), L(fb(a)), L(fb(b)), L(fb(c)), L(fb(d)), L(uint64_t(s)), L(bytes(act, 0x80));
}
R const uint8_t* r526f80() { C_(30); return g_tuning; }
R void r353510(const uint8_t* code, const ControlProgramInput* in, ControlEvent* out) {
    C_(31), L(bytes(code, 0x10)), L(bytes(in, sizeof *in)), L(bytes(out, sizeof *out));
    noise(out, 0xdc);
    if (below(4) == 0)  // the program's swap button
        for (ControlProgramSlot& s : g_programs.slot) s.weapon = int32_t(below(4)) - 1;
}
R void* rmemcpy(void* to, const void* from, uint64_t n) { return std::memcpy(to, from, n); }  // (not logged: the reconstruction copies inline)
R void r72050(uint64_t* out, int32_t id) { C_(33), L(uint64_t(id)); out[0] = uint64_t(uint32_t(id)) * 0x9E3779B97F4A7C15ull, out[1] = 5; }
R uint32_t r5c4590() { C_(34); return !g_model && below(4) == 0; }
R int32_t rbd5340(int32_t u, int32_t i) {
    C_(35), L(uint64_t(u)), L(uint64_t(i));
    if (g_model) return i >= 0 && i < 4 && g_has[i] ? 0x500 + i : -1;
    return below(2) ? -1 : int32_t(below(50));
}
// (as the engine's: the first usable from `from + step` on, in the step's direction)
int32_t model_next(int32_t from, int32_t step) {
    int32_t i = from == -1 ? 0 : (from + 4 + step) % 4;
    for (int k = 0; k < 4; ++k, i = (i + (step < 0 ? 3 : 1)) % 4)
        if (g_has[i]) return i;
    return -1;
}
R int32_t rbd7310(int32_t u, int32_t from, int32_t step) {
    C_(36), L(uint64_t(u)), L(uint64_t(from)), L(uint64_t(step));
    return g_model ? model_next(int16_t(from), int16_t(step)) : int32_t(below(5)) - 1;
}
R uint32_t r9828d0(uint32_t p) { C_(37), L(p); return uint32_t(below(256)); }
R uint32_t r3f6ff0() { C_(38); return g_cinematic; }
R uint32_t r3f7050() { C_(39); return g_keep; }
R uint32_t r913f50(int32_t u) { C_(40), L(uint64_t(u)); return 0xabcd0000u | uint32_t(u & 3); }
#undef R

void set_ptr(uint64_t va, const void* p) { image_global<const void*>(va) = p; }
void fill() {
    noise(&g_programs, sizeof g_programs), noise(g_control, sizeof g_control), noise(g_objects, sizeof g_objects);
    noise(g_players, sizeof g_players), noise(g_tags, sizeof g_tags), noise(g_tuning, sizeof g_tuning), noise(g_part, sizeof g_part);
    auto put = [](void* at, auto v) { std::memcpy(at, &v, sizeof v); };
    // objects: 0x1000 each, a header the mask cuts to 0 or 0x20; a unit's body is another object
    for (int i = 0; i < 8; ++i) {
        put(g_objects[i] + 8, uint64_t(0xffff0000));
        put(g_objects[i] + 0x68, int32_t(0x4000 | (i * 3 + 1) % 8));
        g_objects[i][0x9d1] = below(3) ? uint8_t(below(4)) : 0xff;
    }
    set_ptr(0x026897f8, g_objects), image_global<uint32_t>(0x02689800) = 0x1000, image_global<int32_t>(0x02689818) = 0xff;
    put(g_part + 0x18, int32_t(0x2000 | below(8)));
    // tags: pool 0 of the table, one program each
    std::memset(g_pools, 0, sizeof g_pools);
    put(g_pools[0] + 0x10, static_cast<const uint8_t*>(g_tags[0])), put(g_pools[0] + 0x30, uint32_t(0x200));
    put(g_pools[0] + 0x34, int32_t(0));
    for (auto& t : g_tags) {
        put(t + kBlock + 0x20, below(5) == 0 ? int32_t(below(2)) - 1 : int32_t(0x1234));
        put(t + kBlock + 0x28, below(6) == 0 ? -1 : int32_t(77));
    }
    set_ptr(0x01a238a0, &g_pool_table);
    put(g_record + 8, static_cast<const uint8_t*>(g_players));
    set_ptr(0x0273ea80, g_record), set_ptr(kControlPrograms, &g_programs);
    g_programs.loaded = below(12) == 0 ? -1 : 3;
    for (ControlProgramSlot& s : g_programs.slot) {
        s.tag = below(6) == 0 ? -1 : int32_t(below(4));
        s.block = kBlock;
        s.weapon_set = int32_t(below(3)), s.weapon = int32_t(below(5)) - 1;
        s.target_id = int32_t(next());
    }
    g_finds = below(3) != 0, g_found_tag = int32_t(below(4));
    put(g_tuning + 0x1d8, int32_t(below(6)));
    for (auto& c : g_control) put(c + 0xcc, int32_t(below(9)) - 2);
    for (int p = 0; p < 4; ++p) {
        auto& in = d1::engine::input_abstraction_player(p);
        noise(&in, sizeof in);
        for (auto& b : in.buttons) {
            b.analog = below(3) ? 1.0f : edge();
            b.unknown_10 = below(2) ? 0x25 : int32_t(below(3)), b.unknown_0c = int32_t(below(3));
        }
    }
    g_mode = below(8) == 0 ? (below(2) ? 7 : 9) : int32_t(below(12));
    g_menu = below(12) == 0, g_loading = below(12) == 0, g_dev = below(16) == 0, g_screen = below(12) == 0;
    g_cinematic = below(4) == 0, g_keep = below(2);
    for (int32_t& u : g_unit) u = below(6) == 0 ? -1 : int32_t(0x6000 | below(8));
    for (bool& h : g_has) h = below(4) != 0;
}
uint64_t g_original;
ControlEvent g_event;
using Fn = D1_GAME_ABI void(float, float, int32_t, uint32_t, ControlEvent*);
d1::render::WeaponRequest g_request;
uint32_t g_takes;
uint64_t state() {
    uint64_t h = bytes(&g_event, sizeof g_event);
    h = h * 31 + bytes(&g_programs, sizeof g_programs), h = h * 31 + bytes(g_control, sizeof g_control);
    h = h * 31 + bytes(g_tags, sizeof g_tags), h = h * 31 + bytes(g_objects, sizeof g_objects);
    return h * 31 + bytes(&d1::engine::input_abstraction_player(0), 4 * sizeof(d1::engine::InputAbstractionPlayer));
}
std::string g_report;
}  // namespace

namespace d1::render {
WeaponRequest take_weapon_request() {
    ++g_takes;
    const WeaponRequest r = g_request;
    g_request = {};
    return r;
}
}  // namespace d1::render

extern "C" {
uint64_t probe_fn(int i) {
    static const void* const k[] = {
        (const void*)&r923110, (const void*)&r914540, (const void*)&r928560, (const void*)&r10c430, (const void*)&r8e3b10,
        (const void*)&r1dad30, (const void*)&r14d0,   (const void*)&r958d30, (const void*)&r9230f0, (const void*)&r9231e0,
        (const void*)&r959fc0, (const void*)&r744850, (const void*)&r73d590, (const void*)&r91ab30, (const void*)&r62a590,
        (const void*)&rbd5bf0, (const void*)&rbd5b80, (const void*)&rbd1c50, (const void*)&rbd51e0, (const void*)&r354cf0,
        (const void*)&r3554c0, (const void*)&r928520, (const void*)&rbcf4a0, (const void*)&rbd3540, (const void*)&rbd1b80,
        (const void*)&rbc9790, (const void*)&r91b500, (const void*)&r8e3ae0, (const void*)&r920b90, (const void*)&r526f80,
        (const void*)&r353510, (const void*)&rmemcpy, (const void*)&r72050,  (const void*)&r5c4590, (const void*)&rbd5340,
        (const void*)&rbd7310, (const void*)&r9828d0, (const void*)&r3f6ff0, (const void*)&r3f7050, (const void*)&r913f50};
    return i < int(sizeof k / sizeof k[0]) ? uint64_t(k[i]) : 0;
}
void probe_set_original(uint64_t a) { g_original = a; }
const char* probe_report() { return g_report.c_str(); }

// pass 0: faithful; 1: enhanced with nothing requested (both identical to the original, calls included);
// 2: enhanced with a weapon asked for: the original's result with that weapon wanted, by the modelled inventory.
uint64_t probe_run(uint64_t seed, uint64_t cases, uint64_t* checked) {
    for (uint64_t c = 0; c < cases; ++c)
        for (int pass = 0; pass < 3; ++pass) {
            uint64_t out[2], logs[2];
            ControlEvent ev[2];
            int32_t wanted[2][4];
            int32_t slot = 0;
            d1::render::WeaponRequest asked{};
            for (int side = 0; side < 2; ++side) {
                g_seed = seed * 0x9E3779B97F4A7C15ull + c * 3 + uint64_t(pass) + 1;
                g_log = 0, g_calls = 0, g_model = pass == 2, g_takes = 0;
                fill();
                noise(&g_event, sizeof g_event);
                slot = int32_t(below(4));
                const uint32_t player = uint32_t(below(5));
                const float dt = edge(), f2 = edge();
                g_request = {};
                if (pass == 2) {
                    if (below(2)) g_request.index = int(below(3));
                    else g_request.step = below(2) ? 1 : -1;
                    asked = g_request;
                }
                if (side == 0) reinterpret_cast<Fn*>(g_original)(dt, f2, slot, player, &g_event);
                else if (pass == 0) control_program_run(dt, f2, slot, player, &g_event);
                else control_program_run_enhanced(dt, f2, slot, player, &g_event);
                out[side] = state(), logs[side] = g_log, ev[side] = g_event;
                for (int s = 0; s < 4; ++s) wanted[side][s] = g_programs.slot[s].weapon;
            }
            const char* wrong = nullptr;
            if (pass < 2) {
                if (out[0] != out[1]) wrong = "state";
                else if (logs[0] != logs[1]) wrong = "calls";
            } else {
                // The original's wanted weapon moved by the request, when the slot's program took the input (the
                // enhanced side asked then) and has a weapon there; everything else in the event the same.
                int32_t want = wanted[0][slot];
                if (g_takes) {
                    if (asked.index >= 0 && g_has[asked.index]) want = asked.index;
                    if (asked.step) {
                        int32_t w = want;
                        for (int k = 0; k < 4; ++k) {
                            w = model_next(w, asked.step);
                            if (w != 3) break;
                        }
                        if (w >= 0 && w != 3) want = w;
                    }
                }
                if (wanted[1][slot] != want) wrong = "wanted weapon";
                for (int s = 0; s < 4; ++s)
                    if (s != slot && wanted[0][s] != wanted[1][s]) wrong = "another slot's weapon";
                if (g_takes && !g_cinematic) {
                    int32_t carried = want;
                    if (carried == -1 || !g_has[carried]) {
                        const int32_t n = model_next(carried, 0);
                        carried = n == 3 && carried == -1 ? -1 : n;
                    }
                    if (ev[1].weapon != carried) wrong = "event weapon";
                }
                ev[0].weapon = ev[1].weapon;
                if (std::memcmp(&ev[0], &ev[1], sizeof ev[0])) wrong = "event";
            }
            if (wrong) {
                char b[120];
                std::snprintf(b, sizeof b, "pass %d: %s", pass, wrong);
                g_report = b;
                return c + 1;
            }
            ++checked[pass];
        }
    return 0;
}
}
