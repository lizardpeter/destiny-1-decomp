// The probe for verify_shader_time.py: shader_time (0082f460) against the original, and its enhanced override (P0141).
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "engine/frame/between_ticks.h"
#include "engine/frame/game_time.h"
#include "engine/frame/shader_time.h"

namespace d1::engine {
D1_GAME_ABI void shader_time_enhanced(ShaderTime* time, int32_t frame);
float g_behind;
float ticks_behind() { return g_behind; }
}  // namespace d1::engine
using namespace d1;
using namespace d1::engine;
#define ABI D1_GAME_ABI

namespace {
uint64_t g_seed = 5;
uint32_t next() { return uint32_t((g_seed = g_seed * 6364136223846793005ull + 1442695040888963407ull) >> 32); }
bool g_running, g_made;
uint32_t g_guards;
ABI uint64_t r906e00() { return 0xab00u | (g_running ? 1 : 0); }
ABI int32_t acquire(uint8_t*) { ++g_guards; return g_made ? 0 : 1; }
ABI void release(uint8_t* guard) { g_guards += 16; *guard = 1; }
ABI float tick_length() { return game_time()->tick_seconds; }
ABI int32_t to_int(float v) { return int32_t(std::lrintf(v)); }
const void* const g_fn[] = {(void*)&r906e00, (void*)&acquire, (void*)&release, (void*)&to_int, (void*)&tick_length};
char g_report[300];
}  // namespace

extern "C" {
uint64_t probe_fn(int i) { return reinterpret_cast<uint64_t>(g_fn[i]); }
const char* probe_report() { return g_report; }

int probe_run(uint64_t original, int cases) {
    static GameTime time;
    image_global<GameTime*>(0x026bc880) = &time;
    static const uint32_t some[2] = {0x3f123456, 0x40000000};
    for (int c = 0; c < cases; ++c) {
        time.tick_rate = 1 + int32_t(next() % 240), time.tick_seconds = 1.0f / float(time.tick_rate);
        time.ticks = next() % 3 ? next() % 2000000 : next();
        g_running = next() % 5 != 0, g_made = next() % 2;
        const int32_t frame = int32_t(next());
        const uint32_t index = next() & 1;
        image_global<uint8_t>(0x02709848) = uint8_t(next() % 2);
        image_global<uint32_t>(0x026c7048) = index;
        for (int i = 0; i < 2; ++i) image_global<uint64_t>(0x026c6ff8 + uint64_t(i) * 0x38) = uint64_t(next()) << 20;
        const uint8_t guard = uint8_t(next() % 2);
        ShaderTime out[2];
        uint64_t object[2][2];
        uint32_t guards[2];
        for (int side = 0; side < 2; ++side) {
            std::memset(&out[side], 0x5a, sizeof out[side]);
            image_global<uint8_t>(0x0295b330) = guard;
            uint64_t* const o = &image_global<uint64_t>(0x0295b320);
            // (made before: its value is read through it)
            o[0] = 1, o[1] = reinterpret_cast<uint64_t>(some);
            // 008b64d0 reads through +8, which a new object has none of
            g_guards = 0;
            if (!guard && !g_made && g_running) image_global<uint8_t>(0x0295b330) = 1;
            (side ? shader_time : reinterpret_cast<decltype(&shader_time)>(original))(&out[side], frame);
            object[side][0] = o[0], object[side][1] = o[1], guards[side] = g_guards;
        }
        if (std::memcmp(&out[0], &out[1], sizeof out[0]) || std::memcmp(object[0], object[1], 16) || guards[0] != guards[1]) {
            std::snprintf(g_report, sizeof g_report, "tick %u rate %d frame %d running %d: %a %a %a %a, not %a %a %a %a", time.ticks, time.tick_rate,
                          frame, g_running, out[1].seconds, out[1].seconds_420, out[1].second, out[1].frame_seconds, out[0].seconds,
                          out[0].seconds_420, out[0].second, out[0].frame_seconds);
            return c + 1;
        }
    }
    return 0;
}

// A minute at `rate` ticks and `fps` frames a second from `tick`: how far the largest and smallest step from one frame to the
// next is from the frame's length, for the times that begin again after `period` seconds; enhanced or not.
float probe_steps(int which, float period, int32_t rate, float fps, uint32_t tick, int enhanced) {
    static GameTime time;
    image_global<GameTime*>(0x026bc880) = &time;
    image_global<uint8_t>(0x02709848) = 0, image_global<uint8_t>(0x0295b330) = 1;
    static const uint32_t some[2] = {};
    (&image_global<uint64_t>(0x0295b320))[1] = reinterpret_cast<uint64_t>(some);
    g_running = true;
    time.tick_rate = rate, time.tick_seconds = 1.0f / float(rate);
    float last = -1, worst = 0;
    for (int f = 0; f < int(fps) * 60; ++f) {
        const double now = double(f) * rate / fps + 1e-6;
        time.ticks = tick + uint32_t(now), g_behind = float(1.0 - (now - std::floor(now)));
        ShaderTime t;
        (enhanced ? shader_time_enhanced : shader_time)(&t, f);
        const float v = which == 0 ? t.seconds : which == 1 ? t.seconds_420 : which == 2 ? t.second : t.frame_seconds;
        if (v < 0 || v > period) return 1e9f;
        if (last >= 0) {
            float step = v - last;
            if (step < -period / 2) step += period;
            worst = std::max(worst, std::fabs(step - 1.0f / fps));
        }
        last = v;
    }
    return worst;
}
}
