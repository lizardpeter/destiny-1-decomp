// The probe for verify_observer.py: observer_set_command (008ef110) against the original, and its enhanced override
// (P0131: the view between the last two ticks), driven frame by frame. 008ef1c0, 009236d0 and 00bd31e0 are recorders;
// the observer, the director, its camera and the game-time globals are the probe's.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

#include "engine/frame/between_ticks.h"
#include "omaha/camera/observer.h"

namespace d1::omaha {
D1_GAME_ABI void observer_set_command_enhanced(int32_t slot, CameraCommand* command);
}
using namespace d1::omaha;

namespace {
uint32_t g_ticks, g_drawn_ticks;
d1::engine::BetweenTicks g_clock;  // (the real rule, on the probe's ticks)
}  // namespace
namespace d1::engine {
float ticks_behind() { return g_clock.behind(); }
uint32_t ticks_run() { return g_ticks; }
}  // namespace d1::engine

namespace {
uint64_t g_seed;
uint64_t next() { return g_seed = g_seed * 6364136223846793005ull + 1442695040888963407ull, g_seed >> 11; }
uint64_t below(uint64_t n) { return next() % n; }
float real(float lo, float hi) { return lo + (hi - lo) * float(below(1u << 20)) / float(1u << 20); }

struct Calls { const void* command; uint32_t n; } g_calls;
int32_t g_unit = 77, g_type = kCameraFirstPerson;
// (the real one makes the values sane; a mark shows it ran before the rest)
D1_GAME_ABI void r8ef1c0(CameraCommand* c) { g_calls.command = c, ++g_calls.n, c->blend += 1.0f, c->blend_part[3] = 2.0f; }
D1_GAME_ABI int32_t r9236d0(int32_t slot) { return slot == 0 ? g_unit : -1; }
float g_eye[3];  // the unit's; the run's own, unless fixed
bool g_eye_fixed;
D1_GAME_ABI void rbd31e0(int32_t, float* out) {  // (the real one writes an aligned vector of four)
    if (reinterpret_cast<uintptr_t>(out) % 16) __builtin_trap();
    std::memcpy(out, g_eye, 12), out[3] = 1.0f;
}
D1_GAME_ABI int32_t type_of(const Camera*) { return g_type; }

void* const g_camera_vtable[1] = {reinterpret_cast<void*>(&type_of)};
Director g_director{nullptr, {}, {g_camera_vtable}};
struct Globals { uint8_t unknown_00[8]; Observer observer[3]; } g_observers;
struct { uint8_t unknown_00[8]; float tick; } g_time{{}, 1.0f / 30.0f};

void install() {
    d1::image_global<void*>(kObserverGlobals) = &g_observers;
    d1::image_global<void*>(kDirector) = &g_director;
    d1::image_global<void*>(0x026bc880) = &g_time;
}

std::string g_report;
bool fail(const char* what, int frame, double a, double b) {
    char s[240];
    std::snprintf(s, sizeof s, "%s (frame %d): %.9g / %.9g", what, frame, a, b);
    g_report = s;
    return false;
}

// One player walking, seen by the enhanced function: each frame's command starts as the camera made it.
struct Run {
    CameraCommand command{};
    float eye[3] = {}, velocity[3] = {};
    int frame = 0;
    float offset = 0;  // how far the view was from the game's own eye
    // The whole of a frame but the ticks. True when nothing but the position differs from the faithful function's.
    bool draw(float fraction, bool fresh = true) {
        if (fresh) {
            command = CameraCommand{};
            command.flags = 0x2a101;
            std::memcpy(command.position, eye, 12), std::memcpy(command.velocity, velocity, 12);
        }
        const Globals observers = g_observers;
        CameraCommand own = command;
        if (!fresh) std::memcpy(own.position, eye, 12);
        observer_set_command(0, &own);
        const Observer after = g_observers.observer[0];
        g_observers = observers;
        if (!g_eye_fixed) std::memcpy(g_eye, eye, 12);
        g_clock.frame(std::exchange(g_drawn_ticks, g_ticks) == g_ticks ? 0 : 1, fraction);
        observer_set_command_enhanced(0, &command);
        ++frame;
        Observer& o = g_observers.observer[0];
        if (o.command != &command || o.updated != after.updated || o.started != after.started)
            return fail("the observer differs", frame, o.updated, after.updated);
        CameraCommand rest = command;
        std::memcpy(rest.position, own.position, 12);
        if (std::memcmp(&rest, &own, sizeof rest)) return fail("more than the position differs", frame, 0, 0);
        float d[3];
        for (int i = 0; i < 3; ++i) d[i] = command.position[i] - eye[i];
        offset = std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
        return true;
    }
    void tick(float seconds = 1.0f / 30.0f) {
        ++g_ticks;
        for (int i = 0; i < 3; ++i) eye[i] += velocity[i] * seconds;
    }
    bool exact() const { return std::memcmp(command.position, eye, 12) == 0; }
};
#define CHECK(x, what, a, b) do { if (!(x)) return fail(what, r.frame, double(a), double(b)); } while (0)
#define DRAW(...) do { if (!r.draw(__VA_ARGS__)) return false; } while (0)

// Frames `ratio` times as many as ticks: `frames` of them. Checks the view goes forward every frame and is where the
// unit was one tick before the frame's time.
bool walk(Run& r, double& time, double ratio, int frames, bool settled, uint64_t& checked) {
    float before = r.command.position[0];
    for (int i = 0; i < frames; ++i) {
        const double was = time;
        time += 1.0 / ratio;
        for (int64_t t = int64_t(was); t < int64_t(time); ++t) r.tick();
        const float fraction = float(time - std::floor(time));
        DRAW(fraction);
        const float step = r.velocity[0] / 30.0f, moved = r.command.position[0] - before;
        CHECK(moved >= -1e-4f, "the view stepped back", moved, step);
        CHECK(r.offset <= step * 1.001f + 1e-4f, "more than a tick behind", r.offset, step);
        if (settled) {
            const float want = r.eye[0] - step * (1.0f - fraction);
            CHECK(std::fabs(r.command.position[0] - want) < 2e-3f, "not between the ticks", r.command.position[0], want);
            CHECK(std::fabs(moved - step / float(ratio)) < 3e-3f, "uneven", moved, step / ratio);
        }
        before = r.command.position[0];
        ++checked;
    }
    return true;
}

bool enhanced_cases(uint64_t cases, uint64_t* checked) {
    Run r;
    double time = 0;
    // One tick a frame from the start, whatever the fraction: the original, bit for bit.
    for (uint64_t i = 0; i < cases; ++i) {
        if (i == 0 || below(50) == 0) for (float& v : r.velocity) v = real(-12, 12);
        if (below(200) == 0) for (float& e : r.eye) e = real(-900, 900);
        if (below(300) == 0) g_unit = 70 + int32_t(below(5));
        r.tick();
        DRAW(below(3) ? real(0, 1) : 1.0f);
        CHECK(r.exact(), "a frame per tick isn't the original", r.command.position[0], r.eye[0]);
        ++checked[1];
    }
    // More frames than ticks.
    const auto stand = [&] {
        for (int i = 0; i < 3; ++i) r.eye[i] = real(-20, 20), r.velocity[i] = 0;
        r.velocity[0] = real(3, 9);
        time = std::floor(time);
        r.tick(), g_ticks += 10;
        return r.draw(0.0f);
    };
    for (const double ratio : {144.0 / 30, 60.0 / 30, 240.0 / 30, 1000.0 / 30, 75.0 / 30, 40.0 / 30, 33.0 / 30}) {
        if (!stand() || !walk(r, time, ratio, int(6 * ratio) + 12, false, checked[2])) return false;
        if (!walk(r, time, ratio, 400, true, checked[2])) return false;
        // fraction 1: the original
        DRAW(1.0f);
        CHECK(r.exact(), "fraction 1 isn't the original", r.command.position[0], r.eye[0]);
        // no camera command this frame: the director hands over the one it kept, already moved; not moved twice
        DRAW(0.25f);
        const float once = r.command.position[0];
        for (int i = 0; i < 3; ++i) DRAW(0.25f, false);
        CHECK(r.command.position[0] == once, "a kept command moved twice", r.command.position[0], once);
        CHECK(once < r.eye[0], "the kept command wasn't moved", once, r.eye[0]);
        r.command.flags = 0;
        DRAW(0.25f, false);
        CHECK(r.exact(), "an invalid command moved", r.command.position[0], r.eye[0]);
        DRAW(0.3f);
        r.tick();
        DRAW(0.5f);
        CHECK(!r.exact(), "the view doesn't move again", r.command.position[0], r.eye[0]);
        // a unit's or camera's change, a teleport: exact at once, and never on the way there
        const auto exact_then_back = [&](const char* what) {
            if (!r.draw(0.1f)) return false;
            if (!r.exact()) return fail(what, r.frame, r.command.position[0], r.eye[0]);
            if (!r.draw(0.4f)) return false;
            if (!r.exact()) return fail(what, r.frame, r.command.position[0], r.eye[0]);
            return true;
        };
        const auto moving = [&](const char* what) {
            r.tick();
            if (!r.draw(0.5f)) return false;
            return !r.exact() || fail(what, r.frame, 0, 0);
        };
        r.tick(), r.eye[1] += 5.0f;
        if (!exact_then_back("a teleport is slid over") || !moving("after a teleport")) return false;
        r.tick(), g_unit += 100, r.eye[2] += 0.2f;
        if (!exact_then_back("another unit's eye is slid to") || !moving("after a unit change")) return false;
        // the follow camera, somewhere behind the unit: moved by as much as the eye is, from the first frame
        r.tick(), g_type = kCameraFollow;
        DRAW(0.5f);
        const float eye_offset = r.offset;
        CHECK(eye_offset > 0.0f && eye_offset <= r.velocity[0] / 30.0f * 1.001f, "the follow camera", eye_offset, 0);
        std::memcpy(g_eye, r.eye, 12);
        for (float& e : r.eye) e += 3.0f;
        g_eye_fixed = true;
        DRAW(0.5f);
        for (float& e : r.eye) e -= 3.0f;
        g_eye_fixed = false;
        CHECK(std::fabs(r.offset - eye_offset) < 1e-4f, "the follow camera elsewhere", r.offset, eye_offset);
        r.tick(), g_type = 2;
        if (!exact_then_back("another camera")) return false;
        g_type = kCameraFirstPerson, r.tick();
        if (!exact_then_back("back in first person") || !moving("after another camera")) return false;
        const int32_t unit = g_unit;
        r.tick(), g_unit = -1;
        if (!exact_then_back("no unit (dead)")) return false;
        g_unit = unit, r.tick();
        if (!exact_then_back("back alive") || !moving("after a death")) return false;
        g_ticks += 9, r.tick();
        if (!exact_then_back("after a long gap") || !moving("after a gap")) return false;
        // a fast fall: the engine's speed for the unit says it is movement
        const float vx = r.velocity[0];
        r.velocity[2] = -90.0f;
        r.tick();
        DRAW(0.5f);
        CHECK(!r.exact(), "a fall is taken for a teleport", r.command.position[2], r.eye[2]);
        CHECK(r.command.position[2] > r.eye[2] && r.offset < 3.1f, "a fall", r.command.position[2], r.eye[2]);
        r.velocity[2] = 0, r.velocity[0] = vx;
        r.tick();
        DRAW(0.1f);
        // several ticks in a frame: one tick behind the newest, not two or three
        for (const int n : {2, 3, 4}) {
            for (int i = 0; i < n; ++i) r.tick();
            DRAW(0.25f);
            const float want = r.eye[0] - r.velocity[0] / 30.0f * 0.75f;
            CHECK(std::fabs(r.command.position[0] - want) < 2e-3f, "several ticks", r.command.position[0], want);
        }
        // a fraction that makes no sense never shows a place outside the two ticks
        for (const float f : {-3.0f, 7.0f, std::nanf("")}) {
            DRAW(f);
            CHECK(r.offset <= r.velocity[0] / 30.0f * 1.001f + 1e-4f, "a bad fraction", r.offset, f);
        }
        // slower than the tick again: it settles on the original, going forward all the way
        float at = r.command.position[0];
        for (int i = 0; i < 60; ++i) {
            r.tick();
            DRAW(0.35f);
            CHECK(r.command.position[0] > at, "stepped back on the way to the original", r.command.position[0], at);
            at = r.command.position[0];
            CHECK(i < 24 || r.exact(), "doesn't settle on the original", r.command.position[0], r.eye[0]);
        }
        // paused: the clock stands still, and so does the view; that doesn't count as frames between ticks
        for (int i = 0; i < 20; ++i) { DRAW(0.35f); CHECK(r.exact(), "paused", 0, 0); }
        for (int i = 0; i < 20; ++i) { r.tick(); DRAW(0.35f); CHECK(r.exact(), "after a pause", 0, 0); }
        ++checked[3];
    }
    return true;
}
}  // namespace

