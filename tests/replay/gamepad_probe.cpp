// The probe for verify_gamepad.py: engine/input/gamepad.cpp (the gamepad module 000ada40, 000adbd0, 000adc00,
// 000ae0c0, 000ae260, 000ae390 and the boot-time button check 0008a040) and their enhanced overrides (P0081),
// against the original.
//
// A controller modelled in the probe: buttons, sticks, triggers, motion, up to two touches with ids (kept or
// replaced from frame to frame), the touch pad's size, connection count and type. The console side reads it
// through stand-ins for libScePad (ScePadData, controller information; handles, failures, a read with no data
// yet) and the user service; the PC side through stand-ins for the PC controller device (pc_controller.h): the
// same controller in PC terms. Each case runs a few frames: faithful side, every call, argument and the
// module's and states' bytes compared; enhanced side, by meaning: the same gamepad states (sticks to the
// console's byte), connected answers, open slots, rumble and light per slot (as the console's bytes), and the
// boot check's calls (temporary storage mounted with the same skip, /download0 named).
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <string>

#include "engine/input/gamepad.h"
#include "pc_controller.h"

using namespace d1::engine;
using d1::image_global;

namespace d1::engine {
D1_GAME_ABI void gamepad_open_enhanced();
D1_GAME_ABI void gamepad_close_enhanced();
D1_GAME_ABI void gamepad_state_update_enhanced(uint32_t, const void*, GamepadState*, uint64_t, int32_t);
D1_GAME_ABI bool gamepad_poll_enhanced(uint32_t, int32_t, GamepadState*);
D1_GAME_ABI void gamepad_vibration_enhanced(bool, int32_t, uint64_t, const GamepadMotors*);
D1_GAME_ABI void gamepad_light_bar_enhanced(int32_t, const float (*)[3]);
D1_GAME_ABI bool boot_button_check_enhanced(bool);
}  // namespace d1::engine

