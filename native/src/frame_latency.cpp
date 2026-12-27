#include "frame_latency.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdlib>
#include <deque>
#include <mutex>
#include <thread>
#include <utility>
#include <vector>

#include "../gfx/backend/low_latency.h"
#include "../gfx/render_api.h"
#include "frame_intervals.h"
#include "frame_pace.h"
#include "port.h"
#include "os.h"

namespace d1::frame_latency {
namespace {
using Clock = std::chrono::steady_clock;
struct Started {
    Clock::time_point start;
    uint64_t number;  // from 1
};
struct Submitted {
    Clock::time_point start, ready;  // ready: the GPU could have begun
    uint64_t serial;                 // its last submission
};
struct State {
    std::mutex m;
    std::condition_variable cv;
    std::deque<Started> frames;            // started, not submitted
    uint64_t number = 0;                   // the last started
    std::deque<Submitted> gpu;                 // submitted, not finished
    bool finishing = false;                // the watching thread waits for one it took from gpu
    size_t most_frames = 0;
    Clock::time_point ready{};             // the frame being handed over: ready since
    std::deque<Clock::time_point> handed;  // the same, of frames in the GPU queue
    std::atomic<double> interval{0};  // ms between frame starts
    std::mutex history_m;
    FrameHistory history;  // (times since zero)
    const Clock::time_point zero = Clock::now();
};
State& state() {  // (never destroyed: its thread runs until the process ends)
    static State& s = *new State;
    return s;
}

void watch() {
    os::set_thread_name("frame delay");
    State& s = state();
    std::vector<double> ms;
    Pace pace;
    // P0178. Reuse recorded timestamps, outside the scheduling and queue locks.
    const bool detailed = std::getenv("D1_NG_STATS") != nullptr;
    IntervalWindow intervals;
    const auto at = [&](Clock::time_point t) { return std::chrono::duration<double, std::milli>(t - s.zero).count(); };
    double before = 0;  // when the GPU finished the last frame
    Clock::time_point reported = Clock::now();
    for (;;) {
        Submitted f;
        {
            std::unique_lock lk(s.m);
            s.cv.wait(lk, [&] { return !s.gpu.empty(); });
            f = s.gpu.front();
            s.gpu.pop_front();
            s.finishing = true;
        }
        const bool done = ng::wait_frame_serial(f.serial);
        const auto now = Clock::now();
        {
            std::lock_guard lk(s.m);
            s.finishing = false;
        }
        if (!done) {
            intervals.gap();
            continue;
        }
        if (detailed) intervals.add(at(f.start), at(f.ready));
        pace.finished(at(f.ready), before, at(now));
        before = at(now);
        s.interval = pace.interval();
        ms.push_back(std::chrono::duration<double, std::milli>(now - f.start).count());
        {
            std::lock_guard lk(s.history_m);
            s.history.add({at(now), ms.back(), pace.gpu()});
        }
        const double secs = std::chrono::duration<double>(now - reported).count();
        if (secs < 15.0) continue;
        size_t most;
        {
            std::lock_guard lk(s.m);
            most = std::exchange(s.most_frames, 0);
        }
        std::sort(ms.begin(), ms.end());
        double sum = 0;
        for (double v : ms) sum += v;
        log("frame delay: %.1f ms on average from a frame's start (its input) to the GPU finishing it, %.1f ms at worst "
            "1 in 100; %.1f ms between frames, %.1f ms of it the GPU's, up to %zu frames at once",
            sum / double(ms.size()), ms[(ms.size() - 1) * 99 / 100], secs * 1000.0 / double(ms.size()), pace.gpu(), most);
        if (detailed) {
            const auto window = intervals.take();
            const auto& a = window.starts;
            const auto& b = window.ready;
            log("frame starts: %zu intervals, %.2f fps, mean %.3f ms, p50 %.3f ms, p95 %.3f ms, p99 %.3f ms",
                a.count, window.fps(), a.mean, a.p50, a.p95, a.p99);
            log("frame start to first ready: %zu frames, mean %.3f ms, p50 %.3f ms, p95 %.3f ms, p99 %.3f ms",
                b.count, b.mean, b.p50, b.p95, b.p99);
        }
        ms.clear();
        reported = now;
    }
}
}  // namespace

bool start() {
    State& s = state();
    const bool held = nb::low_latency().start(++s.number);
    std::lock_guard lk(s.m);
    // (a start without a flip, as while loading, would be counted for every later frame)
    if (s.frames.size() >= 8) s.frames.clear();
    s.frames.push_back({Clock::now(), s.number});
    s.most_frames = std::max(s.most_frames, s.frames.size() + s.gpu.size());
    return held;
}

int64_t next_start(int64_t last_start_us) {
    if (nb::low_latency().mode() != nb::LowLatency::BuiltIn) return last_start_us;
    State& s = state();
    {
        std::lock_guard lk(s.m);
        if (s.frames.empty() && s.gpu.empty() && !s.finishing) return last_start_us;  // nothing left to wait for
    }
    return last_start_us + int64_t(s.interval.load() * 1000.0);
}

void ready() {
    State& s = state();
    std::lock_guard lk(s.m);
    if (s.ready != Clock::time_point{}) return;
    s.ready = Clock::now();
    if (s.handed.size() < s.frames.size()) nb::low_latency().built(s.frames[s.handed.size()].number);
}

void handed_over() {
    State& s = state();
    std::lock_guard lk(s.m);
    s.handed.push_back(s.ready == Clock::time_point{} ? Clock::now() : s.ready);
    s.ready = {};
}

uint64_t drawing() {
    State& s = state();
    std::lock_guard lk(s.m);
    return s.frames.empty() ? 0 : s.frames.front().number;
}

void submitted() {
    static std::once_flag once;
    std::call_once(once, [] { std::thread(watch).detach(); });
    const uint64_t serial = ng::last_frame_serial();
    State& s = state();
    {
        std::lock_guard lk(s.m);
        // (while booting there are flips without a frame's start: their time goes too, or every later frame would
        // be measured from the one before it)
        if (s.handed.empty()) return;
        const Clock::time_point ready = s.handed.front();
        s.handed.pop_front();
        if (s.frames.empty()) return;
        if (serial) s.gpu.push_back({s.frames.front().start, ready, serial});
        s.frames.pop_front();
    }
    s.cv.notify_one();
}

FrameSummary recent() {
    State& s = state();
    std::lock_guard lk(s.history_m);
    return s.history.summary(std::chrono::duration<double, std::milli>(Clock::now() - s.zero).count());
}

}  // namespace d1::frame_latency
