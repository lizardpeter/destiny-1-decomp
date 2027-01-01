// Frame pacing (frame_pace.h) on a model of the engine's pipeline: game, render and submission stages that each hold
// one frame, and a GPU that gets one only when it is done with the one before. Paced frames must come as often as unpaced ones, wait
// less, and leave no line behind a long one.
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <vector>

#include "frame_line.h"

using d1::frame_latency::Pace;

struct Result { double interval, delay, worst; int most; };

// How far the world's steps are off the time between the frames as they are finished (root mean square, in ms), by the starts and by
// the WorldClock. The game stage makes a pass for every tick of 1/120 s, so its cost follows the frame before.
struct Steps { double by_start, by_clock; };

// Stage times per frame come from `cost(frame, stage)`: 0 game, 1 render, 2 submission, 3 GPU.
template <class F>
static Result run(F cost, bool paced, int frames = 4000) {
    Pace pace;
    struct Frame { double start, game, render, ready, handed, given, done; };
    std::vector<Frame> f;
    size_t told = 0, told_ready = 0;
    std::vector<double> delays;
    int most = 0;
    const auto at = [&](int i) { return i >= 0 ? f[size_t(i)] : Frame{}; };
    for (int i = 0; i < frames; ++i) {
        const Frame a = at(i - 1), b = at(i - 2);
        // the game stage is free once the render stage took the last frame
        double start = std::max(a.start, std::max(a.game, b.render));
        while (paced) {  // (what is known when the frame could start)
            double event = 1e300;  // the next thing that happens
            size_t on_cpu = 0, on_gpu = 0;
            bool waiting = false;
            while (told_ready < f.size() && f[told_ready].ready <= start) pace.prepared(f[told_ready].ready - f[told_ready].start), ++told_ready;
            while (told < f.size() && f[told].done <= start) pace.drawn(f[told].done - f[told].handed), ++told;
            for (size_t k = told; k < f.size(); ++k) {
                f[k].handed > start ? ++on_cpu : ++on_gpu;
                waiting |= f[k].ready < start && f[k].handed > start;
                for (double t : {f[k].ready, f[k].handed, f[k].done})
                    if (t > start) event = std::min(event, t);
            }
            const double due = pace.next(on_cpu, waiting, on_gpu, told < f.size() ? f[told].handed : 0, start);
            if (due <= start + 1e-9) break;
            start = std::min(due, std::min(event, start + 0.2));  // (asked again as time goes)
        }
        Frame x;
        x.start = start;
        x.game = start + cost(i, 0);
        x.render = std::max(x.game, a.render) + cost(i, 1);
        x.ready = x.render;
        x.handed = std::max(x.ready, a.done);
        x.given = x.handed + cost(i, 2);
        x.render = std::max(x.render, a.given);  // held until the submission takes it
        x.done = x.given + cost(i, 3);
        int n = 1;
        for (int k = i - 1; k >= 0 && k > i - 8; --k) n += f[size_t(k)].done > start + 1e-9;
        if (i >= frames / 4) most = std::max(most, n);
        f.push_back(x);
        if (i >= frames / 4) delays.push_back(x.done - x.start);
    }
    const size_t from = size_t(frames / 4);
    double sum = 0;
    for (double d : delays) sum += d;
    std::sort(delays.begin(), delays.end());
    return {(f.back().done - f[from].done) / double(f.size() - 1 - from), sum / double(delays.size()), delays[delays.size() * 99 / 100], most};
}

