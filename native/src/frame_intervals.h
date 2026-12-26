// Optional CPU timing on the frame watcher. No collection on the game or render threads.
#pragma once

#include <algorithm>
#include <cstddef>
#include <numeric>
#include <vector>

namespace d1::frame_latency {

struct Distribution {
    size_t count = 0;
    double mean = 0, p50 = 0, p95 = 0, p99 = 0;  // milliseconds
};

struct Intervals {
    Distribution starts, ready;
    double fps() const { return starts.mean > 0 ? 1000.0 / starts.mean : 0.0; }
};

class IntervalWindow {
public:
    void add(double start, double ready) {
        if (have_start_ && start > previous_) intervals_.push_back(start - previous_);
        previous_ = start;
        have_start_ = true;
        if (ready >= start) preparation_.push_back(ready - start);
    }

    void gap() { have_start_ = false; }

    // Keep the last start so the interval spanning two reports is included exactly once.
    Intervals take() { return {consume(intervals_), consume(preparation_)}; }

private:
    static Distribution consume(std::vector<double>& samples) {
        const size_t n = samples.size();
        if (!n) return {};
        std::sort(samples.begin(), samples.end());
        const auto rank = [&](size_t percent) { return samples[(n * percent + 99) / 100 - 1]; };
        Distribution d{n, std::accumulate(samples.begin(), samples.end(), 0.0) / double(n), rank(50), rank(95), rank(99)};
        samples.clear();
        return d;
    }
    std::vector<double> intervals_, preparation_;
    double previous_ = 0;
    bool have_start_ = false;
};

}  // namespace d1::frame_latency
