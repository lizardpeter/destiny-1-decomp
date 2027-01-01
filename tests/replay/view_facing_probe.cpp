// The probe for verify_view_facing.py: view_facing (00920240) against the original, and its enhanced override
// (P0083: the late mouse look). 009236b0 and 00914460 are recorders; the facing snapshot is the probe's.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>

#include "../../enhanced/evil/shared/engine/source/omaha/player_control/late_look.h"
#include "omaha/player_control/view_facing.h"
#include "pc_frontend.h"

namespace d1::omaha {
D1_GAME_ABI void view_facing_enhanced(int32_t slot, float* direction);
}
using namespace d1::omaha;

namespace {
uint64_t g_seed;
uint64_t next() { return g_seed = g_seed * 6364136223846793005ull + 1442695040888963407ull, g_seed >> 11; }
uint64_t below(uint64_t n) { return next() % n; }
float real(float lo, float hi) { return lo + (hi - lo) * float(below(1u << 20)) / float(1u << 20); }
struct { float x, y; } g_look;
struct Call { int32_t slot, player; float pitch, yaw; const float* out; uint32_t n; } g_call;
D1_GAME_ABI int32_t r9236b0(int32_t s) { g_call.slot = s; return s * 3 + 5; }
D1_GAME_ABI void r914460(float pitch, float yaw, int32_t p, float* out) {
    g_call.pitch = pitch, g_call.yaw = yaw, g_call.player = p, g_call.out = out, ++g_call.n;
    out[0] = g_look.x, out[1] = g_look.y, out[2] = 0;
}
bool same(const Call& a, const Call& b) {
    return a.slot == b.slot && a.player == b.player && a.out == b.out && a.n == b.n &&
           std::memcmp(&a.pitch, &b.pitch, 4) == 0 && std::memcmp(&a.yaw, &b.yaw, 4) == 0;
}
alignas(16) uint8_t g_globals[0x600];
bool g_pending;
float g_late[2];
bool g_asked;
int32_t g_totals[2];
d1::render::LateLatch g_mode;
std::string g_report;
}  // namespace
namespace d1::render {
int64_t input_now() { return 1; }
bool pending_mouse_look(float& yaw, float& pitch) {
    g_asked = true;
    if (!g_pending) return false;
    yaw = g_late[0], pitch = g_late[1];
    return true;
}
void mouse_totals(int32_t& x, int32_t& y) { x = g_totals[0], y = g_totals[1]; }
void mouse_turn(float& yaw, float& pitch) { yaw = -0.0005f, pitch = 0.00025f; }
LateLatch late_latch() { return g_mode; }
float latch_wait() { return 0.02f; }
}  // namespace d1::render

