#pragma once
// The player's voice frames on their way to the other players: each waits until every machine it is for has been sent it,
// or is too old to be worth hearing.
#include <cstdint>
#include <cstring>
#include <deque>

namespace d1::voice {

constexpr uint32_t kFrameBytes = 200;  // the most a frame may have

struct Frame {
    uint32_t to;  // a bit for each player slot
    uint16_t number, size;
    uint8_t source, flag;
    double since;
    uint8_t bytes[kFrameBytes];
};

class Queue {
public:
    static constexpr double kOldMs = 300;
    void add(const Frame& f) {
        if (f.to) frames_.push_back(f);
    }
    bool waiting(uint32_t slot, double now) {
        drop_old(now);
        for (const Frame& f : frames_)
            if (f.to >> slot & 1) return true;
        return false;
    }
    // Gives `write` each frame for a slot in order; it says whether the frame went (no: there is no room for it).
    template <class Write>
    void send(uint32_t slot, double now, Write&& write) {
        drop_old(now);
        for (Frame& f : frames_) {
            if (!(f.to >> slot & 1)) continue;
            if (!write(static_cast<const Frame&>(f))) break;
            f.to &= ~(1u << slot);
        }
        std::erase_if(frames_, [](const Frame& f) { return !f.to; });
    }
    // How long the oldest has waited, in ms; 0: none waits.
    double oldest(double now) {
        drop_old(now);
        return frames_.empty() ? 0 : now - frames_.front().since;
    }
    void clear() { frames_.clear(); }

private:
    void drop_old(double now) {
        while (!frames_.empty() && now - frames_.front().since > kOldMs) frames_.pop_front();
    }
    std::deque<Frame> frames_;
};

}  // namespace d1::voice
