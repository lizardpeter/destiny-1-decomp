// player_control_update_player (0091b500): one local player's look and move for this update
// (docs/native-input.md has the map of its sections). Verified by tests/replay/verify_player_control_player.py.
// The sections are shared with the enhanced override (include/omaha/player_control/player_control_player.h).
// The file path is a proposal (docs/source-tree.md); the names are made up (records/names.tsv).
#include <emmintrin.h>
#include <xmmintrin.h>

#include <cmath>
#include <cstring>

#include "omaha/player_control/player_control_player.h"

namespace d1::omaha {

namespace player_control {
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

// Two floats returned together (SysV: in xmm0's low lanes).
struct Float2 {
    float v[2];
};
static_assert(sizeof(Float2) == 8);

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
        const Float2 sv = fn<D1_GAME_ABI Float2(CurveQuery*)>(0x0091acb0)(&q);  // (two floats in xmm0)
        const float start[2] = {sv.v[0], sv.v[1]};
        const uint8_t kind = *(q.primary ? q.primary : q.fallback);
        if (!((start[0] > 0.0001f || start[1] > 0.0001f) && kind)) {
            st->ramp_time[s][0] = st->ramp_time[s][1] = 0.0f;
            st->ramp_sign[s][0] = st->ramp_sign[s][1] = 0.0f;
            continue;
        }
        const Float2 tv = fn<D1_GAME_ABI Float2(CurveQuery*)>(0x0091abd0)(&q);
        const float tc[2] = {tv.v[0], tv.v[1]};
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

float maxss(float a, float b) { return a > b ? a : b; }  // (NaN gives b, as the instruction does)
float minss(float a, float b) { return a < b ? a : b; }

// Section 5a: with stick look, a curve record (00920990 kind 1) limits both rates to +-its limit.
void limit_rates(int32_t slot, uint32_t player, float rate[2]) {
    CurveQuery q;
    if (!look_curve(slot, player, 1, q)) return;
    const float* p;
    if (q.secondary) p = reinterpret_cast<const float*>(q.secondary + 0x30);
    else if (q.primary) p = reinterpret_cast<const float*>(q.primary + 0x30);
    else p = reinterpret_cast<const float*>(q.fallback + 0x128);
    const float limit = *p;
    rate[0] = minss(maxss(rate[0], neg(limit)), limit);
    rate[1] = minss(maxss(rate[1], neg(limit)), limit);
}

// Section 6a: the camera kick goes to the camera (00920b90) unless a menu, vehicle or emote check says
// otherwise; only when this update kicked (exactly 1).
void apply_kick(float dt, int32_t slot, uint32_t player, LookFrame& f) {
    if (fn<D1_GAME_ABI bool(int32_t)>(0x008e3ae0)(slot)) return;
    const bool a = fn<D1_GAME_ABI bool(int32_t)>(0x008e3b10)(slot);
    void* e = fn<D1_GAME_ABI void*()>(0x00958d30)();
    const bool b = fn<D1_GAME_ABI bool(void*, uint32_t)>(0x00959fc0)(e, player);
    const bool c = fn<D1_GAME_ABI bool()>(0x009299b0)();
    const bool d = fn<D1_GAME_ABI bool()>(0x003f6ff0)();
    if (a || b || c || d) return;
    if (!f.kicked) return;
    fn<D1_GAME_ABI void(float, float, float, int32_t)>(0x00920b90)(neg(f.kick[0]), f.kick[1], dt, slot);
}

// Section 5b: zoomed, the rates slow by the weapon's zoom slowdown (what P0004 copies for the mouse).
void zoom_rates(uint8_t* pc, float rate[2]) {
    const int32_t unit = *reinterpret_cast<int32_t*>(pc);
    const int16_t zoom = *reinterpret_cast<int16_t*>(pc + 0x4e);
    if (unit == -1 || zoom == -1) return;
    const float mag = fn<D1_GAME_ABI float(int32_t, int32_t)>(0x00bd3740)(unit, zoom);
    float y, p;
    fn<D1_GAME_ABI void(int32_t, float*, float*)>(0x00bd3a50)(unit, &y, &p);
    const float py = p / mag;
    rate[0] = y / mag * rate[0];
    rate[1] = py * rate[1];
}

// ---- Section 6b: the movement basis rotated by a moving platform (three quaternion rotations, then a
// normalisation through rsqrtps and one Newton step), instruction for instruction as the original does it,
// so the result is bit-identical on the same CPU. Constants are read where the game keeps them.
__m128 g128(uint64_t va) { return _mm_loadu_ps(&image_global<float>(va)); }
#define SH(v, imm) _mm_castsi128_ps(_mm_shuffle_epi32(_mm_castps_si128(v), imm))
__m128 platform_basis(__m128 basis, __m128 platform_q, const float* own_q) {
    const __m128 Q = _mm_loadu_ps(own_q);
    const __m128 m = g128(0x01ac62b0);
    const __m128 c = g128(0x01ac63c0);
    const __m128 xyz = g128(0x0166b5c0);
    const __m128 half = g128(0x0166b5d0);
    // the platform's own quaternion with the masked lanes negated (its conjugate)
    const __m128 qc = _mm_or_ps(_mm_andnot_ps(m, Q), _mm_and_ps(m, _mm_sub_ps(_mm_setzero_ps(), Q)));
    // (the first rotation: B by qc, with the operands in the original's order)
    const __m128 p1 = _mm_mul_ps(basis, qc);
    const __m128 dot1 = _mm_add_ps(SH(p1, 0xaa), _mm_add_ps(SH(p1, 0x00), SH(p1, 0x55)));
    const __m128 cross1 = _mm_sub_ps(_mm_mul_ps(SH(basis, 0xd2), SH(qc, 0xc9)), _mm_mul_ps(SH(basis, 0xc9), SH(qc, 0xd2)));
    const __m128 w1 = SH(qc, 0xff);
    __m128 v1 = _mm_add_ps(_mm_mul_ps(w1, cross1),
                           _mm_add_ps(_mm_mul_ps(basis, _mm_sub_ps(_mm_mul_ps(w1, w1), c)), _mm_mul_ps(qc, dot1)));
    v1 = _mm_and_ps(_mm_add_ps(v1, v1), xyz);
    // the second: by the unit's platform quaternion
    const __m128 P = platform_q;
    const __m128 pw = SH(P, 0xff);
    const __m128 p2 = _mm_mul_ps(P, v1);
    const __m128 dot2 = _mm_add_ps(SH(p2, 0xaa), _mm_add_ps(SH(p2, 0x00), SH(p2, 0x55)));
    const __m128 cross2 = _mm_sub_ps(_mm_mul_ps(SH(P, 0xc9), SH(v1, 0xd2)), _mm_mul_ps(SH(P, 0xd2), SH(v1, 0xc9)));
    __m128 v2 = _mm_add_ps(_mm_mul_ps(pw, cross2),
                           _mm_add_ps(_mm_mul_ps(_mm_sub_ps(_mm_mul_ps(pw, pw), c), v1), _mm_mul_ps(P, dot2)));
    v2 = _mm_and_ps(_mm_add_ps(v2, v2), xyz);
    // the third: back by the platform's own quaternion
    const __m128 qw = SH(Q, 0xff);
    const __m128 p3 = _mm_mul_ps(Q, v2);
    const __m128 dot3 = _mm_add_ps(SH(p3, 0xaa), _mm_add_ps(SH(p3, 0x00), SH(p3, 0x55)));
    const __m128 cross3 = _mm_sub_ps(_mm_mul_ps(SH(Q, 0xc9), SH(v2, 0xd2)), _mm_mul_ps(SH(Q, 0xd2), SH(v2, 0xc9)));
    __m128 v3 = _mm_add_ps(_mm_mul_ps(qw, cross3),
                           _mm_add_ps(_mm_mul_ps(_mm_sub_ps(_mm_mul_ps(qw, qw), c), v2), _mm_mul_ps(Q, dot3)));
    v3 = _mm_and_ps(_mm_add_ps(v3, v3), xyz);
    // normalise: rsqrt with one Newton step (the step's NaNs fall back to the estimate); a zero length gives 0
    const __m128 sq = _mm_mul_ps(v3, v3);
    const __m128 len2 = _mm_add_ps(SH(sq, 0xaa), _mm_add_ps(SH(sq, 0x00), SH(sq, 0x55)));
    const __m128 h = _mm_mul_ps(len2, half);
    const __m128 r = _mm_rsqrt_ps(len2);
    __m128 n = _mm_add_ps(r, _mm_mul_ps(r, _mm_sub_ps(half, _mm_mul_ps(_mm_mul_ps(r, r), h))));
    const __m128 ok = _mm_cmpeq_ps(n, n);
    n = _mm_or_ps(_mm_andnot_ps(ok, r), _mm_and_ps(ok, n));
    __m128 out = _mm_mul_ps(v3, n);
    return _mm_andnot_ps(_mm_cmpeq_ps(n, g128(0x0166b5e0)), out);
}
#undef SH

// Section 7: aim friction. While it applies (pc +0x140) and anything moves, the look rates blend toward the
// friction rates the move build reported (f[2], f[3]), clamped by the tuning block's limits.
void aim_friction(float dt, float f2, const uint8_t* tuning, float move[4], float rate[2], const float* action) {
    if (!(dt > 0.0f)) return;
    if (!(std::fabs(rate[0]) > 0.0001f) && !(std::fabs(rate[1]) > 0.0001f) && !(std::fabs(action[0]) > 0.0001f) &&
        !(std::fabs(action[1]) > 0.0001f))
        return;
    float c0, c1, l0, l1;
    std::memcpy(&c0, tuning + 0x1c0, 4);
    std::memcpy(&c1, tuning + 0x1c4, 4);
    if (!(c1 >= 0.0f)) c1 = 0.0f;
    if (!(c0 >= 0.0f)) c0 = 0.0f;
    const float r = f2 / dt;
    const float a = c0 + -1.0f >= 0.0f ? 1.0f : c0;
    std::memcpy(&l0, tuning + 0x1cc, 4);
    float m0 = r * move[0];
    if (!(l0 + m0 >= 0.0f)) m0 = neg(l0);
    const float b = c1 + -1.0f >= 0.0f ? 1.0f : c1;
    const float af = a * move[2];
    const float bf = b * move[3];
    std::memcpy(&l1, tuning + 0x1d0, 4);
    const float m0c = m0 - l0 >= 0.0f ? l0 : m0;
    const float keep = 1.0f - af;
    float m1 = r * move[1];
    move[0] = m0c;
    if (!(l1 + m1 >= 0.0f)) m1 = neg(l1);
    const float k1 = rate[1] * keep;
    const float k0 = rate[0] * keep;
    const float m1c = m1 - l1 >= 0.0f ? l1 : m1;
    move[1] = m1c;
    rate[0] = k0 + bf * m0c;
    rate[1] = k1 + bf * m1c;
}

// ---- Datum tables (raw offsets: these structures have no mapped layout yet)
// Object definitions per object (index & 0x1fff): base at 02692228, stride at 02692230.
const uint8_t* object_def(int32_t unit) {
    const uint32_t i = fn<D1_GAME_ABI uint32_t(int32_t)>(0x006ed8f0)(unit) & 0x1fff;
    return image_global<const uint8_t*>(0x02692228) + uint64_t(i * image_global<uint32_t>(0x02692230));
}
// Objects (index & 0x1fff): base at 026897f8, stride at 02689800, the header mask at 02689818.
const uint8_t* object_datum(uint32_t handle) {
    const uint64_t off = uint64_t((handle & 0x1fff) * image_global<uint32_t>(0x02689800));
    const uint8_t* base = image_global<const uint8_t*>(0x026897f8);
    const uint64_t header = *reinterpret_cast<const uint64_t*>(base + off + 8);
    return base + off - (uint64_t(int64_t(image_global<int32_t>(0x02689818))) & header);
}
int32_t def_i32(const uint8_t* def, int off) { int32_t v; std::memcpy(&v, def + off, 4); return v; }
int32_t object_of(int32_t handle) { return fn<D1_GAME_ABI int32_t(int32_t)>(0x006ed9f0)(handle); }

// Section 9: standing on a platform that turns the unit, the platform's turn since the last update is added
// to this update's yaw and pitch; pc +0x118 keeps the platform's transform (0x34 bytes), +0x154 its id.
void platform_turn(uint8_t* pc, float* action) {
    const int32_t unit = *reinterpret_cast<int32_t*>(pc);
    if (unit == -1) return;
    if (!fn<D1_GAME_ABI bool(int32_t)>(0x00bcf9e0)(unit)) return;
    struct alignas(16) {
        uint8_t look[8];   // rbp-0xb0 (000ab3c0's output)
        uint8_t rec[0x34]; // rbp-0xa8: the platform's transform
    } buf;
    fn<D1_GAME_ABI void(float, float, void*)>(0x000ab3c0)(action[6], action[5], buf.look);
    int32_t& last = *reinterpret_cast<int32_t*>(pc + 0x134);
    const auto reset = [&] { last = -1; };
    if (def_i32(object_def(unit), 0x44) == -1) return reset();
    {
        const int32_t obj = object_of(def_i32(object_def(unit), 0x44));
        const uint8_t type = object_datum(uint32_t(obj))[0x42];
        if (!((3u >> (type & 31)) & 1)) return reset();
    }
    {
        const uint32_t h = uint32_t(def_i32(object_datum(uint32_t(unit)), 0x68));
        const uint32_t h2 = uint32_t(def_i32(object_datum(h), 0x7a0));
        if (h2 == 0xffffffffu) return reset();
        const uint8_t* d = fn<D1_GAME_ABI const uint8_t*(const uint8_t*)>(0x00102980)(object_datum(h2));
        if (!(d[0xba] & 8)) return reset();
    }
    if (def_i32(object_def(unit), 0x40) == -1) return reset();
    const int32_t obj2 = object_of(def_i32(object_def(unit), 0x44));
    int16_t seat;
    std::memcpy(&seat, object_def(unit) + 0x40, 2);
    std::memcpy(buf.rec, fn<D1_GAME_ABI const uint8_t*(int32_t, int32_t)>(0x00bcead0)(obj2, seat), 0x34);
    const int32_t obj3 = object_of(def_i32(object_def(unit), 0x44));
    if (obj3 == -1) return reset();
    uint8_t* kept = pc + 0xf8;
    if (obj3 == last) {
        // The unit's forward axis (the x axis rotated by its definition's quaternion).
        const __m128 q = _mm_loadu_ps(reinterpret_cast<const float*>(object_def(*reinterpret_cast<int32_t*>(pc)) + 0xb0));
        const __m128 v = _mm_and_ps(q, g128(0x0166b5c0));
        const __m128 w = _mm_castsi128_ps(_mm_shuffle_epi32(_mm_castps_si128(q), 0xff));
        const __m128 vx = _mm_mul_ps(v, _mm_castsi128_ps(_mm_shuffle_epi32(_mm_castps_si128(v), 0x00)));
        const __m128 w2 = _mm_sub_ps(_mm_mul_ps(w, w), g128(0x01ac63c0));
        const __m128 a = _mm_add_ps(vx, _mm_move_ss(_mm_setzero_ps(), w2));
        // (lanes: v.w (0, masked), v.z, -v.y, v.w): pshufd 0x0b, insertps of -y into lane 2, blendps lane 3
        alignas(16) float vl[4];
        _mm_store_ps(vl, v);
        const float ny = 0.0f - vl[1];
        const __m128 c = _mm_setr_ps(vl[3], vl[2], ny, vl[3]);
        __m128 fwd = _mm_add_ps(a, _mm_mul_ps(w, c));
        fwd = _mm_add_ps(fwd, fwd);
        alignas(16) float vec[4];
        _mm_store_ps(vec, fwd);
        // 00090760 returns a vector in xmm0 (x, y) and xmm1 (z): a 12-byte struct of floats, as declared here
        struct V3 { float x, y, z; };
        const V3 r = fn<D1_GAME_ABI V3(const float*)>(0x00090760)(vec);
        alignas(16) float c0[4] = {r.x, r.y, r.z, 0.0f};
        alignas(16) uint8_t m138[0x38], m148[0x10];
        float o150[2], o158[2];
        fn<D1_GAME_ABI void(const void*, float*)>(0x000a7520)(kept, vec);
        fn<D1_GAME_ABI void(const void*, const float*, void*)>(0x000a7d00)(buf.rec, vec, m138);
        fn<D1_GAME_ABI void(const void*, const float*, void*)>(0x000a8030)(m138, c0, m148);
        fn<D1_GAME_ABI void(float*, const void*)>(0x00090bc0)(o150, m148);
        fn<D1_GAME_ABI void(float*, const void*)>(0x00090bc0)(o158, c0);
        const auto fmodf_ = fn<D1_GAME_ABI float(float, float)>(0x012ab990);  // fmodf
        const float tau = 6.2831855f;
        const float a0 = fmodf_(tau + o158[0], tau);
        const float b0 = fmodf_(tau + o150[0], tau);
        const float d1 = b0 - a0;
        const float d2 = o150[0] - o158[0];
        const float delta = std::fabs(d1) > std::fabs(d2) ? d2 : d1;
        action[5] = delta + action[5];
        action[6] = (o150[1] - o158[1]) + action[6];
    }
    std::memcpy(kept, buf.rec, 0x34);
    last = obj3;
}

// Section 10: the pitch delta and the accumulated kick. Same direction (and action[11] too): the kick is
// cleared; otherwise the delta adds to it and the second component is clamped to +-its size.
void recoil_bookkeeping(uint8_t* control, const float* action) {
    const float p = action[6];
    float& d0 = control_float(control, 0xd0);
    float& d4 = control_float(control, 0xd4);
    if (!(std::fabs(p) > 0.0001f) || !(std::fabs(d0) > 0.0001f)) return;
    if (sign_zero(p) == sign_zero(d0) && sign_zero(action[11]) == sign_zero(d0)) {
        d0 = 0.0f, d4 = 0.0f;
        return;
    }
    d0 = p + d0;
    const float a = std::fabs(d0);
    float v = d4;
    if (!(v + a >= 0.0f)) v = neg(a);
    d4 = v - a >= 0.0f ? a : v;
}
}  // namespace player_control

using namespace player_control;

// 0091b500: one local player's look and move for this update (dt, the frame's f2, the control slot, the
// player, its input abstraction state, its control record, the unit action being built).
D1_GAME_ABI void player_control_update_player(float dt, float f2, int32_t slot, uint32_t player,
                                              InputAbstractionPlayer* state, uint8_t* control, float* action) {
    const int32_t id0 = fn<D1_GAME_ABI int32_t(int32_t)>(0x009230f0)(slot);
    LookFrame f;
    if (!state->look_per_frame) stick_look(slot, player, *state, f.o);
    kick_and_sway(f2, slot, *state, control, f);
    f.kicked = recoil(f2, control, f) || f.kicked;
    const int32_t unit = control_unit(control);
    const int32_t weapon = unit != -1 ? fn<D1_GAME_ABI int32_t(int32_t)>(0x00bd3540)(unit) : -1;
    alignas(16) float platform_q[4];
    const bool on_platform = fn<D1_GAME_ABI bool(int32_t, float*)>(0x00bc99e0)(weapon, platform_q);
    float speeds[2];
    fn<D1_GAME_ABI void(uint32_t, float*)>(0x00928590)(player, speeds);
    fn<D1_GAME_ABI void(int32_t, uint8_t, void*, float*, InputAbstractionPlayer*, uint8_t*, float*)>(0x0091da30)(
        id0, uint8_t(f.kicked), f.kick_block, speeds, state, control, action);
    const uint8_t* tuning = fn<D1_GAME_ABI const uint8_t*()>(0x00526f80)();
    uint8_t* globals = image_global<uint8_t*>(0x0273eb28);
    const int32_t id = fn<D1_GAME_ABI int32_t(int32_t)>(0x009230f0)(slot);
    if (player <= 3) {
        uint8_t* pc = globals + 0x20 + int64_t(slot) * 0x1a0;
        InputAbstractionPlayer* look = fn<D1_GAME_ABI InputAbstractionPlayer*(uint32_t)>(0x00928560)(player);
        const bool locked = (image_global<uint8_t*>(0x0273eb28)[0xc] & 1) || fn<D1_GAME_ABI bool()>(0x00591b30)();
        if (locked) {
            action[5] = 0.0f, action[6] = 0.0f;
            action[11] = 0.0f;
        } else {
            float rate[2];
            fn<D1_GAME_ABI void(float, InputAbstractionPlayer*, float*, int32_t, float*)>(0x00928670)(dt, look, speeds, 0, rate);
            if (!look->look_per_frame) {
                float k[2];
                look_ramp(dt, slot, player, f, k);
                rate[0] = k[0] * rate[0];
                rate[1] = k[1] * rate[1];
                limit_rates(slot, player, rate);
            }
            apply_kick(dt, slot, player, f);
            zoom_rates(pc, rate);
            alignas(16) uint8_t basis_out[16];
            fn<D1_GAME_ABI void(float, float, int32_t, void*)>(0x00914460)(control_float(pc, 0x1c), control_float(pc, 0x18), id, basis_out);
            __m128 basis = fn<D1_GAME_ABI __m128(const void*)>(0x00090ae0)(basis_out);
            if (on_platform && *reinterpret_cast<int32_t*>(pc) != -1) {
                alignas(16) float own_q[8];  // (008e7990 gives the rotation and the place)
                fn<D1_GAME_ABI void(float*, int32_t, int32_t)>(0x008e7990)(own_q, *reinterpret_cast<int32_t*>(pc), 0);
                basis = platform_basis(basis, _mm_load_ps(platform_q), own_q);
            }
            alignas(16) float basis_v[4];
            _mm_store_ps(basis_v, basis);
            alignas(16) float move[4];
            fn<D1_GAME_ABI void(int32_t, uint8_t*, int32_t, float*, float*, float*, float*)>(0x00901580)(
                slot, pc + 0x10, 1, basis_v, move, action + 0xc, action + 0x1c);
            bool friction;
            if (fn<D1_GAME_ABI bool(int32_t)>(0x006167a0)(*reinterpret_cast<int32_t*>(pc))) {
                move[2] = 0.0f, move[3] = 0.0f;
                friction = false;
            } else {
                friction = move[2] > 0.0f || move[3] > 0.0f;
            }
            pc[0x140] = friction;
            if (friction) aim_friction(dt, f2, tuning, move, rate, action);
            action[5] = rate[0] * dt;
            action[6] = rate[1] * dt;
            action[11] = look->axes[5];
        }
        platform_turn(pc, action);
    }
    recoil_bookkeeping(control, action);
    state->axes[0] = action[0];
    state->axes[1] = action[1];
}

D1_FAITHFUL(0091b500, player_control_update_player);

}  // namespace d1::omaha
