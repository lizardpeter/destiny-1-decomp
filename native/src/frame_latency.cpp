#include "frame_latency.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdlib>
#include <deque>
#include <mutex>
#include <thread>
#include <vector>

#include "../gfx/backend/latch_row.h"
#include "../gfx/backend/low_latency.h"
#include "../gfx/render_api.h"
#include "frame_intervals.h"
#include "frame_line.h"
#include "port.h"
#include "os.h"

namespace d1::frame_latency {
namespace {
double now_ms() {
    using namespace std::chrono;
    static const steady_clock::time_point zero = steady_clock::now();
    return duration<double, std::milli>(steady_clock::now() - zero).count();
}
FrameLine& line() {  // (never destroyed: the thread below runs until the process ends)
    static FrameLine& l = *new FrameLine;
    return l;
}
struct Watched {
    FrameLine::Frame frame;
    uint64_t serial;  // its last submission
};
struct Queue {
    std::mutex m;
    std::condition_variable cv;
    std::deque<Watched> frames;  // submitted, not finished
};
Queue& queue() {
    static Queue& q = *new Queue;
    return q;
}

void watch() {
    os::set_thread_name("frame delay");
    std::vector<double> ms;
    // P0178. Reuse recorded timestamps, outside the scheduling and queue locks.
    IntervalWindow intervals;
    double reported = now_ms();
    for (;;) {
        Watched f;
        {
            Queue& q = queue();
            std::unique_lock lk(q.m);
            q.cv.wait(lk, [&] { return !q.frames.empty(); });
            f = q.frames.front();
            q.frames.pop_front();
        }
        const bool done = ng::wait_frame_serial(f.serial);
        const double now = now_ms();
        line().finished(f.frame, now, done);
        if (!done) {
            intervals.gap();
            continue;
        }
        intervals.add(f.frame.start, f.frame.ready);
        ms.push_back(now - f.frame.start);
        const double secs = (now - reported) / 1000;
        if (secs < 15.0) continue;
        std::sort(ms.begin(), ms.end());
        double sum = 0;
        for (double v : ms) sum += v;
        log("frame delay: %.1f ms on average from a frame's start (its input) to the GPU finishing it, %.1f ms at worst "
            "1 in 100; %.1f ms between frames, %.1f ms of it the GPU's, up to %zu frames at once",
            sum / double(ms.size()), ms[(ms.size() - 1) * 99 / 100], secs * 1000.0 / double(ms.size()), line().gpu(), line().take_most());
        const auto parts = line().take_parts();
        log("frame line: each frame lay ready %.1f ms behind the one before it, the GPU waited %.1f ms for one, the last list came %.1f ms after the first",
            parts.waited, parts.idle, parts.rest);
        if (const std::string latch = nb::latch_report(); !latch.empty()) log("%s", latch.c_str());
        {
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

int64_t start() {
    // (the driver's mode may hold the frame back here: it begins after that)
    static std::atomic<uint64_t> number{0};
    const double called = now_ms();
    nb::low_latency().start(++number);
    const double now = now_ms();
    double world = 0;
    line().start(now, &world);
    return int64_t((now - called + world) * 1000);
}

int64_t next_start(int64_t now_us, bool (*stages_empty)()) {
    // (under a driver's mode too: that one sees only what lies in its own queue, where this engine never has more than one
    // frame; it knows nothing of the engine's three stages before it)
    if (nb::low_latency().mode() == nb::LowLatency::Off) return now_us;
    return now_us + int64_t(line().wait(now_ms, stages_empty(), 4) * 1000);
}

void ready() {
    if (const uint64_t n = line().ready(now_ms())) nb::low_latency().built(n);
}

void handed_over() { line().handed(now_ms()); }

uint64_t drawing() { return line().next_drawn(); }

void submitted() {
    static std::once_flag once;
    std::call_once(once, [] { std::thread(watch).detach(); });
    const uint64_t serial = ng::last_frame_serial();
    const FrameLine::Frame f = line().submitted(serial != 0);
    if (!f.number) return;
    Queue& q = queue();
    {
        std::lock_guard lk(q.m);
        q.frames.push_back({f, serial});
    }
    q.cv.notify_one();
}

FrameSummary recent() { return line().recent(now_ms()); }

}  // namespace d1::frame_latency