static Steps steps(double jitter, double hitch) {
    unsigned seed = 7;
    const auto r = [&] { return 1 + jitter * (double((seed = seed * 1103515245 + 12345) >> 16 & 0x7fff) / 16384 - 1); };
    struct Frame { double start = 0, game = 0, render = 0, ready = 0, handed = 0, done = 0, world = 0; };
    std::vector<Frame> f;
    Pace pace;
    d1::frame_latency::WorldClock clock;
    size_t told_ready = 0, told = 0;
    double owed = 0;
    for (int i = 0; i < 6000; ++i) {
        const Frame a = i ? f[size_t(i) - 1] : Frame{}, b = i > 1 ? f[size_t(i) - 2] : Frame{};
        double start = std::max({a.start, a.game, b.render});
        for (;;) {
            while (told_ready < f.size() && f[told_ready].ready <= start) pace.prepared(f[told_ready].ready - f[told_ready].start), ++told_ready;
            for (; told < f.size() && f[told].done <= start; ++told) {
                pace.drawn(f[told].done - f[told].handed);
                if (told) clock.finished(f[told].done - f[told - 1].done);
            }
            size_t cpu = 0, gpu = 0;
            bool waiting = false;
            for (size_t k = told; k < f.size(); ++k) f[k].handed > start ? ++cpu : ++gpu, waiting |= f[k].ready <= start && f[k].handed > start;
            if (pace.next(cpu, waiting, gpu, told < f.size() ? f[told].handed : 0, start) <= start + 1e-9) break;
            start += 0.1;
        }
        Frame x;
        x.start = start, x.world = clock.at(start);
        owed += std::min(x.world - a.world, 100.0) / (1000.0 / 120);
        const double ticks = std::floor(owed);
        owed -= ticks;
        x.game = start + (5 + 1.6 * std::max(1.0, ticks)) * r();
        x.ready = x.render = std::max(x.game, a.render) + 9 * r();
        x.handed = std::max(x.ready, a.done);
        const double given = x.handed + 3 * r();
        x.render = std::max(x.render, a.handed);
        x.done = given + (hitch > 0 && i % 200 == 0 ? hitch : 13.5 * r());
        f.push_back(x);
    }
    Steps s{0, 0};
    for (size_t i = 2000; i < f.size(); ++i) {
        const double seen = f[i].done - f[i - 1].done, start = f[i].start - f[i - 1].start, world = f[i].world - f[i - 1].world;
        s.by_start += (seen - start) * (seen - start) / 4000, s.by_clock += (seen - world) * (seen - world) / 4000;
    }
    if (std::fabs(f.back().world - f.back().start) > 20) std::puts("FAILED: the world leaves the clock"), std::exit(1);
    return {std::sqrt(s.by_start), std::sqrt(s.by_clock)};
}

// The world never stands still while frames start, and comes back to the clock: after slow frames turn quick, and for quick starts
// between even ones.
static void never_still() {
    d1::frame_latency::WorldClock clock;
    double now = 0, world = 0, last = 0, started = 0;
    const auto frame = [&](double start, double finished, const char* what) {
        now = start, clock.finished(finished), world = clock.at(now);
        if (started && world - last < 0.3 * std::min(finished, now - started)) std::printf("FAILED: the world stands still (%s)\n", what), std::exit(1);
        last = world, started = now;
    };
    for (int i = 0; i < 30; ++i) frame(now + 300, 300, "slow frames");
    for (int i = 0; i < 300; ++i) frame(now + 12, 12, "quick ones after slow ones");
    if (std::fabs(world - now) > 20) std::puts("FAILED: the world leaves the clock after slow frames"), std::exit(1);
    for (int i = 0; i < 3000; ++i) frame(now + (i % 40 > 36 ? 5 : 20), 20, "quick starts");
    if (std::fabs(world - now) > 40) std::puts("FAILED: the world leaves the clock with quick starts"), std::exit(1);
    std::puts("the world goes on in every frame");
}

static void check(const char* name, Result off, Result on, double most_slower, double least_gain, int most) {
    std::printf("%-28s %6.2f -> %6.2f ms a frame (%+.1f%%), delay %6.2f -> %6.2f ms, 1 in 100 %6.2f -> %6.2f, at once %d -> %d\n", name, off.interval, on.interval,
                (on.interval / off.interval - 1) * 100, off.delay, on.delay, off.worst, on.worst, off.most, on.most);
    if (on.most > most || on.interval > off.interval * (1 + most_slower) || on.delay > off.delay * (1 - least_gain)) std::puts("FAILED"), std::exit(1);
}