extern "C" {
uint64_t probe_fn(int i) { return i == 0 ? uint64_t(&r9236b0) : uint64_t(&r914460); }
const char* probe_report() { return g_report.c_str(); }
uint64_t probe_run(uint64_t original, uint64_t seed, uint64_t cases, uint64_t* checked) {
    auto* orig = reinterpret_cast<D1_GAME_ABI void (*)(int32_t, float*)>(original);
    d1::image_global<const uint8_t*>(0x0273eb28) = g_globals;
    g_seed = seed;
    for (uint64_t c = 0; c < cases; ++c) {
        const int32_t slot = int32_t(below(3));
        float out[4];
        float f[2] = {real(0, 6.2831853f), real(-1.5f, 1.5f)};
        if (below(20) == 0) f[below(2)] = std::nanf("");
        for (int s = 0; s < 3; ++s) {
            const float other[2] = {real(0, 6), real(-1, 1)};
            std::memcpy(g_globals + 0x1d8 + s * 0xc0, s == slot ? f : other, 8);
        }
        const auto run = [&](auto fn) { g_call = {}, fn(slot, out); return g_call; };
        const Call o = run(orig);
        const char* wrong = nullptr;
        if (!same(o, run(view_facing))) wrong = "faithful differs";
        // enhanced: what the look left, and what the mouse has since
        late_look::Look l;
        l.live = below(4) != 0, l.slot = below(6) ? slot : slot + 1;
        l.scale[0] = below(2) ? 1.0f : real(0.1f, 1.0f), l.scale[1] = below(2) ? 1.0f : real(0.1f, 1.0f);
        l.rate = below(3) ? real(0.0f, 6.0f) : 0.0f;
        const bool owed = l.live && below(3) == 0;  // (P0238: a turn kept from a frame of no length)
        if (owed) l.owed[0] = real(-0.05f, 0.05f), l.owed[1] = real(-0.05f, 0.05f);
        bool as_asked[2];
        for (int i = 0; i < 2; ++i) {
            l.turn[i] = real(-0.4f, 0.4f);
            l.before[i] = f[i] - l.turn[i];
            if (i == 0) l.before[i] += below(3) == 0 ? 6.2831853f : 0.0f;  // (the facing wrapped)
            as_asked[i] = below(4) != 0;
            if (!as_asked[i]) l.before[i] += real(0.01f, 0.2f);  // (something limited it)
        }
        g_pending = below(4) != 0, g_late[0] = real(-0.1f, 0.1f), g_late[1] = real(-0.1f, 0.1f);
        below(8) ? late_look::set(l) : (l.live = false, late_look::clear());
        const Call e = run(view_facing_enhanced);
        const bool on = l.live && l.slot == slot && (g_pending || owed);
        const float due[2] = {(g_pending ? g_late[0] : 0.0f) + l.owed[0], (g_pending ? g_late[1] : 0.0f) + l.owed[1]};
        float want[2] = {f[0], f[1]};
        if (on && as_asked[0] && f[0] == f[0]) want[0] = f[0] + due[0] * l.scale[0];
        const float p = f[1] + due[1] * l.scale[1];
        if (on && as_asked[1] && std::fabs(p) < 1.55f) want[1] = p;
        Call w = o;
        w.yaw = want[0], w.pitch = want[1];
        if (!wrong && !same(w, e)) wrong = "enhanced differs";
        // the latch: only for the first-person camera with the GPU's late latch, and what may still be turned from there
        static float ahead = 0;
        g_mode = below(3) ? d1::render::LateLatch::Gpu : d1::render::LateLatch::Off;
        g_totals[0] = int32_t(below(5000)), g_totals[1] = int32_t(below(5000)), ahead += 0.7f;
        g_look = {std::cos(ahead), std::sin(ahead)};
        late_look::facing(slot, out, true);
        const float shaken[3] = {std::cos(ahead + 0.05f), std::sin(ahead + 0.05f), 0}, elsewhere[3] = {-out[0], -out[1], 0};
        const bool live = l.live && l.slot == slot && g_mode == d1::render::LateLatch::Gpu;
        const late_look::Latch a = late_look::latch_for(out), b = late_look::latch_for(shaken);
        if (!wrong && (a.live != live || b.live != live || late_look::latch_for(elsewhere).live)) wrong = "latch: wrong camera";
        if (!wrong && live) {
            if (a.counts[0] != g_totals[0] || b.counts[1] != g_totals[1]) wrong = "latch: wrong counts";
            const float need = 0.0175f + 0.04f * l.rate + std::max(std::fabs(due[0] * l.scale[0]), std::fabs(due[1] * l.scale[1]));
            float most = 0.026f;
            for (int i = 0; i < 3 && most < need; ++i) most *= 2.0f;
            const bool yaw = as_asked[0] && f[0] == f[0], pitch = as_asked[1] && f[1] == f[1];
            if (a.most != most || late_look::latch_most() != most || a.turn[0] != (yaw ? -0.0005f * l.scale[0] : 0) ||
                a.turn[1] != (pitch ? 0.00025f * l.scale[1] : 0) || a.high[0] != (yaw ? most : 0) || a.low[0] != -a.high[0])
                wrong = "latch: wrong turn";
            if (pitch && (a.high[1] > most || a.low[1] < -most || a.high[1] < 0 || a.low[1] > 0 ||
                          (a.high[1] > 0 && g_call.pitch + a.high[1] > 1.5501f) || (a.low[1] < 0 && g_call.pitch + a.low[1] < -1.5501f)))
                wrong = "latch: past the pole";
        }
        if (wrong) {
            char b[200];
            std::snprintf(b, sizeof b, "%s: yaw %g / %g, pitch %g / %g", wrong, double(w.yaw), double(e.yaw), double(w.pitch), double(e.pitch));
            g_report = b;
            return c + 1;
        }
        ++checked[0], checked[1] += on && (as_asked[0] || as_asked[1]);
    }
    return 0;
}
}
