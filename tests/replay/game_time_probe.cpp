// The probe for verify_game_time.py: game_time_advance (00591710) against the original and its enhanced override (P0130).
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <iterator>

#include "engine/frame/game_time.h"
#include "engine/frame/between_ticks.h"

namespace d1::engine {
D1_GAME_ABI void game_time_advance_enhanced(float, float*, int32_t*, float*, int32_t*);
}
using namespace d1;
using namespace d1::engine;
#define ABI D1_GAME_ABI
using Advance = ABI void(float, float*, int32_t*, float*, int32_t*);

namespace {
uint64_t g_seed = 5;
uint64_t next() { return g_seed = g_seed * 6364136223846793005ull + 1442695040888963407ull, g_seed >> 11; }
uint64_t below(uint64_t n) { return next() % n; }
float real(float lo, float hi) { return lo + (hi - lo) * float(below(1u << 20)) / float(1u << 20); }

struct Answers {
    bool networked, ready[2], exact, has_queued;
    float speed, period, per_second;
    int32_t rate, most, queued;
} g_a;
int g_ready_calls;
ABI bool a906f70() { return g_a.networked; }
ABI float a93d580() { return g_a.speed; }
ABI bool a906e00() { return g_a.ready[g_ready_calls++ & 1]; }
ABI const int32_t* a9067e0() { return &g_a.rate; }
ABI bool a1dad30() { return g_a.exact; }
ABI int32_t ab9f400() { return g_a.most; }
ABI bool a93e0a0(int32_t* out) { return g_a.has_queued ? (*out = g_a.queued, true) : false; }
ABI float a5938b0() { return g_a.per_second; }
ABI float a593890() { return g_a.period; }
ABI int32_t alrintf(float v) { return int32_t(std::lrintf(v)); }
const void* const g_fn[] = {(void*)&a906f70, (void*)&a93d580, (void*)&a906e00, (void*)&a9067e0, (void*)&a1dad30,
                            (void*)&ab9f400, (void*)&a93e0a0, (void*)&a5938b0, (void*)&a593890, (void*)&alrintf};

struct State {
    GameTime time;
    GameTimeControl control;
} g_state;
struct Out {
    float seconds;
    int32_t ticks;
    float real_seconds;
    int32_t real_ticks;
};
struct Result {
    State state;
    Out out;
    int ready_calls;
};
Result run(Advance* fn, const State& from, float elapsed) {
    g_state = from, g_ready_calls = 0;
    Result r{};
    std::memset(&r.out, 0xcd, sizeof r.out);
    fn(elapsed, &r.out.seconds, &r.out.ticks, &r.out.real_seconds, &r.out.real_ticks);
    r.state = g_state, r.ready_calls = g_ready_calls;
    return r;
}
char g_report[300];
}  // namespace

extern "C" uint64_t probe_fn(int i) { return reinterpret_cast<uint64_t>(g_fn[i]); }
extern "C" const char* probe_report() { return g_report; }

