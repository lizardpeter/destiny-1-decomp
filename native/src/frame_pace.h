#pragma once
// When to start the next frame so that it doesn't wait for the GPU (frame_latency.cpp; tests/frame_pace_test.cpp).
//
// The engine works on up to four frames at once (game, render, submission, GPU). When the GPU is the slowest of
// them, frames started as early as possible only wait in line, and the input each was made from grows old there.
// Two times measured on every finished frame say how early it was: what the GPU spent on it, and how long it had
// lain ready before the GPU got to it. The next frame starts one GPU frame after the last, later by a part of what
// that wait exceeds a small reserve, sooner when it was less. The GPU time is measured, not taken from the frame
// rate, so holding frames back can't lower it; when something else is the slowest, nothing is held back.
#include <algorithm>
#include <cstddef>

namespace d1::frame_latency {

class Pace {
public:
    // A frame the GPU finished: when it was first given work for it, when it finished the one before and this one
    // (ms on any one clock).
    void finished(double given, double before, double done) {
        gpu_[n_++ % kFrames] = std::max(0.0, done - std::max(before, given));
        waited_ = std::max(0.0, before - given);
    }
    // The least time between two frames' starts (ms); 0: no reason to wait.
    double interval() const {
        if (n_ < kFrames) return 0;
        const double g = gpu();
        return std::clamp(g + kGain * (waited_ - reserve(g)), 0.5 * g, 1.25 * g);
    }
    double gpu() const {  // the median, so that one long frame changes nothing
        double v[kFrames];
        std::copy(gpu_, gpu_ + kFrames, v);
        std::nth_element(v, v + kFrames / 2, v + kFrames);
        return v[kFrames / 2];
    }
    double waited() const { return waited_; }
    static double reserve(double gpu) { return 0.5 + 0.1 * gpu; }

private:
    static constexpr size_t kFrames = 9;
    static constexpr double kGain = 0.2;
    double gpu_[kFrames] = {}, waited_ = 0;
    size_t n_ = 0;
};

}  // namespace d1::frame_latency
