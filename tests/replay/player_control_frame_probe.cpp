// The probe for verify_player_control_frame.py: player_control_frame (00929ef0) and tick_length (00591b80) against the
// original, and their enhanced overrides (P0138). The functions they call are recorders.
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>

#include "engine/frame/game_time.h"
#include "engine/frame/tick_stage.h"
#include "../../enhanced/evil/shared/engine/source/engine/input/control_steps.h"
#include "omaha/player_control/player_control_frame.h"

namespace d1::omaha {
D1_GAME_ABI void player_control_frame_enhanced(float, float, int32_t);
D1_GAME_ABI float tick_length_enhanced();
}
namespace d1::engine::control_steps {  // (which step of the frame the controls are run for, and that it is over after them)
int g_step[3], g_open;
Step::Step(int number, int count, bool ticks) : active_(false) { g_step[0] = number, g_step[1] = count, g_step[2] = ticks, ++g_open; }
Step::~Step() { (void)active_, (void)before_, (void)given_, --g_open; }
}
using namespace d1;
using namespace d1::omaha;
#define ABI D1_GAME_ABI

namespace {
uint64_t g_seed = 21;
uint64_t next() { return g_seed = g_seed * 6364136223846793005ull + 1442695040888963407ull, g_seed >> 11; }
uint64_t below(uint64_t n) { return next() % n; }
float real(float lo, float hi) { return lo + (hi - lo) * float(below(1u << 20)) / float(1u << 20); }

engine::GameTime g_time{1, {}, 30, 1.0f / 30.0f, 0, {}};
std::string g_log;
int32_t g_player, g_views, g_on_ticks;
float g_speed;
float (*g_length)();  // what 00591b80 answers in the middle of player control
float g_seen;
void put(const char* what, uint32_t a, uint32_t b = 0) {
    char s[64];
    std::snprintf(s, sizeof s, "%s %x %x\n", what, a, b), g_log += s;
}
uint32_t bits(float f) { uint32_t u; std::memcpy(&u, &f, 4); return u; }
ABI int32_t r9230f0(int32_t a) { return put("player", uint32_t(a)), g_player; }
ABI int32_t r9236f0(int32_t p) { return put("first", uint32_t(p)), g_views ? 0 : -1; }
ABI int32_t r923720(int32_t p, int32_t v) { return put("next", uint32_t(p), uint32_t(v)), v + 1 < g_views ? v + 1 : -1; }
ABI bool r8e37b0(int32_t v) { return put("camera", uint32_t(v)), v == g_on_ticks; }
ABI float r591b60() { return put("speed", 0), g_speed; }
ABI void r91ee90(float* e, float* s) {
    put("update", bits(*e), bits(*s));
    if (g_length) g_seen = g_length();
}
const void* const g_fn[] = {(void*)&r9230f0, (void*)&r9236f0, (void*)&r923720, (void*)&r8e37b0, (void*)&r591b60, (void*)&r91ee90};
std::string g_report;
}  // namespace

extern "C" {
uint64_t probe_fn(int i) { return uint64_t(g_fn[i]); }
uint64_t probe_time() { return uint64_t(&g_time); }
const char* probe_report() { return g_report.c_str(); }
uint64_t probe_run(uint64_t original, uint64_t original_length, uint64_t cases, uint64_t* on_ticks) {
    using Frame = ABI void(float, float, int32_t);
    for (uint64_t c = 0; c < cases; ++c) {
        const float nan = __builtin_nanf("");
        const float elapsed = below(30) ? real(0, 0.3f) : nan, seconds = below(30) ? real(0, 0.3f) : nan;
        const int32_t ticks = int32_t(below(5)) - 1;
        g_player = below(6) ? int32_t(below(4)) : -1, g_views = int32_t(below(4)), g_on_ticks = int32_t(below(8));
        g_speed = below(4) ? real(0, 2) : below(4) ? 0.0f : nan;
        g_time.tick_seconds = real(0.002f, 0.05f);
        image_global<float>(0x02741080) = below(20) == 0 ? nan : real(0, 0.15f);
        // the enhanced one is run for every pass of a frame (P0240): the same as the original for the pass's share of the real time
        // and its one tick
        static int number = 0, count = 1;
        image_global<int32_t>(0x026c7048) = int32_t(c & 1);
        engine::FrameTime& frame = (&image_global<engine::FrameTime>(0x026c6fd8))[c & 1];
        (&image_global<engine::FrameTime>(0x026c6fd8))[~c & 1].seconds = -7;
        frame.first_pass = number == 0 || below(9) == 0;
        if (frame.first_pass) number = 0, count = ticks > 1 ? ticks : 1;
        frame.seconds = below(3) ? seconds * real(1, 5) : below(2) ? seconds : 0.0f;
        const float share = frame.seconds > 0.0f ? elapsed * (seconds / frame.seconds) : elapsed;
        std::string log[3], pass_log;
        for (int side = 0; side < 3; ++side) {
            g_log.clear();
            g_length = side == 2 ? +[] { return tick_length_enhanced(); } : nullptr;
            (side == 0 ? reinterpret_cast<Frame*>(original) : side == 1 ? &player_control_frame : &player_control_frame_enhanced)(elapsed, seconds, ticks);
            log[side] = g_log;
            if (side == 1) g_log.clear(), reinterpret_cast<Frame*>(original)(share, seconds, ticks > 0), pass_log = g_log;
        }
        if (engine::control_steps::g_step[0] != number || engine::control_steps::g_step[1] != count || engine::control_steps::g_open ||
            bool(engine::control_steps::g_step[2]) != (ticks > 0 || !(seconds > 0.0f)))
            return g_report = "the wrong step", c + 1;
        number = number + 1 < count ? number + 1 : 0;
        if (log[1] != log[0] || log[2] != pass_log) return g_report = log[0] + "---\n" + log[1] + "---\n" + pass_log + "---\n" + log[2], c + 1;
        *on_ticks += log[0].find("speed") != std::string::npos;
        // during player control the length is the frame's; otherwise the tick's, like the original's
        char update[64];
        std::snprintf(update, sizeof update, " %x\n", bits(g_seen));
        if (log[2].compare(log[2].size() - std::strlen(update), std::string::npos, update)) return g_report = "the frame's length", c + 1;
        const float length = reinterpret_cast<ABI float (*)()>(original_length)();
        if (bits(length) != bits(tick_length()) || bits(length) != bits(tick_length_enhanced())) return g_report = "tick_length", c + 1;
    }
    return 0;
}
}