// 0, or 1 + the first case that differs. counts: cases with no tick, one, several, capped, forced to one.
extern "C" uint64_t probe_faithful(uint64_t original, uint64_t cases, uint64_t* counts) {
    image_global<GameTime*>(0x026bc880) = &g_state.time;
    image_global<GameTimeControl*>(0x026bc888) = &g_state.control;
    const float nan = std::nanf("");
    for (uint64_t c = 0; c < cases; ++c) {
        static const float speeds[] = {0.0f, 1.0f, 1.0f, 1.0f, 1.0005f, 0.9995f, 0.998f, 1.002f, -1.0f, 0.25f, 6.0f};
        auto speed = [&] { return below(40) == 0 ? nan : below(3) ? speeds[below(std::size(speeds))] : real(0.0f, 8.0f); };
        const int32_t rate = below(3) ? 30 : int32_t(1 + below(240));
        g_a = {below(5) == 0, {below(8) != 0, below(8) != 0}, below(3) == 0, below(3) == 0, speed(), 1.0f / float(rate),
               float(rate) * (below(2) ? 1.0f : 0.999f), rate, int32_t(below(20)) - 1, int32_t(below(6))};
        State s;
        for (size_t i = 0; i < sizeof s; ++i) reinterpret_cast<uint8_t*>(&s)[i] = uint8_t(next());
        s.time.started = below(4) != 0, s.time.tick_rate = rate, s.time.tick_seconds = 1.0f / float(rate);
        s.control.flags = uint8_t(below(4) ? next() & ~2u : next());
        s.control.speed = speed();
        s.control.remainder = below(9) ? real(0.0f, 1.0f) : 0.0f;
        s.control.change_elapsed = real(0.0f, 1.0f);
        s.control.change_seconds = below(2) ? 0.0f : below(20) ? real(0.0f, 1.0f) : nan;
        s.control.change_from = real(-0.1f, 4.0f), s.control.change_to = below(4) ? real(-0.1f, 4.0f) : 0.01f;
        image_global<uint8_t>(0x018dcaa4) = below(2), image_global<uint8_t>(0x026bc890) = below(10) == 0;
        const float elapsed = below(12) == 0 ? 0.0f : below(30) == 0 ? -real(0.0f, 0.1f) : real(0.0f, below(3) ? 0.05f : 1.0f);
        const Result a = run(reinterpret_cast<Advance*>(original), s, elapsed), b = run(&game_time_advance, s, elapsed);
        if (std::memcmp(&a, &b, sizeof a) != 0) {
            std::snprintf(g_report, sizeof g_report, "elapsed %g speed %g: %g %d %g %d, remainder %g / %g %d %g %d, %g",
                          elapsed, s.control.speed, a.out.seconds, a.out.ticks, a.out.real_seconds, a.out.real_ticks,
                          a.state.control.remainder, b.out.seconds, b.out.ticks, b.out.real_seconds, b.out.real_ticks,
                          b.state.control.remainder);
            return c + 1;
        }
        ++counts[a.out.real_ticks == 0 ? 0 : a.out.real_ticks == 1 ? 1 : 2];
        counts[3] += a.out.ticks != a.out.real_ticks;
        // Enhanced: what the original makes of the elapsed time, cut so that it is less than two ticks; and that is what
        // the frame runs.
        float cut = elapsed;
        if (s.control.speed > 0.0f) cut = std::fmin(elapsed, (1.999f - s.control.remainder) * (g_a.period / s.control.speed));
        const Result t = run(reinterpret_cast<Advance*>(original), s, cut), e = run(&game_time_advance_enhanced, s, elapsed);
        const bool stepping = image_global<uint8_t>(0x026bc890), changed = g_a.networked || s.control.change_seconds > 0.0f;
        if (std::memcmp(&t.state, &e.state, sizeof t.state) || std::memcmp(&t.out.real_seconds, &e.out.real_seconds, 8) ||
            (!stepping && std::memcmp(&e.out.seconds, &e.out.real_seconds, 8)) || (!changed && e.out.ticks > 1))
            return std::snprintf(g_report, sizeof g_report, "enhanced: %g %d of %g %d", e.out.seconds, e.out.ticks,
                                 t.out.real_seconds, t.out.real_ticks), c + 1;
    }
    return 0;
}

// The world's speed: frames of a rate (uneven by up to a tenth) for a minute, by the original function (0), the
// enhanced one (1). Returns the ticks run in it, and fails (-1) when the fraction leaves 0..1 or moves without time.
extern "C" int64_t probe_minute(uint64_t original, float fps, int enhanced, int64_t* empty) {
    g_a = {false, {true, true}, false, false, 1.0f, 1.0f / 30.0f, 30.0f, 30, 10, 0};
    g_state = {};
    g_state.time = {1, {}, 30, 1.0f / 30.0f, 0};
    g_state.control.speed = 1.0f;
    image_global<uint8_t>(0x018dcaa4) = 1, image_global<uint8_t>(0x026bc890) = 0;
    int64_t ticks = 0;
    *empty = 0;
    double time = 0, game = 0;
    while (time < 60.0) {
        const float elapsed = 1.0f / fps * real(0.9f, 1.1f);
        const float before = g_state.control.remainder;
        Out o{};
        (enhanced ? &game_time_advance_enhanced : reinterpret_cast<Advance*>(original))(elapsed, &o.seconds, &o.ticks,
                                                                                        &o.real_seconds, &o.real_ticks);
        time += elapsed, game += o.seconds, ticks += o.ticks, *empty += o.ticks == 0;
        g_state.time.ticks += uint32_t(o.ticks);
        const float after = g_state.control.remainder;
        if (!(after >= 0.0f && after < 1.0f) || (o.ticks == 0 && !(after > before))) return -1;
        if (o.ticks > 1) return -1;
        const float behind = ticks_behind();
        if (enhanced && (fps < 25.0f ? time > 3.0 && behind != 0.0f : fps > 40.0f && time > 1.0 && std::fabs(behind - (1.0f - after)) > 1e-6f)) return -1;
        if (ticks_run() != uint32_t(ticks)) return -1;
    }
    if (enhanced && fps > 40.0f && std::fabs(game - time) > 0.01) return -1;
    return ticks;
}
