// The window's images on their way through frames: taken from the display ahead of the frames that will draw into them, so
// that the engine's own passes render straight into the window. The presenting thread takes, shows and gives back; a frame's
// start asks for one (all under the renderer's lock but the driver's calls, which are the presenting thread's alone).
#pragma once
#include <array>
#include <cstdint>
#include <deque>
#include <optional>
#include <vector>

namespace d1::nb {

class WindowFrames {
public:
    static constexpr uint32_t kDisplays = 3;  // the engine's display buffers: a frame each, in turn
    static constexpr uint32_t kAhead = 2;     // frames that can begin before the one before them is shown
    struct Frame {
        uint32_t image;   // the swapchain's
        uint32_t ticket;  // the acquire semaphore its first use waits on
    };

    void reset(uint32_t tickets) { tickets_.assign(tickets, {}), ahead_.clear(), drawn_ = {}; }
    // A semaphore to acquire with: one whose image was shown, and no wait is pending on (done: the submissions the GPU
    // finished). kNone: none.
    static constexpr uint32_t kNone = UINT32_MAX;
    uint32_t ticket(uint64_t done) {
        for (uint32_t i = 0; i < tickets_.size(); ++i)
            if (!tickets_[i].held && tickets_[i].waited <= done) return tickets_[i].held = true, i;
        return kNone;
    }
    void waited(uint32_t ticket, uint64_t submission) { tickets_[ticket].waited = submission; }
    void over(uint32_t ticket) { tickets_[ticket].held = false; }  // (its image is shown, or nothing was acquired with it)
    uint64_t oldest_wait() const {  // (the submission to wait for when no ticket is free; 0: none is pending)
        uint64_t n = 0;
        for (const Ticket& t : tickets_)
            if (!t.held && (!n || t.waited < n)) n = t.waited;
        return n;
    }

    void acquired(Frame f) { ahead_.push_back(f); }
    bool wants_more() const { return ahead_.size() < kAhead; }
    std::optional<Frame> next() {
        if (ahead_.empty()) return {};
        const Frame f = ahead_.front();
        return ahead_.pop_front(), f;
    }
    // The frame of display buffer `display` renders into the window's image f; ends: no more.
    void draws(uint32_t display, Frame f) { drawn_[display] = f; }
    std::optional<Frame> drawn(uint32_t display) const { return display < kDisplays ? drawn_[display] : std::nullopt; }
    void ends(uint32_t display) { drawn_[display].reset(); }
    bool any_drawn() const {  // (recorded lists name the window's images: the swapchain stays)
        for (const auto& d : drawn_)
            if (d) return true;
        return false;
    }

private:
    struct Ticket { uint64_t waited = 0; bool held = false; };
    std::vector<Ticket> tickets_;
    std::deque<Frame> ahead_;
    std::array<std::optional<Frame>, kDisplays> drawn_{};
};

}  // namespace d1::nb
