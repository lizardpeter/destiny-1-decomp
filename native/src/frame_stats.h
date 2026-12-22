// The last seconds of frames, as the stats overlay shows them: how often, how even, and how long from a frame's start
// (its input) to the GPU finishing it.
#pragma once
#include <algorithm>
#include <cstddef>
#include <deque>
#include <vector>

namespace d1 {
struct FrameSample {
    double at;     // ms: when the GPU finished it
    double delay;  // ms from its start to that
    double gpu;    // ms the GPU needs for a frame
};
struct FrameSummary {
    double fps = 0, frame = 0, worst = 0;  // of the last second; worst: 1 in 100 of the last five takes longer
    double delay = 0, gpu = 0;
    std::vector<float> times;  // ms between frames, the newest last
    bool any = false;          // false: no frame in the last two seconds
};
class FrameHistory {
public:
    static constexpr double kKeep = 5000;
    static constexpr size_t kTimes = 200;
    void add(const FrameSample& s) {
        samples_.push_back(s);
        while (samples_.size() > 2 && s.at - samples_[1].at > kKeep) samples_.pop_front();
    }
    FrameSummary summary(double now) const {
        FrameSummary r;
        const size_t n = samples_.size();
        if (n < 2 || now - samples_.back().at > 2000) return r;
        r.any = true;
        size_t first = n - 2;  // (the last second's frames, at least two)
        while (first > 0 && samples_.back().at - samples_[first - 1].at <= 1000) --first;
        const double span = samples_.back().at - samples_[first].at;
        const auto frames = double(n - 1 - first);
        r.frame = span / frames, r.fps = span > 0 ? 1000 * frames / span : 0;
        for (size_t i = first + 1; i < n; ++i) r.delay += samples_[i].delay / frames;
        r.gpu = samples_.back().gpu;
        std::vector<double> times;
        for (size_t i = 1; i < n; ++i) times.push_back(samples_[i].at - samples_[i - 1].at);
        for (size_t i = times.size() > kTimes ? times.size() - kTimes : 0; i < times.size(); ++i) r.times.push_back(float(times[i]));
        std::sort(times.begin(), times.end());
        r.worst = times[(times.size() - 1) * 99 / 100];
        return r;
    }

private:
    std::deque<FrameSample> samples_;
};
}  // namespace d1
