// player_control_update_player (0091b500): one local player's look and move for this update. IN PROGRESS:
// sections are added as they are reconstructed (docs/native-input.md has the map); the function is not
// registered (D1_FAITHFUL) until it is complete and its replay test passes. The file path is a proposal
// (docs/source-tree.md); the names are made up (records/names.tsv).
#include <emmintrin.h>

#include <cmath>
#include <cstring>

#include "engine/input/input_abstraction.h"

namespace d1::omaha {

using engine::InputAbstractionPlayer;

namespace {
template <class F>
F* fn(uint64_t va) { return game_function<F>(va); }
float vec2_length(const float* v) { return fn<D1_GAME_ABI float(const float*)>(0x000aa520)(v); }
void vec2_set(float x, float y, float* out) { fn<D1_GAME_ABI void(float, float, float*)>(0x000aa760)(x, y, out); }
float atan2f_(float y, float x) { return fn<D1_GAME_ABI float(float, float)>(0x012aaf80)(y, x); }  // atan2f
float fsin(float a, int32_t q, int32_t s) { return fn<D1_GAME_ABI float(float, int32_t, int32_t)>(0x012aaa30)(a, q, s); }  // _FSin
void look_settings(void* out, uint32_t player) { fn<D1_GAME_ABI void(void*, uint32_t)>(0x00928520)(out, player); }
void sticks_to_axes(uint32_t player, int16_t* sticks, float* out) {
    fn<D1_GAME_ABI void(uint32_t, int16_t*, float*)>(0x00926320)(player, sticks, out);
}
float curve_map(float length, const void* curve) { return fn<D1_GAME_ABI float(float, const void*)>(0x00239650)(length, curve); }
bool negate_look_horizontal_default() { return fn<D1_GAME_ABI bool()>(0x000014d0)(); }

float neg(float f) {
    uint32_t u;
    std::memcpy(&u, &f, 4);
    u ^= 0x80000000u;
    std::memcpy(&f, &u, 4);
    return f;
}
// -1 below -1 (and NaN), 1 at or above 1.
float clamp1(float v) {
    if (v > -1.0f) return 1.0f > v ? v : 1.0f;
    return -1.0f;
}
float sign_or_one(float v) { return 0.0f > v ? -1.0f : 1.0f; }

// The look-curve record 00920990 fills: two record pointers and an index.
struct CurveQuery {
    const uint8_t* primary;    // +0x00
    const uint8_t* secondary;  // +0x08
    int32_t index;             // +0x10 (-1)
    const uint8_t* fallback;   // +0x18
};
static_assert(sizeof(CurveQuery) == 0x20);
bool look_curve(int32_t slot, uint32_t player, int32_t which, CurveQuery& q) {
    q = {nullptr, nullptr, -1, nullptr};
    return fn<D1_GAME_ABI bool(int32_t, uint32_t, int32_t, CurveQuery*)>(0x00920990)(slot, player, which, &q);
}

// Diagonal angle of each quadrant (bit 0: x < 0, bit 1: y < 0), 0166b6a0.
constexpr float kQuadrantDiagonal[4] = {0.78539819f, 2.3561945f, -0.78539819f, -2.3561945f};

// Section 1a: look layouts 2 and 3 snap each stick onto its nearer axis when its direction is within
// `zone` of the quadrant's diagonal... (see docs/native-input.md). Returns the stick, clamped to +-1.
void snap_stick(float& x, float& y, float angle, float diff, float zone, float len) {
    if (zone > diff) {
        const float a = std::fabs(angle);
        const float t = diff / -0.61086524f + 1.0f;  // (the same divisor for both sticks)
        if (0.78539819f > a || a > 2.3561945f) {
            x = len * sign_or_one(x);
            y = t * (len * sign_or_one(y));
        } else {
            y = len * sign_or_one(y);
            x = t * (len * sign_or_one(x));
        }
        x = clamp1(x);
        y = clamp1(y);
    } else if (std::fabs(x) > std::fabs(y)) {
        x = clamp1(len * (0.0f > x ? -1.0f : 1.0f));
        y = 0.0f;
    } else {
        y = clamp1(len * (0.0f > y ? -1.0f : 1.0f));
        x = 0.0f;
    }
}

// Section 1: stick look (look_per_frame is 0). o[4] receives the two sticks as floats, after the layout,
// snap and curves; the state's axes 0-7 are written from them.
void stick_look(int32_t slot, uint32_t player, InputAbstractionPlayer& st, float* o) {
    alignas(16) uint8_t settings[0xa8];
    look_settings(settings, player);
    sticks_to_axes(player, st.sticks[0], o);
    uint16_t layout;
    std::memcpy(&layout, settings + 0x98, 2);
    if ((layout & 0xfffd) == 1) {  // layouts 1 and 3: the sticks swap
        float t[2] = {o[0], o[1]};
        o[0] = o[2], o[1] = o[3], o[2] = t[0], o[3] = t[1];
        const float a = st.stick_angle[0];
        st.stick_angle[0] = st.stick_angle[1];
        st.stick_angle[1] = a;
    }
    if ((layout & 0xfffe) == 2) {  // layouts 2 and 3: snap
        const float a0 = st.stick_angle[0], a1 = st.stick_angle[1];
        const int q0 = (0.0f > o[0] ? 1 : 0) | (0.0f > o[1] ? 2 : 0);
        const int q1 = (0.0f > o[2] ? 1 : 0) | (0.0f > o[3] ? 2 : 0);
        const float d0 = std::fabs(a0 - kQuadrantDiagonal[q0]);
        const float d1 = std::fabs(a1 - kQuadrantDiagonal[q1]);
        const float len0 = vec2_length(o);
        const float len1 = vec2_length(o + 2);
        float x0 = o[0], y0 = o[1], x1 = o[2], y1 = o[3];
        snap_stick(x0, y0, a0, d0, 0.61086524f, len0);
        snap_stick(x1, y1, a1, d1, 0.17453292f, len1);
        // B0006: the two sticks' x components come out swapped.
        o[0] = x1, o[1] = y0, o[2] = x0, o[3] = y1;
        st.stick_angle[0] = atan2f_(y0, x1);
        st.stick_angle[1] = atan2f_(y1, x0);
    }
    for (int s = 0; s < 2; ++s) {
        float* v = o + 2 * s;
        const float angle = st.stick_angle[s];
        vec2_set(v[0], v[1], v);
        CurveQuery q;
        if (look_curve(slot, player, s, q)) {
            const uint8_t* base = nullptr;
            int64_t rel = 0;
            if (q.primary) base = q.primary + 0x38;
            else base = q.fallback + 0x130;
            std::memcpy(&rel, base, 8);
            if (rel != 0 && base + rel != nullptr) {
                float r = curve_map(std::sqrt(v[0] * v[0] + v[1] * v[1]), base + rel + 8);
                float m = 1.0f;
                if (!(r + 1.0f >= 0.0f)) r = -1.0f;
                if (!(r + -1.0f >= 0.0f)) m = r;
                v[0] = fsin(angle, 1, 0) * m;
                v[1] = fsin(angle, 0, 0) * m;
            }
        }
        const bool have = look_curve(slot, player, s, q);
        const uint8_t* rec = q.primary ? q.primary : q.fallback;
        if (have && *rec != 2) {
            vec2_set(v[0], v[1], v);
            continue;
        }
        // Linear curve: square to circle.
        const float x = v[0], y = v[1];
        float scale = 1.0f;
        const float ax = std::fabs(x), ay = std::fabs(y);
        if (ax > 0.0001f && ay > 0.0001f) {
            float p, r;
            if (ax > ay) p = ay / ax, r = 1.0f;
            else r = ax / ay, p = 1.0f;
            scale = std::sqrt(p * p + r * r);
        }
        v[0] = clamp1(x * scale);
        v[1] = clamp1(scale * y);
    }
    float* a = st.axes;
    a[1] = neg(o[0]);
    a[0] = o[1];
    a[3] = neg(o[2]);
    a[5] = neg(o[3]);
    a[6] = a[4], a[7] = a[5];
    if (settings[0x9b]) {
        const float a4 = a[4], a5 = a[5];
        a[4] = neg(a4), a[5] = o[3], a[6] = neg(a4), a[7] = neg(a5);
    }
    if (settings[0x9c] || negate_look_horizontal_default()) a[2] = neg(a[2]), a[3] = neg(a[3]);
    if (settings[0x9d]) a[6] = neg(a[6]), a[7] = neg(a[7]);
}

// The look state that crosses sections: the sticks as floats (section 1; B0007: in per-frame look mode
// section 1 doesn't run and the original reads o[2], o[3] from a local never written; here they are 0).
struct LookFrame {
    float o[4] = {0.0f, 0.0f, 0.0f, 0.0f};
    float kick[2] = {0.0f, 0.0f};   // rbp-0x178: from 00900ad0, plus the weapon sway
    float recoil[2] = {0.0f, 0.0f}; // rbp-0x298
    uint8_t kick_block[8];          // rbp-0x230 (00900ad0's third output, passed on to 0091da30)
    bool kicked = false;            // rbp-0x321
};

int32_t& control_unit(uint8_t* control) { return *reinterpret_cast<int32_t*>(control); }
int16_t& control_zoom(uint8_t* control) { return *reinterpret_cast<int16_t*>(control + 0x4e); }

// Section 2: the camera kick (00900ad0, P0003's hook) and, while zoomed with a weapon that sways
// (00743be0 bit 0), a sway term from the pad's smoothed motion, scaled by the zoom slowdown.
void kick_and_sway(float f2, int32_t slot, InputAbstractionPlayer& st, uint8_t* control, LookFrame& f) {
    f.kicked = fn<D1_GAME_ABI bool(float, int32_t, float*, float*, void*)>(0x00900ad0)(f2, slot, f.kick, f.recoil, f.kick_block);
    bool sway = false;
    if (control_unit(control) != -1 && control_zoom(control) != -1) {
        const uint64_t r = fn<D1_GAME_ABI uint64_t()>(0x00743be0)();
        if (r & 1) {
            float s = st.motion[0] * 1.7777778f;
            if (r & 0x100) s += st.motion[2];
            if (r & 0x10000) s = neg(s);
            float m0 = std::fabs(s) + -0.01f;
            if (!(m0 >= 0.0f)) m0 = 0.0f;
            float hi;
            const uint32_t hb = uint32_t(r >> 32);
            std::memcpy(&hi, &hb, 4);
            const float w = hi * 0.035f;
            const float y = st.motion[1];
            // the sign, keeping a zero as it is (and -1 for NaN)
            const auto sgn = [](float v) {
                if (!(v >= 0.0f)) return -1.0f;
                if (-0.0f >= v) return v;
                return 1.0f;
            };
            float m1 = std::fabs(y) + -0.01f;
            if (!(m1 >= 0.0f)) m1 = 0.0f;
            const float p0 = m0 * sgn(s);
            const float sy = sgn(y);
            const float k = fn<D1_GAME_ABI float(float, float, float, float, float)>(0x00091690)(0.5f, 1.0f, 1.0f, 0.5f, vec2_length(f.o + 2));
            float ya = 1.0f, pa = 1.0f;
            fn<D1_GAME_ABI void(int32_t, float*, float*)>(0x00bd3a50)(control_unit(control), &ya, &pa);
            const float t = m1 * sy;
            const float z = fn<D1_GAME_ABI float(int32_t, int32_t)>(0x00bd3740)(control_unit(control), control_zoom(control));
            f.kick[0] = k * ((w * p0) * (ya / z)) + f.kick[0];
            f.kick[1] = k * ((w * t) * (pa / z)) + f.kick[1];
            sway = true;
            if (p0 == 0.0f) sway = t != 0.0f || std::isnan(t);
        }
    }
    f.kicked = f.kicked || sway;
}

float& control_float(uint8_t* control, int off) { return *reinterpret_cast<float*>(control + off); }

// Section 3: the accumulated kick (control +0xd0, +0xd4) grows with this update's recoil while the weapon
// reports limits (00bc9960 into +0xd8, +0xdc), and otherwise recovers toward zero, pulling the view back by
// what it gives up. Returns whether it recovered this update.
bool recoil(float f2, uint8_t* control, LookFrame& f) {
    const int32_t unit = control_unit(control);
    const int32_t weapon = unit != -1 ? fn<D1_GAME_ABI int32_t(int32_t)>(0x00bd3540)(unit) : -1;
    const float rx = f.recoil[0], ry = f.recoil[1];
    float& d0 = control_float(control, 0xd0);
    float& d4 = control_float(control, 0xd4);
    const bool moving = ry != 0.0f || std::isnan(ry) || rx != 0.0f || std::isnan(rx) ||
                        fn<D1_GAME_ABI bool(int32_t)>(0x00bc9890)(weapon);
    if (moving) {
        if (weapon == -1) {
            control_float(control, 0xd8) = 0.0f, control_float(control, 0xdc) = 0.0f;
            d0 = 0.0f, d4 = 0.0f;
        } else {
            fn<D1_GAME_ABI void(int32_t, float*, float*)>(0x00bc9960)(weapon, &control_float(control, 0xd8), &control_float(control, 0xdc));
            if (control_float(control, 0xd8) > 0.0f && control_float(control, 0xdc) > 0.0f) {
                d0 = ry + d0;
                d4 = rx * 0.5f + d4;
            } else {
                d0 = 0.0f, d4 = 0.0f;
            }
        }
        return false;
    }
    const float len = std::sqrt(d0 * d0 + d4 * d4);
    const float rate_in = unit != -1 ? fn<D1_GAME_ABI float(int32_t)>(0x00bd36a0)(unit) : 0.0f;
    const float rate = fn<D1_GAME_ABI float(float, float, float)>(0x000915e0)(control_float(control, 0xd8), control_float(control, 0xdc), rate_in);
    if (!(len > 0.0001f) || !(rate > 0.0f)) {
        d0 = 0.0f, d4 = 0.0f;
        return false;
    }
    float left;
    if (len > 0.04363323f) left = fn<D1_GAME_ABI float(float, float, float)>(0x000915f0)(len, 0.0f, rate * f2);
    else left = fn<D1_GAME_ABI float(float, float, float, float)>(0x00091710)(len, 0.0f, rate / 0.04363323f, f2);
    const float r = left / len;
    const float give = 1.0f - r;
    f.kick[1] = f.kick[1] - d0 * give;
    f.kick[0] = f.kick[0] - give * d4;
    d0 = r * d0;
    d4 = r * d4;
    return true;
}

// The sign, keeping a zero (with its sign) and giving -1 for NaN.
float sign_zero(float v) {
    if (!(v >= 0.0f)) return -1.0f;
    if (-0.0f >= v) return v;
    return 1.0f;
}
// The ramp factor: from `start` toward 1 over `time_constant` (or `start` with no time constant).
float ramp_factor(float start, float held, float time_constant) {
    if (time_constant > 0.0001f) {
        float k = held / time_constant;
        k = k > 0.0f ? k : 0.0f;  // (maxss: NaN gives 0)
        k = 1.0f < k ? 1.0f : k;  // (minss)
        return (start + -1.0f) * k + 1.0f;
    }
    return start;
}
// One axis of the ramp: reset on reversal or inside the threshold, otherwise ramp and remember the direction.
void ramp_axis(float value, float threshold, float start, float time_constant, float dt, float& time, float& sign,
               float& factor) {
    if (sign == neg(sign_zero(value)) || !(std::fabs(value) >= threshold)) {
        time = 0.0f;
        sign = 0.0f;
        return;
    }
    factor = ramp_factor(start, time, time_constant);
    time = time + dt;
    sign = sign_zero(value);
}

// Section 4b: the look acceleration ramp (stick look only). Returns the right stick's two factors, which
// scale this update's look rates.
void look_ramp(float dt, int32_t slot, uint32_t player, const LookFrame& f, float factors[2]) {
    InputAbstractionPlayer* st = fn<D1_GAME_ABI InputAbstractionPlayer*(uint32_t)>(0x00928560)(player);
    if (!st) {  // B0008: the original then scales by whatever 00928560 left in xmm0/xmm1
        factors[0] = factors[1] = 1.0f;
        return;
    }
    float scale[2][2] = {{1.0f, 1.0f}, {1.0f, 1.0f}};
    for (int s = 0; s < 2; ++s) {
        scale[s][0] = 1.0f, scale[s][1] = 1.0f;
        CurveQuery q;
        if (!look_curve(slot, player, s, q)) continue;
        float start[2];
        {
            const uint64_t v = fn<D1_GAME_ABI uint64_t(CurveQuery*)>(0x0091acb0)(&q);  // (two floats in xmm0)
            std::memcpy(start, &v, 8);
        }
        const uint8_t kind = *(q.primary ? q.primary : q.fallback);
        if (!((start[0] > 0.0f || start[1] > 0.0f) && kind)) {
            st->ramp_time[s][0] = st->ramp_time[s][1] = 0.0f;
            st->ramp_sign[s][0] = st->ramp_sign[s][1] = 0.0f;
            continue;
        }
        float tc[2];
        {
            const uint64_t v = fn<D1_GAME_ABI uint64_t(CurveQuery*)>(0x0091abd0)(&q);
            std::memcpy(tc, &v, 8);
        }
        const float* tp = q.secondary ? reinterpret_cast<const float*>(q.secondary)
                                      : reinterpret_cast<const float*>((q.primary ? q.primary : q.fallback) + 4);
        const float threshold = *tp;
        const float x = f.o[2 * s], y = f.o[2 * s + 1];
        const double vec[2] = {double(x), double(y)};
        const double ax = std::fabs(double(x)), ay = std::fabs(double(y));
        float& t0 = st->ramp_time[s][0];
        float& t1 = st->ramp_time[s][1];
        float& s0 = st->ramp_sign[s][0];
        float& s1 = st->ramp_sign[s][1];
        if (kind == 2) {  // each axis on its own
            ramp_axis(x, threshold, start[0], tc[0], dt, t0, s0, scale[s][0]);
            ramp_axis(y, threshold, start[1], tc[1], dt, t1, s1, scale[s][1]);
            continue;
        }
        // The stick's length drives whichever axis is larger.
        const double len = fn<D1_GAME_ABI double(const double*)>(0x000ab190)(vec);
        if (ay > ax) {
            t0 = 0.0f, s0 = 0.0f;
        } else {
            ramp_axis(float(len), threshold, start[0], tc[0], dt, t0, s0, scale[s][0]);
        }
        const double len2 = fn<D1_GAME_ABI double(const double*)>(0x000ab190)(vec);
        if (ay > ax) ramp_axis(float(len2), threshold, start[1], tc[1], dt, t1, s1, scale[s][1]);
        else t1 = 0.0f, s1 = 0.0f;
    }
    factors[0] = scale[1][0];
    factors[1] = scale[1][1];
}
}  // namespace

}  // namespace d1::omaha
