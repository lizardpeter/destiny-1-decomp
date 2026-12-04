// input_abstraction_update (00926910): builds each player's abstract buttons, sticks and axes from the pad,
// or for player 0 from the keyboard and mouse while the pad is idle. The file path is a proposal
// (docs/source-tree.md); the names are made up (records/names.tsv). Each section is a helper declared in
// include/engine/input/input_abstraction_update.h so the enhanced override can reuse all but one.
#include <emmintrin.h>

#include <cmath>
#include <cstring>

#include "engine/input/input_abstraction_update.h"

namespace d1::engine {

namespace {
// Callees at their original addresses (reconstructed or not; imports through their jump slots).
template <class F>
F* fn(uint64_t va) { return game_function<F>(va); }
bool should_reset_players() { return fn<D1_GAME_ABI bool()>(0x00001f70)(); }
void reset_player(int p) { fn<D1_GAME_ABI void(int32_t)>(0x00926600)(p); }
void take_input() { fn<D1_GAME_ABI void()>(0x000ad120)(); }
void release_input() { fn<D1_GAME_ABI void()>(0x000ad140)(); }
uint8_t* pad_state(int p) { return fn<D1_GAME_ABI uint8_t*(int32_t)>(0x000ad490)(p); }
const uint8_t* stick_settings(int p) { return fn<D1_GAME_ABI const uint8_t*(int32_t)>(0x005287f0)(p); }
float atan2f_(float y, float x) { return fn<D1_GAME_ABI float(float, float)>(0x012aaf80)(y, x); }   // atan2f
float fsin(float a, int32_t q, int32_t s) { return fn<D1_GAME_ABI float(float, int32_t, int32_t)>(0x012aaa30)(a, q, s); }  // _FSin
double vector_length(const double* v) { return fn<D1_GAME_ABI double(const double*)>(0x000ab190)(v); }
void set_stick(int16_t* stick, int32_t x, int32_t y) { fn<D1_GAME_ABI void(int16_t*, int32_t, int32_t)>(0x0092e580)(stick, x, y); }
float smooth(float current, float target, float rate) { return fn<D1_GAME_ABI float(float, float, float)>(0x000915e0)(current, target, rate); }
const int64_t* remap_table(int p) { return fn<D1_GAME_ABI const int64_t*(int32_t)>(0x005288b0)(p); }
uint8_t remap_bit(int p) { return fn<D1_GAME_ABI uint8_t(int32_t)>(0x00528780)(p); }
uint32_t remap_button(uint8_t id) { return fn<D1_GAME_ABI uint32_t(uint8_t)>(0x00528a00)(id); }
void sticks_to_axes(int p, int16_t* sticks, float* out) { fn<D1_GAME_ABI void(int32_t, int16_t*, float*)>(0x00926320)(p, sticks, out); }
bool negate_look_horizontal_default() { return fn<D1_GAME_ABI bool()>(0x000014d0)(); }
bool all_zero(const void* p, uint64_t n) { return fn<D1_GAME_ABI bool(const void*, uint64_t)>(0x0005ce00)(p, n); }
uint32_t key_down_frames(int32_t k) { return fn<D1_GAME_ABI uint8_t(int32_t)>(0x000ad300)(k); }
uint32_t key_held_time(int32_t k) { return fn<D1_GAME_ABI uint16_t(int32_t)>(0x000ad3a0)(k); }
const int32_t* mouse_state() { return fn<D1_GAME_ABI const int32_t*()>(0x000ad670)(); }
uint32_t mouse_down_frames(int32_t b) { return fn<D1_GAME_ABI uint8_t(int32_t)>(0x000ad6a0)(b); }
uint32_t mouse_held_time(int32_t b) { return fn<D1_GAME_ABI uint16_t(int32_t)>(0x000ad6c0)(b); }

// Conversions as the original does them (cvttss2si / cvttsd2si, low 16 bits kept).
int32_t trunc_f(float f) { return _mm_cvttss_si32(_mm_set_ss(f)); }
int32_t trunc_d(double d) { return _mm_cvttsd_si32(_mm_set_sd(d)); }
float negate(float f) {
    uint32_t u;
    std::memcpy(&u, &f, 4);
    u ^= 0x80000000u;
    std::memcpy(&f, &u, 4);
    return f;
}

constexpr float kStickScale = 3.0518509e-05f;  // 1/32767 (0166b898)

// A float into the stick's s16 range: >= 32767 is 32767, <= -32768 (or NaN) is -32768.
int16_t to_stick(float f) {
    if (f > -32768.0f) {
        if (!(32767.0f > f)) return 0x7fff;
        return int16_t(trunc_f(f));
    }
    return int16_t(-32768);
}

// Rescales one axis past an axial dead zone to the full range.
double past_dead_zone(double v, double dz) {
    double r = 0.0;
    if (v > dz) r = (v - dz) * 32767.0 / (32767.0 - dz);
    if (-dz > v) r = (dz + v) * -32768.0 / (dz + -32768.0);
    return r;
}

void release_button(InputAbstractButton& b) {
    b.down_frames_before = b.down_frames;
    b.held_time = 0;
    b.down_frames = 0;
    b.analog = 0.0f;
    if (b.flags & 1) b.flags &= 0xfe;
}

// One stick (s = 0 left, 1 right) of player p from its pad.
void update_stick(int p, const uint8_t* pad, int s) {
    InputAbstractionPlayer& pl = input_abstraction_player(p);
    int16_t* stick = pl.sticks[s];
    std::memcpy(stick, pad + 0x44 + 4 * s, 4);
    const bool custom = image_global<uint8_t>(kInputCustomDeadZonesVa) != 0;

    if (custom) {
        if (const uint8_t* cfg = stick_settings(p); cfg && int8_t(cfg[1]) != 1) {
            const int16_t x = stick[0];
            float scale = 1.0f;
            if (int8_t(cfg[1]) == 2) {
                // Square to circle: the stick's direction, scaled so the square's corner reaches the circle.
                float fy = float(stick[1]) * kStickScale;
                if (!(fy + 1.0f >= 0.0f)) fy = -1.0f;
                float fx = float(x) * kStickScale;
                const float fx1 = fx + 1.0f;
                const float cy = fy + -1.0f >= 0.0f ? 1.0f : fy;
                if (!(fx1 >= 0.0f)) fx = -1.0f;
                const float cx = fx + -1.0f >= 0.0f ? 1.0f : fx;
                const float ax = std::fabs(cx), ay = std::fabs(cy);
                float len = 1.0f;
                if (ax > 0.0001f && ay > 0.0001f) {
                    float v0, v1;
                    if (ax > ay) v0 = 1.0f, v1 = ay / ax;
                    else v0 = ax / ay, v1 = 1.0f;
                    len = std::sqrt(v0 * v0 + v1 * v1);
                }
                scale = 1.0f / len;
            }
            stick[0] = to_stick(scale * float(x));
            stick[1] = to_stick(scale * float(stick[1]));
        }
    }

    int16_t dz = int16_t(image_global<uint16_t>(kInputStickDeadZonesVa + 2 * s));
    if (custom) {
        if (const uint8_t* cfg = stick_settings(p)) {
            float v;
            std::memcpy(&v, cfg + 4, 4);
            if (v > 0.0f) {
                dz = 0x7fff;
                if (1.0f > v) dz = int16_t(trunc_f(v * 32767.0f));
            } else {
                dz = 0;
            }
        }
    }
    const double d = double(dz);
    const int16_t nx = int16_t(trunc_d(past_dead_zone(double(stick[0]), d)));
    stick[0] = nx;
    const int16_t ny = int16_t(trunc_d(past_dead_zone(double(stick[1]), d)));
    stick[1] = ny;
    pl.stick_angle[s] = atan2f_(float(ny), float(nx));

    if (!custom) return;
    const uint8_t* cfg = stick_settings(p);
    if (!cfg) return;
    float v;
    std::memcpy(&v, cfg + 8, 4);
    int16_t radial;
    if (v > 0.0f) {
        radial = 0x7fff;
        if (1.0f > v) {
            radial = int16_t(trunc_f(v * 32767.0f));
            if (radial <= 0) return;
        }
    } else {
        return;
    }
    // Radial dead zone: the stick's length (clamped, as the original evaluates it) past the zone.
    const double vec[2] = {double(stick[0]), double(stick[1])};
    double len;
    bool high = false;
    if (vector_length(vec) > -32768.0) {
        if (!(32767.0 > vector_length(vec))) len = 32767.0, high = true;
    }
    if (!high) {
        if (vector_length(vec) > -32768.0) len = vector_length(vec);
        else len = -32768.0;
    }
    const double r = double(radial);
    if (len > r) {
        const double scaled = (len - r) * 32767.0 / (32767.0 - r);
        const double cx = scaled * double(fsin(pl.stick_angle[s], 1, 0));
        const float sn = fsin(pl.stick_angle[s], 0, 0);
        set_stick(stick, int16_t(trunc_d(cx)), int16_t(trunc_d(scaled * double(sn))));
    } else {
        set_stick(stick, 0, 0);
    }
}

// Button b (0-16) of player p from the pad state.
void button_from_pad(InputAbstractButton& out, const uint8_t* pad, int b) {
    const uint8_t down = pad[4 + b];
    uint8_t analog = down ? 0xff : 0;
    if (unsigned(b) <= 1) analog = pad[b];  // the triggers
    uint16_t held;
    std::memcpy(&held, pad + 0x1a + 2 * b, 2);
    out.down_frames_before = out.down_frames;
    out.analog = float(analog) / 255.0f;
    out.held_time = held;
    out.down_frames = down;
    if (!down && (out.flags & 1)) out.flags &= 0xfe;
}

// The remap table (005288b0): {count, offset to the entries from &offset}; entries of 0x18 bytes starting
// 0x10 past that: +0 a mask byte, +8 an offset (from +8) to the binding record, +0x10 the
// button id (00528a00 maps it to an abstract button). No layout is mapped yet, so raw offsets.
const uint8_t* remap_entries(const int64_t* t) {
    const uint8_t* at = reinterpret_cast<const uint8_t*>(t + 1);
    return at + *reinterpret_cast<const int64_t*>(at) + 0x10;
}
}  // namespace

namespace input_abstraction {

void update_from_pad(int p) {
    InputAbstractionPlayer& pl = input_abstraction_player(p);
    pl.look_per_frame = 0;
    uint8_t& active = image_global<uint8_t>(kInputAbstractionActiveVa + p);
    if (!active) active = 1;

    const uint8_t* pad = pad_state(p);
    update_stick(p, pad, 0);
    update_stick(p, pad, 1);

    pad = pad_state(p);
    std::memcpy(pl.touch[0].position, pad + 0x50, 0x20);
    std::memcpy(&pl.touch[0].unknown_20, pad + 0x70, 2);
    pl.touch[0].consumed = pad[0x72];
    std::memcpy(pl.touch[1].position, pad + 0x80, 0x20);
    std::memcpy(&pl.touch[1].unknown_20, pad + 0xa0, 2);
    pl.touch[1].consumed = pad[0xa2];

    pad = pad_state(p);
    float m;
    std::memcpy(&m, pad + 0xb4, 4);
    pl.motion[1] = smooth(pl.motion[1], m, 0.6f);
    std::memcpy(&m, pad + 0xb0, 4);
    pl.motion[0] = smooth(pl.motion[0], m, 0.6f);
    std::memcpy(&m, pad + 0xb8, 4);
    pl.motion[2] = smooth(pl.motion[2], m, 0.6f);

    // Buttons 0-16: from the pad, except those a binding in the remap table takes.
    pad = pad_state(p);
    const int64_t* table = remap_table(p);
    const uint8_t mask = uint8_t(1u << (remap_bit(p) & 31));
    for (int b = 0; b < kInputPadButtons; ++b) {
        bool bound = false;
        if (table) {
            for (int64_t k = 0; k < table[0]; ++k) {
                const uint8_t* e = remap_entries(table) + k * 0x18;
                const uint32_t id = remap_button(e[0x10]);
                if ((e[0] & mask) && id == uint32_t(b)) {
                    bound = true;
                    break;
                }
            }
        }
        if (!bound) button_from_pad(pl.buttons[b], pad, b);
    }

    // Bindings: touch-pad regions and swipes; buttons 17-20 are released unless a binding names them.
    bool named[4] = {false, false, false, false};
    table = remap_table(p);
    if (table) {
        const uint8_t bind_mask = uint8_t(1u << (remap_bit(p) & 31));
        const int32_t* region_kind = image_global<int32_t*>(kInputTouchRegionKindVa);
        const int32_t* swipe_kind = image_global<int32_t*>(kInputSwipeKindVa);
        InputAbstractButton& pad16 = pl.buttons[16];
        for (int64_t k = 0; k < table[0]; ++k) {
            const uint8_t* e = remap_entries(table) + k * 0x18;
            if (!(e[0] & bind_mask)) continue;
            const uint32_t id = remap_button(e[0x10]);
            const int64_t rel = *reinterpret_cast<const int64_t*>(e + 8);
            const uint8_t* record = e + 8 + rel;
            InputAbstractButton& out = *reinterpret_cast<InputAbstractButton*>(
                reinterpret_cast<uint8_t*>(pl.buttons) + uint64_t(id) * sizeof(InputAbstractButton));  // B0005
            const int32_t region = *region_kind;
            bool fired = false;
            for (int j = 0; j < 2 && !fired; ++j) {
                InputTouchPoint& t = pl.touch[j];
                int32_t kind = -1;
                const uint8_t* rec = nullptr;
                if (rel != 0) kind = *reinterpret_cast<const int32_t*>(record - 4), rec = record;
                if (region == kind) {
                    // A touch-pad region, optionally only while the touch pad is pressed.
                    bool ok = true;
                    if (rec[0x20]) {
                        ok = false;
                        if (!(pad16.flags & 1) &&
                            (pad16.unknown_10 == kInputNoBinding || pad16.unknown_10 == pad16.unknown_0c))
                            ok = pad16.down_frames != 0;
                    }
                    float lo[2], hi[2];
                    std::memcpy(lo, rec, 8);
                    std::memcpy(hi, rec + 0x10, 8);
                    const float x = t.position[0], y = t.position[1];
                    const bool inside = x >= lo[0] && hi[0] >= x && lo[1] >= y && y >= hi[1];
                    if (!t.active) continue;
                    if (ok) ok = inside;
                    fired = ok;
                } else if (*swipe_kind == kind && t.active && !t.consumed) {
                    // A swipe: moved more than 0.4 in the record's direction.
                    const int8_t dir = int8_t(rec[0]);
                    bool ok = false;
                    if (dir == 1) ok = t.position_b[0] > t.position[0] + 0.4f;
                    else if (dir == 0) ok = t.position[0] + -0.4f > t.position_b[0];
                    if (ok) t.consumed = 1;
                    fired = ok;
                }
            }
            if (fired) {
                if (out.down_frames != 0xff) {
                    out.down_frames_before = out.down_frames;
                    const uint8_t d = uint8_t(out.down_frames + 1);
                    out.held_time = uint16_t(d * 0x21);
                    out.down_frames = d;
                    out.analog = 1.0f;
                    if (d == 0 && (out.flags & 1)) out.flags &= 0xfe;
                }
            } else {
                release_button(out);
            }
            if (id - 17 <= 3) named[id - 17] = true;
        }
    }
    for (int i = 0; i < 4; ++i)
        if (!named[i]) release_button(pl.buttons[17 + i]);

    // Axes from the sticks, placed by the stick layout, then the negation settings.
    float o[4];
    sticks_to_axes(p, pl.sticks[0], o);
    const InputPlayerSettings& st = input_player_settings(p);
    float* a = pl.axes;
    switch (st.stick_layout) {
    case 3: a[3] = negate(o[2]), a[5] = negate(o[1]), a[0] = o[3], a[1] = negate(o[0]); break;
    case 2: a[3] = negate(o[0]), a[5] = negate(o[3]), a[0] = o[1], a[1] = negate(o[2]); break;
    case 1: a[3] = negate(o[0]), a[5] = negate(o[1]), a[1] = negate(o[2]), a[0] = o[3]; break;
    default: a[1] = negate(o[0]), a[0] = o[1], a[3] = negate(o[2]), a[5] = negate(o[3]); break;
    }
    a[6] = a[4], a[7] = a[5];
    if (st.negate_look_vertical) a[4] = negate(a[4]), a[5] = negate(a[5]), a[6] = negate(a[6]), a[7] = negate(a[7]);
    if (st.negate_look_horizontal || negate_look_horizontal_default()) a[2] = negate(a[2]), a[3] = negate(a[3]);
    if (st.negate_axes_6_7) a[6] = negate(a[6]), a[7] = negate(a[7]);
}

bool pad_idle() {
    InputAbstractionPlayer& pl = input_abstraction_player(0);
    if (!all_zero(pl.sticks, 8)) return false;
    if (all_zero(pl.buttons, sizeof(pl.buttons))) return true;
    for (const InputAbstractButton& b : pl.buttons) {
        if (b.flags & 1) return false;
        if (b.unknown_10 == kInputNoBinding || b.unknown_10 == b.unknown_0c) {
            if (b.down_frames) return false;
            if (b.analog > 0.0f) return false;
        }
    }
    return true;
}

void update_from_keyboard_mouse() {
    InputAbstractionPlayer& pl = input_abstraction_player(0);
    float* a = pl.axes;
    const int32_t* mouse = mouse_state();
    pl.look_per_frame = 1;
    if (!mouse) {
        a[4] = 0.0f;
        a[2] = 0.0f;
    } else {
        a[2] = float(mouse[0]) * -0.0031415927f / 2.0943952f;  // turn speed 120 deg/s
        a[4] = float(mouse[1]) * -0.0031415927f / 1.0471976f;  // 60 deg/s
    }
    std::memset(pl.ramp_time, 0, sizeof(pl.ramp_time) + sizeof(pl.ramp_sign));
    const auto down = [](int32_t k) { return int32_t(key_down_frames(k)) > 0 ? 1 : 0; };
    // (each pair is read in the original's order: first the positive key, then the negative)
    const auto axis = [&](int32_t plus, int32_t minus) {
        const int pv = down(plus);
        const int mv = down(minus);
        return float(pv - mv);
    };
    if (!down(0x69) && !down(0x6a) && !down(0x6c)) {  // no shift, ctrl or alt: the arrows look
        a[3] = axis(0x4f, 0x50);
        a[5] = axis(0x4e, 0x4d);
    }
    a[6] = a[4], a[7] = a[5];
    a[0] = axis(0x20, 0x2e);
    a[1] = axis(0x2d, 0x2f);

    const auto key = [&](int slot, int32_t k) {
        InputAbstractButton& b = pl.buttons[slot];
        const uint32_t held = key_held_time(k);
        const uint32_t frames = key_down_frames(k);
        const uint32_t now = key_down_frames(k);
        b.held_time = uint16_t(held);
        b.down_frames = uint8_t(frames);
        b.analog = float(uint8_t(now ? 0xff : 0)) / 255.0f;
    };
    // The larger of a mouse button's value and a key's, as the original picks it (calling the winner again).
    const auto larger = [](uint32_t (*m)(int32_t), int32_t button, uint32_t (*k)(int32_t), int32_t code) {
        const int32_t mv = int32_t(m(button));
        const int32_t kv = int32_t(k(code));
        if (mv > kv) return m(button);
        return k(code);
    };
    // A mouse button and a key on one slot. B0004: for slots 0 and 1 the analog value compares the mouse
    // button's held time with the key's down frames.
    const auto mouse_key = [&](int slot, int32_t button, int32_t code, bool analog_from_held) {
        InputAbstractButton& b = pl.buttons[slot];
        const uint32_t held = larger(mouse_held_time, button, key_held_time, code);
        const uint32_t frames = larger(mouse_down_frames, button, key_down_frames, code);
        const uint32_t now = larger(analog_from_held ? mouse_held_time : mouse_down_frames, button, key_down_frames, code);
        b.held_time = uint16_t(held);
        b.down_frames = uint8_t(frames);
        b.analog = float(uint8_t(now ? 0xff : 0)) / 255.0f;
    };
    key(10, 0x48);
    key(15, 0x3d);
    key(14, 0x30);
    key(13, 0x22);
    key(4, 0x3b);
    key(5, 0x3c);
    key(11, 0x1f);
    key(12, 0x21);
    key(8, 0x3a);
    mouse_key(9, 1, 0x3e, false);
    mouse_key(0, 2, 0x55, true);
    mouse_key(1, 0, 0x51, true);
    key(6, 0x56);
    key(7, 0x53);
    key(2, 0x23);
    key(3, 0x31);
    key(16, 0x25);
    key(17, 0x33);
    key(18, 0x34);
    key(19, 0x3f);
    key(20, 0x40);
}

void clear_inactive(int p) {
    uint8_t& active = image_global<uint8_t>(kInputAbstractionActiveVa + p);
    if (active) {
        InputAbstractionPlayer& pl = input_abstraction_player(p);
        for (InputAbstractButton& b : pl.buttons) release_button(b);
        set_stick(pl.sticks[0], 0, 0);
        set_stick(pl.sticks[1], 0, 0);
        std::memset(pl.axes, 0, sizeof(pl.axes));
    }
    active = 0;
}

}  // namespace input_abstraction

// 00926910
D1_GAME_ABI void input_abstraction_update() {
    using namespace input_abstraction;
    if (should_reset_players()) {
        reset_player(0);
        reset_player(1);
        reset_player(2);
        reset_player(3);
    }
    take_input();
    for (int p = 0; p < kInputPlayers; ++p) {
        std::memcpy(input_abstraction_player(p).settings_copy, &input_player_settings(p), 0x90);
        bool connected = false;
        if (pad_state(p)) {
            update_from_pad(p);
            connected = true;
        }
        if (p == 0 && (!connected || pad_idle())) update_from_keyboard_mouse();
        else if (!connected) clear_inactive(p);
    }
    release_input();
}
D1_FAITHFUL(00926910, input_abstraction_update);

}  // namespace d1::engine