// Booting: the engine flips without having started a frame, and starts one in between. That flip is not the frame's, and
// afterwards, with nothing on its way, a frame may start at once.
static void booting() {
    d1::frame_latency::FrameLine line;
    double now = 0;
    for (int i = 0; i < 40; ++i) {
        line.ready(now += 5);
        const uint64_t started = i % 2 ? line.start(now += 40) : 0;
        line.handed(now += 1);
        if (line.submitted().number) std::puts("FAILED: a flip taken for the frame after it"), std::exit(1);
        if (!started) continue;
        if (line.ready(now += 3) != started) std::puts("FAILED: whose work is ready"), std::exit(1);
        line.handed(now += 1);
        const auto f = line.submitted();
        if (f.number != started || f.ready < f.start) std::puts("FAILED: the frame's own flip"), std::exit(1);
        line.finished(f, now += 6);
    }
    for (int i = 0; i < 100; ++i) line.wait([&] { return now; }, true, 0);
    if (line.wait([&] { return now; }, true, 0) > 0) std::puts("FAILED: nothing on its way, and it waits"), std::exit(1);
    // Work without a flip: held back for a while, not for good.
    line.start(now += 1), line.ready(now += 1);
    for (int i = 0; line.wait([&] { return now; }, true, 0) > 0; ++i, now += 1)
        if (i > 100) std::puts("FAILED: it waits for good"), std::exit(1);
}

int main() {
    never_still();
    booting();
    for (const auto& [jitter, hitch, most] : {std::array{0.0, 0.0, 0.5}, std::array{0.1, 0.0, 1.5}, std::array{0.2, 0.0, 2.7}, std::array{0.1, 60.0, 6.0}}) {
        const Steps s = steps(jitter, hitch);
        std::printf("%.0f%% jitter, hitches of %.0f ms: the world's steps are off by %.2f ms by the starts, %.2f by its clock\n", jitter * 100, hitch, s.by_start, s.by_clock);
        if (s.by_clock > most || s.by_clock > s.by_start + 0.3) std::puts("FAILED"), std::exit(1);
    }
    unsigned seed = 1;
    const auto jitter = [&](double amount) { return 1 + amount * (double((seed = seed * 1103515245 + 12345) >> 16 & 0x7fff) / 16384 - 1); };
    const auto steady = [](double g, double r, double s, double gpu) {
        return [=](int, int k) { return k == 0 ? g : k == 1 ? r : k == 2 ? s : gpu; };
    };
    const auto both = [&](const char* name, auto cost, double slower, double gain, int most) {
        seed = 1;
        const Result off = run(cost, false);
        seed = 1;
        check(name, off, run(cost, true), slower, gain, most);
    };
    // (its way alone, and the margin: 6 + 8 + 0.3)
    both("GPU-bound", steady(2, 3, 1, 8), 0.001, 0.59, 2);
    both("GPU-bound, fast", steady(0.5, 0.8, 0.4, 3), 0.001, 0.62, 2);
    both("GPU-bound, slow", steady(3, 3, 2, 33), 0.001, 0.7, 2);
    both("CPU-bound", steady(6, 9, 2, 4), 0.001, 0, 3);
    both("CPU and GPU alike", steady(7, 7, 2, 7), 0.001, 0, 4);
    both("GPU-bound, 10% jitter", [&](int, int k) { return (k == 0 ? 2 : k == 1 ? 3 : k == 2 ? 1 : 8) * jitter(0.1); }, 0.01, 0.57, 2);
    both("GPU-bound, 30% jitter", [&](int, int k) { return (k == 0 ? 2 : k == 1 ? 3 : k == 2 ? 1 : 8) * jitter(0.3); }, 0.02, 0.5, 3);
    both("a 60 ms hitch every 200", [&](int i, int k) { return k == 3 ? (i % 200 == 0 ? 60.0 : 8.0) : 2.0; }, 0.002, 0.6, 2);
    both("scenes change", [&](int i, int k) { return k == 3 ? (i / 300 % 2 ? 6.0 : 14.0) : k == 1 ? 4.0 : 2.0; }, 0.005, 0.6, 3);
    both("GPU- then CPU-bound", [&](int i, int k) { return k == 3 ? (i / 300 % 2 ? 3.0 : 12.0) : k == 1 ? 6.0 : 2.0; }, 0.01, 0.4, 5);
}
