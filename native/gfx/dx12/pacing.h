#pragma once
#include "../../src/frame_pace.h"
#include "../../src/frame_stats.h"
#include <array>
#include <atomic>
#include <cstdint>
#include <mutex>

namespace d1::dx12 {
void set_pacing(bool enabled);
// Pair input and ready times on the submit thread. Carry them with the
// exact fence so even a completion during Present cannot lose a sample.
class Pacing {
public:
    struct Sample { uint64_t number; double start, ready; };
    std::atomic<bool> enabled{true};
    void start(double now) {
        std::lock_guard guard(lock);
        if (size == starts.size()) size = 0; // abandoned starts while loading
        starts[(first + size++) % starts.size()] = {++number, now, 0};
    }
    void ready(double now) {
        std::lock_guard guard(lock);
        if (size && !starts[first].ready) starts[first].ready = now;
    }
    uint64_t drawing() {
        std::lock_guard guard(lock);
        return size ? starts[first].number : 0;
    }
    Sample submit(double now) {
        std::lock_guard guard(lock);
        if (!size) return {};
        auto sample = starts[first];
        first = (first + 1) % starts.size();
        --size;
        ++inflight;
        if (!sample.ready) sample.ready = now;
        return sample;
    }
    void finish(Sample sample, double now) {
        if (!sample.number) return;
        std::lock_guard guard(lock);
        --inflight;
        pace.finished(sample.ready, last, now);
        last = now;
        interval = int64_t(pace.interval() * 1000.0);
        history.add({now, now - sample.start, pace.gpu()});
    }
    int64_t next(int64_t last_start) {
        if (!enabled.load(std::memory_order_relaxed)) return last_start;
        std::lock_guard guard(lock);
        return last_start + ((size || inflight) ? interval : 0);
    }
    FrameSummary recent(double now) {
        std::lock_guard guard(lock);
        return history.summary(now);
    }
private:
    std::mutex lock;
    frame_latency::Pace pace;
    FrameHistory history;
    std::array<Sample, 8> starts{};
    size_t first = 0, size = 0, inflight = 0;
    uint64_t number = 0;
    int64_t interval = 0;
    double last = 0;
};
}
