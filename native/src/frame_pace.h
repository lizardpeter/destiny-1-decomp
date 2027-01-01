#pragma once
// When a frame starts (frame_line.h; tests/frame_pace_test.cpp).
//
// A frame's input is as old as the frame's way is long: the CPU's work, the GPU's, and every wait between. The engine by
// itself starts frames as early as it can, up to five on their way (its game, render and submission stages each hold
// one, the GPU one and one behind it); where one stage is slower than those before it, they wait in line there. So:
//
// - A frame starts so that it is ready right as the GPU gets free for it: when the frames ahead are predicted to be
//   done, less the CPU's usual time. Sooner, it would lie there and its input grow old; later, the GPU would wait.
//   Where the GPU is the slower that makes two frames, one the CPU prepares and one the GPU draws.
// - None starts while one lies ready behind the GPU's, whatever was predicted. One long frame holds back all after it
//   and leaves no line to work off.
// - Where the CPU is the slower, its stages go on overlapping: no frame waits there, so holding any back would cost
//   frames and win nothing.
//
// The predictions follow a real change at once (a heavier view) and leave a hitch out: that says nothing of the next
// frame. This is Forge's pacer (its src/frame_pacer.rs), whose CPU side is one thread; here it is three stages.
#include <algorithm>
#include <cstddef>

namespace d1::frame_latency {

// The last N samples, their median, and the one that a share of them is below.
template <size_t N>
class Window {
public:
    void push(double v) { v_[n_++ % N] = v; }
    double median() const { return below(0.5); }
    double below(double share) const {
        double s[N];
        const size_t n = std::min(n_, N), at = std::min(size_t(share * double(n)), n - 1);
        if (!n) return 0;
        std::copy(v_, v_ + n, s);
        std::nth_element(s, s + at, s + n);
        return s[at];
    }
private:
    double v_[N] = {};
    size_t n_ = 0;
};

// All times in ms on one clock.
class Pace {
public:
    static constexpr double kNever = 1e300;  // (until something finishes)
    static constexpr double kMargin = 0.3;   // sooner than the prediction asks for

    // The CPU took this long for a frame, from its start to where all that is left has to wait for the GPU.
    void prepared(double ms) {
        cpus_.push(ms);
        // Enough for most frames, not for the slowest: that one would have all others lie ready and wait.
        cpu_ = cpus_.below(0.85);
    }
    // The GPU took this long for one, with what the CPU still did for it when the GPU was free.
    void drawn(double ms) {
        gpus_.push(ms);
        if (gpu_ == 0) gpu_ = ms;
        else if (ms > 1.9 * gpus_.median()) return;  // a hitch
        spread_ += (std::min(std::max(ms - gpu_, gpu_ - ms), gpu_ / 2) - spread_) / 8;
        if (std::max(ms - gpu_, gpu_ - ms) > gpu_ / 4) gpu_ = ms;  // another view
        else gpu_ += (ms - gpu_) / 4;
    }
    // When the next frame may start: `on_cpu` are not with the GPU yet, `waiting`: one of them is ready for it, `on_gpu` with it
    // and not done, the oldest since `begun`. A time gone by: now. Asked again whenever one gets further.
    double next(size_t on_cpu, bool waiting, size_t on_gpu, double begun, double now) const {
        if (waiting) return kNever;
        if (gpu_ == 0) return on_cpu + on_gpu > 1 ? kNever : 0;  // (nothing known yet)
        const double current = on_gpu ? std::max(now, begun + gpu_) : now;
        return current + gpu_ * double(on_cpu + (on_gpu ? on_gpu - 1 : 0)) - cpu_ - kMargin - spread_;
    }
    double gpu() const { return gpu_; }

private:
    Window<16> cpus_;
    Window<3> gpus_;
    double spread_ = 0;  // how far the GPU's frames are off their prediction, on average
    double cpu_ = 0, gpu_ = 0;
};

// The time the world has in each frame. A frame's start says when the CPU had room for it, which jumps about: a stage frees
// up early, the next frame is held back. The player sees frames as they are finished, and a world moved by the time
// between starts then goes by the wrong amount in nearly every frame (judder, though the frame rate is fine). So the world goes
// on by the time between finished frames, drawn gently to the clock, which it neither leaves nor overtakes for long.
class WorldClock {
public:
    void finished(double interval) {
        steps_.push(interval);
        if (interval > 2 * steps_.median()) return;  // (a hitch says nothing of the next frame)
        step_ = step_ == 0 ? interval : step_ + (interval - step_) / 8;
    }
    // The world's time in the frame that starts now.
    double at(double start) {
        const double since = std::max(0.0, start - last_);
        last_ = start;
        double step = step_ + (start - time_ - step_) * kPull;
        // Nothing finished yet, or further off than the unevenness of starts: a hitch, a load, a change of rate.
        if (step_ == 0 || step < 0 || std::max(start - time_ - step_, time_ + step_ - start) > kOff * step_) {
            step = start - time_;
            // Ahead of the clock, as after a few quick starts: the world goes at half speed until the clock is there. It stood
            // still for a frame, or for as long as the hitch before had been (B0406).
            const double slow = 0.5 * std::min(step_, since);
            if (step < slow) step = slow;
        }
        return time_ += step;
    }

private:
    static constexpr double kPull = 0.05, kOff = 1.5;
    Window<9> steps_;
    double step_ = 0, time_ = 0, last_ = 0;
};

}  // namespace d1::frame_latency