namespace {
uint64_t g_seed, g_log, g_sem;
bool g_semantic;
int g_which;
uint64_t next() { return g_seed = g_seed * 6364136223846793005ull + 1442695040888963407ull, g_seed >> 11; }
// (the console's other bytes: their own sequence, so the model's stays the same on both sides)
uint64_t g_noise_seed;
uint8_t noise() { return uint8_t((g_noise_seed = g_noise_seed * 6364136223846793005ull + 1442695040888963407ull) >> 33); }
uint64_t below(uint64_t n) { return n ? next() % n : 0; }
float frand() { return float(below(1u << 24)) / float(1u << 24); }
void L(uint64_t v) { g_log = (g_log ^ v) * 0x100000001B3ull; }
void S(uint64_t v) { g_sem = (g_sem ^ v) * 0x100000001B3ull; if (getenv("PROBE_TRACE")) fprintf(stderr, "S %llx\n", (unsigned long long)v); }
uint64_t bytes(const void* p, size_t n) {
    uint64_t h = 0xcbf29ce484222325ull;
    for (size_t i = 0; i < n; ++i) h = (h ^ static_cast<const uint8_t*>(p)[i]) * 0x100000001B3ull;
    return h;
}

// --- the controller ---
struct Touch { uint16_t x, y; uint8_t id; };
struct Model {
    uint32_t buttons;  // the console's bits
    uint8_t lx, ly, rx, ry, l2, r2;
    float angular[3];
    uint32_t touches;
    Touch touch[2];
    uint16_t width, height;
    uint8_t connected_count, connection_type;
    bool connected;
} g_m;
void touch_frame() {  // keeps, moves, lifts or replaces touches
    g_m.touches = uint32_t(below(3));
    for (uint32_t k = 0; k < 2; ++k) {
        Touch& t = g_m.touch[k];
        if (below(3) == 0) t.id = uint8_t(below(g_semantic ? 0x80 : 0x100));
        t.x = uint16_t(below(2000)), t.y = uint16_t(below(1000));
    }
    if (g_m.touches == 2 && g_m.touch[0].id == g_m.touch[1].id && below(2)) g_m.touch[1].id ^= 1;
}
void model_frame() {
    static const uint32_t kBits[] = {0x10, 0x40, 0x80, 0x20, 0x8, 0x100000, 0x2, 0x4, 0x4000, 0x2000, 0x8000,
                                     0x1000, 0x400, 0x800, 0x100, 0x200, 0x1};
    g_m.buttons = 0;
    for (uint32_t b : kBits)
        if (below(3) == 0) g_m.buttons |= b;
    if (!g_semantic && below(4) == 0) g_m.buttons |= uint32_t(next());
    if (below(4) == 0) g_m.buttons |= 0x4010;  // Cross + d-pad up
    const auto byte = [] { return uint8_t(below(5) == 0 ? (below(2) ? 0 : 0xff) : below(5) == 0 ? 0x80 : below(256)); };
    g_m.lx = byte(), g_m.ly = byte(), g_m.rx = byte(), g_m.ry = byte(), g_m.l2 = byte(), g_m.r2 = byte();
    for (float& a : g_m.angular) a = (frand() - 0.5f) * 8.0f;
    touch_frame();
    if (below(5) == 0) g_m.connected_count = uint8_t(below(4));
    g_m.connected = g_semantic || below(8) != 0;
}

// --- the console's libScePad and user service ---
bool fail(uint64_t n) { return !g_semantic && below(n) == 0; }
int32_t g_handle, g_user;
uint32_t g_user_uninitialized;
bool g_user_fails;  // (both sides ask the user service)
uint32_t g_reads_empty;
struct PadData {
    uint32_t buttons;
    uint8_t lx, ly, rx, ry, l2, r2, pad_0a[2];
    float orientation[4], acceleration[3], angular[3];
    uint8_t touch_count, reserve_35[3];
    uint32_t reserve_38;
    struct { uint16_t x, y; uint8_t id, reserve[3]; } touch[2];
    bool connected;
    uint8_t pad_4d[3];
    uint64_t timestamp;
    uint8_t extension[0x10];
    uint8_t connected_count, reserve_69[0xf];
};
static_assert(sizeof(PadData) == 0x78);
void fill(PadData* d) {
    for (size_t i = 0; i < sizeof *d; ++i) reinterpret_cast<uint8_t*>(d)[i] = noise();
    d->buttons = g_m.buttons;
    d->lx = g_m.lx, d->ly = g_m.ly, d->rx = g_m.rx, d->ry = g_m.ry, d->l2 = g_m.l2, d->r2 = g_m.r2;
    for (int i = 0; i < 3; ++i) d->angular[i] = g_m.angular[i];
    d->touch_count = uint8_t(g_m.touches);
    for (int k = 0; k < 2; ++k) d->touch[k].x = g_m.touch[k].x, d->touch[k].y = g_m.touch[k].y, d->touch[k].id = g_m.touch[k].id;
    d->connected = g_m.connected;
    d->connected_count = g_m.connected_count;
}
constexpr int32_t kError = int32_t(0x80920001u);
D1_GAME_ABI int32_t pad_init() { L(1); return fail(6) ? kError : 0; }
D1_GAME_ABI int32_t pad_open(int32_t user, int32_t type, int32_t index, const void* p) {
    L(2), L(uint64_t(user)), L(uint64_t(type)), L(uint64_t(index)), L(uint64_t(p));
    return fail(6) ? kError : (g_handle = 0x100 + int32_t(noise() % 3) * 0x10);
}
D1_GAME_ABI int32_t pad_read(int32_t h, PadData* d, int32_t n) {
    L(3), L(uint64_t(h)), L(uint64_t(n));
    if (g_reads_empty) { --g_reads_empty; return 0; }
    fill(d);  // (a failed read's bytes: the caller must not use them)
    if (fail(8)) return kError;
    return 1;
}
D1_GAME_ABI int32_t pad_close(int32_t h) { L(4), L(uint64_t(h)); return 0; }
struct PadInformation {
    float pixel_density;
    uint16_t width, height;
    uint8_t dead_left, dead_right, connection_type, connected_count;
    bool connected;
    uint8_t pad_0d[3];
    int32_t device_class;
    uint8_t reserve[8];
};
D1_GAME_ABI int32_t pad_information(int32_t h, PadInformation* i) {
    L(5), L(uint64_t(h));
    if (fail(6)) return kError;
    for (size_t k = 0; k < sizeof *i; ++k) reinterpret_cast<uint8_t*>(i)[k] = noise();
    i->width = g_m.width, i->height = g_m.height;
    i->connection_type = g_m.connection_type, i->connected_count = g_m.connected_count;
    i->connected = g_m.connected;
    return 0;
}
D1_GAME_ABI int32_t pad_read_state(int32_t h, PadData* d) {
    L(6), L(uint64_t(h));
    fill(d);
    return fail(8) ? kError : 0;
}
// rumble and light by slot (the probe's handles: 0x100 + 0x10 * slot), as the console's bytes
D1_GAME_ABI int32_t pad_vibration(int32_t h, const uint8_t* p) {
    L(7), L(uint64_t(h)), L(p[0]), L(p[1]);
    S(7), S(uint64_t((h - 0x100) / 0x10)), S(p[0]), S(p[1]);
    return 0;
}
D1_GAME_ABI int32_t pad_light(int32_t h, const uint8_t* p) {
    L(8), L(uint64_t(h)), L(p[0]), L(p[1]), L(p[2]), L(p[3]);
    S(8), S(uint64_t((h - 0x100) / 0x10)), S(p[0]), S(p[1]), S(p[2]);
    return 0;
}

bool g_enhanced;  // the enhanced side runs: it must not ask the console (P0104)
void console() { if (g_enhanced) S(0xbad); }
D1_GAME_ABI int32_t user_initial(int32_t* u) {
    console(), L(9);
    if (g_user_uninitialized) { --g_user_uninitialized; return int32_t(0x80960002u); }
    *u = 0x777;  // (what a failed call leaves there: the caller must not use it)
    if (g_user_fails || fail(8)) return kError;
    *u = g_user;
    return 0;
}
D1_GAME_ABI int32_t user_initialize(const void* p) { console(), L(10), L(uint64_t(p)); return 0; }
D1_GAME_ABI int32_t sysmodule_load(uint32_t id) { console(), L(11), L(id); return 0; }
D1_GAME_ABI int32_t app_content_initialize(const uint8_t* init, const uint8_t* boot) {
    console(), L(12), L(bytes(init, 0x20)), L(bytes(boot, 0x28));
    return 0;
}
D1_GAME_ABI int32_t download_space(const char* path, uint64_t* kib) {
    console(), L(13), L(bytes(path, std::strlen(path)));
    *kib = 12345;
    return 0;
}
D1_GAME_ABI void sleep_ms(uint32_t ms) { L(14), L(ms); }
D1_GAME_ABI uint64_t temp_mount(bool skip) { L(15), L(skip), S(15), S(skip); return 0; }
D1_GAME_ABI void str_copy(char* to, const char* from, int64_t n) {
    L(16), L(uint64_t(to)), L(uint64_t(n)), S(16), S(uint64_t(to)), S(uint64_t(n));
    std::strncpy(to, from, size_t(n));
}
}  // namespace