extern "C" {
uint64_t probe_fn(int i) {
    return i == 0 ? uint64_t(&r8ef1c0) : i == 1 ? uint64_t(&r9236d0) : uint64_t(&rbd31e0);
}
const char* probe_report() { return g_report.c_str(); }
uint64_t probe_run(uint64_t original, uint64_t seed, uint64_t cases, uint64_t* checked) {
    const auto orig = reinterpret_cast<D1_GAME_ABI void (*)(int32_t, CameraCommand*)>(original);
    install();
    g_seed = seed;
    static CameraCommand command, start_command;
    static Globals start, after;
    for (uint64_t c = 0; c < cases; ++c) {
        for (size_t i = 0; i < sizeof start; ++i) reinterpret_cast<uint8_t*>(&start)[i] = uint8_t(next());
        for (size_t i = 0; i < sizeof command; ++i) reinterpret_cast<uint8_t*>(&start_command)[i] = uint8_t(next());
        const int32_t slot = int32_t(below(3));
        start_command.blend = real(0, 2);
        start.observer[slot].started = below(2) ? 0 : uint8_t(1 + below(255));
        const auto run = [&](auto fn) {
            g_observers = start, command = start_command, g_calls = {};
            fn(slot, &command);
        };
        run(orig);
        after = g_observers;
        const CameraCommand wrote = command;
        const Calls calls = g_calls;
        run(observer_set_command);
        if (std::memcmp(&after, &g_observers, sizeof after) || std::memcmp(&wrote, &command, sizeof wrote) ||
            calls.command != g_calls.command || calls.n != g_calls.n) {
            g_report = "the faithful function differs";
            return c + 1;
        }
        ++checked[0];
    }
    g_observers = {};
    return enhanced_cases(cases, checked) ? 0 : cases + 1;
}
}
