#pragma once
// Every frame's way from its start (just before the game reads the input for it) to the GPU finishing it, and when the
// next may start (frame_pace.h). Both renderers keep one: frame_latency.cpp (Vulkan) and gfx/dx12/display.cpp.
// All times in ms on one clock.
#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <mutex>
#include <utility>

#include "frame_pace.h"
#include "frame_stats.h"

namespace d1::frame_latency {

class FrameLine {
public:
    struct Frame {
        uint64_t number = 0;           // from 1; 0: none
        double start = 0, ready = 0;   // ready: the GPU could have begun
        double all = 0;                // its last list was with the queue
    };
    // `world`: how far the world's time in this frame is from `now` (WorldClock).
    uint64_t start(double now, double* world = nullptr) {
        std::lock_guard lk(m_);
        const double at = clock_.at(now);
        if (world) *world = at - now;
        // (starts without a flip, as while loading, when the engine never got to say that its stages are empty)
        if (started_.size() >= 8) {
            started_.clear(), ready_ours_ = false;
            for (Handed& h : handed_) h.ours = false;
        }
        started_.push_back({++number_, now});
        most_ = std::max(most_, started_.size() + drawing_.size());
        return number_;
    }
    // The engine has work of a frame ready for the GPU (the first call for a frame counts). Its number; 0: none new.
    uint64_t ready(double now) {
        std::lock_guard lk(m_);
        if (ready_) return 0;
        const size_t before = ours();
        ready_ = now, ready_ours_ = before < started_.size();
        changed_.notify_all();
        return ready_ours_ ? started_[before].number : 0;
    }
    // ... and queued its flip: the GPU is free for it. From here on it counts as the GPU's: what is left of the CPU's work,
    // and any wait inside the driver, keep the GPU from the next one just the same.
    void handed(double now) {
        std::lock_guard lk(m_);
        if (!ready_) ready_ = now, ready_ours_ = ours() < started_.size();
        handed_.push_back({ready_, now, ready_ours_});
        ready_ = 0;
    }
    // The number of the oldest started frame, whose lists the GPU gets now (0: none).
    uint64_t next_drawn() {
        std::lock_guard lk(m_);
        return started_.empty() || (!handed_.empty() && !handed_.front().ours) ? 0 : started_.front().number;
    }
    // The GPU has the oldest started frame, all of it (counted: finished() will follow).
    Frame submitted(bool counted = true) {
        std::lock_guard lk(m_);
        if (handed_.empty()) return {};
        const Handed h = handed_.front();
        handed_.pop_front();
        changed_.notify_all();
        if (!h.ours) return {};
        Frame f = started_.front();
        started_.pop_front();
        f.ready = h.ready, f.all = h.all;
        if (!counted) return {};
        // (its later lists are still made while the GPU draws the first ones: they have to come before it runs out)
        pace_.prepared(std::max(f.ready - f.start, h.all - f.start - kCovered * pace_.gpu()));
        drawing_.push_back(f);
        return f;
    }
    // It finished the frame (counted: at `now`; else nobody knows when).
    void finished(const Frame& f, double now, bool counted = true) {
        if (!f.number) return;
        std::lock_guard lk(m_);
        while (!drawing_.empty() && drawing_.front().number <= f.number) drawing_.pop_front();
        changed_.notify_all();
        if (!counted) return;
        pace_.drawn(std::max(0.0, now - std::max(done_, f.ready)));
        if (done_ > 0) {
            clock_.finished(now - done_);
            ++parts_.frames, parts_.waited += std::max(0.0, done_ - f.ready), parts_.idle += std::max(0.0, f.ready - done_);
            parts_.rest += std::max(0.0, f.all - std::max(done_, f.ready));
        }
        done_ = now;
        history_.add({now, now - f.start, pace_.gpu()});
    }
    // How long until the next frame may start; 0: now. stages_empty: the engine's stages are done with every frame it
    // started. While only another frame's progress can tell, waits for that here, up to `patience`.
    template <class Clock>
    double wait(Clock clock, bool stages_empty, double patience) {
        std::unique_lock lk(m_);
        if (stages_empty && !ready_ && started_.size() > ours()) started_.resize(ours());  // (it drew nothing)
        const double first = clock();
        for (;;) {
            const double now = clock();
            size_t on_gpu = drawing_.size() + handed_.size(), on_cpu = started_.size() - ours();
            double begun = std::max(done_, !drawing_.empty() ? drawing_.front().ready : !handed_.empty() ? handed_.front().ready : 0);
            bool waiting = ready_ != 0;
            if (waiting && !on_gpu) {  // (nothing keeps the GPU from it: as good as there, even if its flip never comes)
                waiting = false, on_gpu = 1, begun = std::max(done_, ready_);
                if (ready_ours_ && on_cpu) --on_cpu;
            }
            const double due = pace_.next(on_cpu, waiting, on_gpu, begun, now);
            if (due < Pace::kNever) return std::max(0.0, due - now);
            const double left = first + patience - now;
            if (left <= 0) return 0.1;
            changed_.wait_for(lk, std::chrono::duration<double, std::milli>(left));
        }
    }
    double gpu() {
        std::lock_guard lk(m_);
        return pace_.gpu();
    }
    FrameSummary recent(double now) {
        std::lock_guard lk(m_);
        return history_.summary(now);
    }
    // Where the frames finished since the last call were held up, in ms a frame.
    struct Parts {
        size_t frames = 0;
        double waited = 0;  // ready, behind the frame before on the GPU
        double idle = 0;    // the GPU had nothing to do before it was ready
        double rest = 0;    // from the GPU's start with it until its last list was there
    };
    Parts take_parts() {
        std::lock_guard lk(m_);
        Parts p = std::exchange(parts_, {});
        const double n = double(std::max<size_t>(p.frames, 1));
        p.waited /= n, p.idle /= n, p.rest /= n;
        return p;
    }
    size_t take_most() {  // the most frames on their way at once since the last call
        std::lock_guard lk(m_);
        return std::exchange(most_, 0);
    }

private:
    // While booting the engine flips without having started a frame: such a flip is nobody's, and must not be taken for
    // the frame that starts next.
    struct Handed { double ready, all; bool ours; };  // (its first list ready, its last with the queue)
    static constexpr double kCovered = 0.7;  // of the GPU's time for a frame: what is left when the last list has to be there
    size_t ours() const { return size_t(std::count_if(handed_.begin(), handed_.end(), [](const Handed& h) { return h.ours; })); }

    std::mutex m_;
    std::condition_variable changed_;
    std::deque<Frame> started_, drawing_;  // not with the GPU yet; with it, not finished
    std::deque<Handed> handed_;            // flips with the queue's thread, and when they were ready
    double ready_ = 0;                     // the one after them: ready since (0: not)
    bool ready_ours_ = false;
    double done_ = 0;                      // when the GPU finished the last one
    uint64_t number_ = 0;
    size_t most_ = 0;
    Parts parts_;
    Pace pace_;
    WorldClock clock_;
    FrameHistory history_;
};

}  // namespace d1::frame_latency