// --- the PC controller device ---
namespace d1::controller {
bool read(int slot, State& out) {
    if (slot != 0) return false;
    out = State{};
    static const struct { uint32_t console, pc; } kMap[] = {
        {0x10, kDpadUp}, {0x40, kDpadDown}, {0x80, kDpadLeft}, {0x20, kDpadRight}, {0x8, kStart},
        {0x100000, kTouchpad}, {0x2, kLeftStick}, {0x4, kRightStick}, {0x4000, kSouth}, {0x2000, kEast},
        {0x8000, kWest}, {0x1000, kNorth}, {0x400, kLeftShoulder}, {0x800, kRightShoulder}};
    for (auto [c, p] : kMap)
        if (g_m.buttons & c) out.buttons |= p;
    const auto axis = [](uint8_t b) { return float(257 * int32_t(b) - 32768) / 32767.0f; };
    out.left_x = axis(g_m.lx), out.left_y = -axis(uint8_t(g_m.ly ^ 0xff));
    out.right_x = axis(g_m.rx), out.right_y = -axis(uint8_t(g_m.ry ^ 0xff));
    out.left_trigger = float(g_m.l2) / 255.0f, out.right_trigger = float(g_m.r2) / 255.0f;
    for (int i = 0; i < 3; ++i) out.gyro[i] = g_m.angular[i];
    out.fingers = g_m.touches;
    for (uint32_t k = 0; k < g_m.touches; ++k)
        out.finger[k] = {g_m.touch[k].id, float(g_m.touch[k].x) / float(g_m.width), float(g_m.touch[k].y) / float(g_m.height)};
    return true;
}
uint8_t byte(float v) { return v >= 1.0f ? 0xff : uint8_t(int32_t(v * 255.0f)); }
void rumble(int slot, float large, float small) {
    if (g_which != 4) return;
    S(7), S(uint64_t(slot)), S(uint8_t(int32_t(255.0f * large))), S(uint8_t(int32_t(255.0f * small)));
}
void light(int slot, float r, float g, float b) { S(8), S(uint64_t(slot)), S(byte(r)), S(byte(g)), S(byte(b)); }
}  // namespace d1::controller

