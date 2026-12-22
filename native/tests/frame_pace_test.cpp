// Frame pacing (frame_pace.h) on a model of the engine's pipeline: game, render and submission stages that each hold
// one frame, a GPU, and one submitted frame allowed ahead of it. Paced frames must come as often as unpaced ones
// and wait less.
#include <cstdio>
#include <cstdlib>
#include <vector>

#include "frame_pace.h"

using d1::frame_latency::Pace;

struct Result { double interval, delay; };

// Stage times per frame come from `cost(frame, stage)`: 0 game, 1 render, 2 submission, 3 GPU.
template <class F>
static Result run(F cost, bool paced, int frames = 4000) {
    Pace pace;
    struct Frame { double start, game, render, given, done; };
    std::vector<Frame> f;
    size_t told = 0;
    double delay = 0;
    int counted = 0;
    const auto at = [&](int i) { return i >= 0 ? f[size_t(i)] : Frame{}; };
    for (int i = 0; i < frames; ++i) {
        const Frame a = at(i - 1), b = at(i - 2);
        // the game stage is free once the render stage took the last frame
        double start = std::max(a.start, std::max(a.game, b.render));
        if (paced) {  // (what is known when the frame could start)
            for (;;) {
                while (told < f.size() && f[told].done <= start) {
                    pace.finished(f[told].given, at(int(told) - 1).done, f[told].done);
                    ++told;
                }
                const double due = a.start + pace.interval();
                if (due <= start + 1e-9) break;
                start = told < f.size() ? std::min(due, std::max(start, f[told].done)) : due;
            }
        }
        Frame x;
        x.start = start;
        x.game = start + cost(i, 0);
        x.render = std::max(x.game, a.render) + cost(i, 1);
        x.given = std::max({x.render, a.given, b.done}) + cost(i, 2);  // (one frame ahead of the GPU)
        x.render = std::max(x.render, a.given);                         // held until the submission takes it
        x.done = std::max(x.given, a.done) + cost(i, 3);
        f.push_back(x);
        if (i >= frames / 4) delay += x.done - x.start, ++counted;
    }
    const size_t from = size_t(frames / 4);
    return {(f.back().done - f[from].done) / double(f.size() - 1 - from), delay / counted};
}

static void check(const char* name, Result off, Result on, double most_slower, double least_gain) {
    std::printf("%-28s %6.2f ms a frame, delay %6.2f -> %6.2f ms (%+.1f%% frame time)\n", name, on.interval, off.delay, on.delay,
                (on.interval / off.interval - 1) * 100);
    if (on.interval > off.interval * (1 + most_slower) || on.delay > off.delay * (1 - least_gain)) std::puts("FAILED"), std::exit(1);
}

int main() {
    unsigned seed = 1;
    const auto jitter = [&](double amount) { return 1 + amount * (double((seed = seed * 1103515245 + 12345) >> 16 & 0x7fff) / 16384 - 1); };
    const auto steady = [](double g, double r, double s, double gpu) {
        return [=](int, int k) { return k == 0 ? g : k == 1 ? r : k == 2 ? s : gpu; };
    };
    const auto both = [&](const char* name, auto cost, double slower, double gain) {
        seed = 1;
        const Result off = run(cost, false);
        seed = 1;
        check(name, off, run(cost, true), slower, gain);
    };
    both("GPU-bound", steady(2, 3, 1, 8), 0.005, 0.35);
    both("GPU-bound, fast", steady(0.5, 0.8, 0.4, 3), 0.005, 0.3);
    both("GPU-bound, slow", steady(3, 3, 2, 33), 0.005, 0.5);
    both("CPU-bound", steady(6, 9, 2, 4), 0.005, 0);
    both("CPU and GPU alike", steady(7, 7, 2, 7), 0.02, 0);
    both("GPU-bound, 10% jitter", [&](int, int k) { return (k == 0 ? 2 : k == 1 ? 3 : k == 2 ? 1 : 8) * jitter(0.1); }, 0.01, 0.3);
    both("GPU-bound, 30% jitter", [&](int, int k) { return (k == 0 ? 2 : k == 1 ? 3 : k == 2 ? 1 : 8) * jitter(0.3); }, 0.03, 0.2);
    both("a 60 ms hitch every 200", [&](int i, int k) { return k == 3 ? (i % 200 == 0 ? 60.0 : 8.0) : 2.0; }, 0.01, 0.25);
    both("scenes change", [&](int i, int k) { return k == 3 ? (i / 300 % 2 ? 6.0 : 14.0) : k == 1 ? 4.0 : 2.0; }, 0.01, 0.3);
    both("GPU- then CPU-bound", [&](int i, int k) { return k == 3 ? (i / 300 % 2 ? 3.0 : 12.0) : k == 1 ? 6.0 : 2.0; }, 0.01, 0.15);
}