namespace {
uint64_t g_original[7];
template <class F>
F* original(int which) { return reinterpret_cast<F*>(g_original[which]); }
GamepadState g_states[4];
GamepadMotors g_motors[4];
float g_colour[4][3];

// The module and states by meaning: slots open (and remote play), the states with the sticks as the
// console's bytes.
uint64_t state(bool semantic) {
    GamepadModule& m = gamepad_module();
    if (!semantic) return bytes(&m, sizeof m) ^ bytes(g_states, sizeof g_states) * 31;
    uint64_t h = m.open;
    // (the user is the console's: the PC's player slot needs none)
    for (const GamepadRecord& p : m.pad) h = (h * 3 + p.opened) * 3 + p.remote_play;
    for (GamepadState s : g_states) {
        for (int16_t& v : s.stick) v = int16_t((int32_t(v) + 32768 + 128) / 257);
        h = h * 0x100000001B3ull ^ bytes(&s, sizeof s);
    }
    return h;
}
void randomize_module() {
    GamepadModule& m = gamepad_module();
    for (size_t i = 0; i < sizeof m; ++i) reinterpret_cast<uint8_t*>(&m)[i] = uint8_t(next());
    for (int i = 0; i < 4; ++i) {
        GamepadRecord& p = m.pad[i];
        p.handle = 0x100 + 0x10 * i;
        p.opened = g_semantic ? i == 0 : below(2);
        p.remote_play = g_semantic ? false : below(2);
        p.touch_width = float(g_m.width), p.touch_height = float(g_m.height);
        if (!g_semantic && below(8) == 0)
            p.touch_width = below(3) == 0 ? __builtin_bit_cast(float, 0x38d1b717u) : below(2) ? 0.0f : -float(g_m.width);
    }
}
void randomize_states() {
    for (GamepadState& s : g_states) {
        for (size_t i = 0; i < sizeof s; ++i) reinterpret_cast<uint8_t*>(&s)[i] = uint8_t(next());
        for (GamepadTouch& t : s.touch) {
            if (below(2)) t.frames = 0;
            if (below(2)) t.id = g_m.touch[below(2)].id;
            if (g_semantic) for (float* v : {t.start, t.position}) v[0] = frand(), v[1] = frand(), v[2] = 0, v[3] = 1;
        }
        if (below(3) == 0) s.trigger_ms[0] = s.button_ms[3] = 0xfff0;
        if (below(3) == 0) s.trigger_frames[1] = s.button_frames[5] = 0xfe;
        if (below(4) == 0) s.touch[below(2)].frames = 0xff;  // (wraps to free)
        if (below(4) == 0) s.touch[1].id = s.touch[0].id;
        for (float& f : s.motion) f = frand();
    }
}
int32_t frame_ms() {
    switch (below(10)) {
    case 0: return -int32_t(below(70000));
    case 1: return int32_t(below(70000));
    default: return int32_t(below(125)) - 5;
    }
}

uint64_t run(int which, int side) {
    const bool o = side == 0, f = side == 1;
    g_enhanced = side == 2;
    uint64_t r = 0;
    const auto mix = [&](uint64_t v) { r = (r ^ v) * 0x100000001B3ull; };
    switch (which) {
    case 0:
        if (o) original<D1_GAME_ABI void()>(0)(); else if (f) gamepad_open(); else gamepad_open_enhanced();
        break;
    case 1:
        if (o) original<D1_GAME_ABI void()>(1)(); else if (f) gamepad_close(); else gamepad_close_enhanced();
        break;
    case 2:
    case 3: {
        const int frames = 1 + int(below(6));
        for (int k = 0; k < frames; ++k) {
            if (k) model_frame();
            const uint32_t pad = uint32_t(below(4));
            const int32_t ms = frame_ms();
            if (which == 2) {
                PadData d;
                fill(&d);
                d1::controller::State c;
                d1::controller::read(0, c);
                if (o) original<D1_GAME_ABI void(uint32_t, const void*, GamepadState*, uint64_t, int32_t)>(2)(pad, &d, &g_states[pad], 0, ms);
                else if (f) gamepad_state_update(pad, &d, &g_states[pad], 0, ms);
                else gamepad_state_update_enhanced(pad, &c, &g_states[pad], 0, ms);
            } else {
                const bool c = o ? original<D1_GAME_ABI bool(uint32_t, int32_t, GamepadState*)>(3)(pad, ms, &g_states[pad])
                             : f ? gamepad_poll(pad, ms, &g_states[pad]) : gamepad_poll_enhanced(pad, ms, &g_states[pad]);
                mix(c);
            }
        }
        break;
    }
    case 4: {
        const bool stop = below(3) == 0;
        const int32_t count = g_semantic ? 4 : int32_t(below(7)) - 1;
        if (o) original<D1_GAME_ABI void(bool, int32_t, uint64_t, const GamepadMotors*)>(4)(stop, count, 0, g_motors);
        else if (f) gamepad_vibration(stop, count, 0, g_motors);
        else gamepad_vibration_enhanced(stop, count, 0, g_motors);
        break;
    }
    case 5: {
        const int32_t count = g_semantic ? 4 : int32_t(below(7)) - 1;
        if (o) original<D1_GAME_ABI void(int32_t, const float (*)[3])>(5)(count, g_colour);
        else if (f) gamepad_light_bar(count, g_colour);
        else gamepad_light_bar_enhanced(count, g_colour);
        break;
    }
    case 6: {
        const bool skip = below(2);
        std::memset(&image_global<char>(0x01ac6240), 0, 0x10);
        mix(o ? original<D1_GAME_ABI bool(bool)>(6)(skip) : f ? boot_button_check(skip) : boot_button_check_enhanced(skip));
        mix(bytes(&image_global<char>(0x01ac6240), 0x10));
        break;
    }
    }
    mix(state(g_semantic));
    return r;
}
std::string g_report;
}  // namespace

extern "C" {
uint64_t probe_fn(int i) {
    static const void* const kFns[] = {
        reinterpret_cast<const void*>(&pad_init), reinterpret_cast<const void*>(&pad_open),
        reinterpret_cast<const void*>(&pad_read), reinterpret_cast<const void*>(&pad_close),
        reinterpret_cast<const void*>(&pad_information), reinterpret_cast<const void*>(&pad_read_state),
        reinterpret_cast<const void*>(&pad_vibration), reinterpret_cast<const void*>(&pad_light),
        reinterpret_cast<const void*>(&user_initial), reinterpret_cast<const void*>(&user_initialize),
        reinterpret_cast<const void*>(&sysmodule_load), reinterpret_cast<const void*>(&app_content_initialize),
        reinterpret_cast<const void*>(&download_space), reinterpret_cast<const void*>(&sleep_ms),
        reinterpret_cast<const void*>(&temp_mount), reinterpret_cast<const void*>(&str_copy)};
    return reinterpret_cast<uint64_t>(kFns[i]);
}
void probe_set_original(int which, uint64_t addr) { g_original[which] = addr; }
const char* probe_report() { return g_report.c_str(); }

uint64_t probe_run(int which, uint64_t seed, uint64_t cases, uint64_t* checked) {
    g_which = which;
    for (uint64_t c = 0; c < cases; ++c) {
        for (int pass = 0; pass < 2; ++pass) {
            g_semantic = pass == 1;
            uint64_t out[2], logs[2];
            for (int s = 0; s < 2; ++s) {
                g_seed = seed * 0x9E3779B97F4A7C15ull + c * 2 + uint64_t(pass) + 1;
                g_noise_seed = g_seed ^ 0x5bd1e995;
                g_m = {};
                g_m.width = uint16_t(1 + below(2000)), g_m.height = uint16_t(1 + below(1000));
                g_m.connection_type = uint8_t(g_semantic ? 2 * below(2) : below(3));
                for (Touch& t : g_m.touch) t.id = uint8_t(below(4));
                model_frame();
                g_user = int32_t(g_semantic ? 1 + below(1000) : below(4) == 0 ? 0 : 1 + below(1000));
                g_user_uninitialized = uint32_t(below(2));
                g_user_fails = below(8) == 0 && !g_semantic;  // (with no user the console opens no pad)
                g_reads_empty = uint32_t(below(3));
                randomize_module();
                randomize_states();
                for (GamepadMotors& m : g_motors) {
                    m.large = frand(), m.small = frand();
                    if (!g_semantic && below(6) == 0) m.large = (frand() - 0.5f) * 4.0f;
                }
                for (auto& col : g_colour)
                    for (float& v : col) {
                        v = below(3) == 0 ? frand() * 0.05f : below(4) == 0 ? frand() * 0.0001f : frand() * 1.2f - 0.1f;
                        if (!g_semantic && below(20) == 0) v = std::nanf("");
                    }
                g_log = g_sem = 0;
                out[s] = run(which, g_semantic ? (s ? 2 : 0) : s);
                logs[s] = g_semantic ? g_sem : g_log;
            }
            if (out[0] != out[1] || logs[0] != logs[1]) {
                char b[160];
                std::snprintf(b, sizeof b, "%s: result %llx/%llx, calls %s", g_semantic ? "enhanced" : "faithful",
                              (unsigned long long)out[0], (unsigned long long)out[1], logs[0] == logs[1] ? "same" : "differ");
                g_report = b;
                return c + 1;
            }
            ++checked[pass];
        }
    }
    return 0;
}
}
