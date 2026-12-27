// Notices over the shown frame: a finished picture each, that slides in at the top right of the window, stays and slides
// out. Whoever has one posts it (any thread); the presenter asks what to show (DisplayOutput). With none, nothing is done.
// A panel stays in the corner until it is taken away, with the notices under it.
#pragma once
#include <algorithm>
#include <chrono>
#include <cstdint>
#include <deque>
#include <memory>
#include <mutex>
#include <vector>

namespace d1::ng {
struct Notice {
    uint32_t w = 0, h = 0;                // its size, in pixels of a window 1920 by 1080
    uint32_t pixels_w = 0, pixels_h = 0;  // the picture's: best the size it is shown at (notice_scale)
    std::vector<uint8_t> rgba;
};
class Notices {
public:
    using Clock = std::chrono::steady_clock;
    static constexpr float kSlide = 0.25f, kStay = 5.0f;
    struct Shown {
        std::shared_ptr<const Notice> notice;  // null: none
        float part = 0;                        // how far in it is, 0..1
    };
    void post(std::shared_ptr<const Notice> n) {
        std::lock_guard l(lock_);
        waiting_.push_back(std::move(n));
    }
    // The panel, replaced as a whole; null: none.
    void panel(std::shared_ptr<const Notice> p) {
        std::lock_guard l(lock_);
        panel_ = std::move(p);
    }
    std::shared_ptr<const Notice> panel() {
        std::lock_guard l(lock_);
        return panel_;
    }
    // The sheet: a picture in the middle of the window, over everything (the settings panel).
    void sheet(std::shared_ptr<const Notice> s) {
        std::lock_guard l(lock_);
        sheet_ = std::move(s);
    }
    std::shared_ptr<const Notice> sheet() {
        std::lock_guard l(lock_);
        return sheet_;
    }
    Shown now(Clock::time_point t) {
        std::lock_guard l(lock_);
        if (waiting_.empty()) return {};
        if (!started_) since_ = t, started_ = true;
        const float s = std::chrono::duration<float>(t - since_).count(), end = kStay + 2 * kSlide;
        if (s >= end) {
            waiting_.pop_front();
            started_ = !waiting_.empty(), since_ = t;
            return waiting_.empty() ? Shown{} : Shown{waiting_.front(), 0};
        }
        return {waiting_.front(), std::clamp(std::min(s, end - s) / kSlide, 0.0f, 1.0f)};
    }

private:
    std::mutex lock_;
    std::deque<std::shared_ptr<const Notice>> waiting_;  // the first is shown
    std::shared_ptr<const Notice> panel_, sheet_;
    Clock::time_point since_{};
    bool started_ = false;
};
inline Notices& notices() {
    static Notices& n = *new Notices;
    return n;
}
// The size of things in a window of ww by wh, to that in one of 1920 by 1080.
inline double notice_scale(uint32_t ww, uint32_t wh) { return std::min(wh / 1080.0, ww / 1280.0); }
// Where a notice goes in a window of ww by wh: its own size by the window's height, a margin from the top right corner,
// moved out to the right by what isn't in yet, `under` (as h) lower. w: what is in the window (0: nothing), full: all of it.
struct NoticePlace {
    int32_t x, y;
    uint32_t w, h, full;
};
inline NoticePlace notice_place(uint32_t w, uint32_t h, float part, uint32_t ww, uint32_t wh, uint32_t under = 0) {
    const double s = notice_scale(ww, wh);
    const auto full = uint32_t(w * s + 0.5), high = uint32_t(h * s + 0.5);
    const auto margin = int32_t(40 * s + 0.5);
    const float eased = 1 - (1 - part) * (1 - part);
    const int32_t x = int32_t(ww) - int32_t(float(int32_t(full) + margin) * eased + 0.5f);
    if (!full || !high || x >= int32_t(ww)) return {0, 0, 0, 0, full};
    const auto y = int32_t(under * s + 0.5) + margin;
    if (y + int32_t(high) > int32_t(wh)) return {0, 0, 0, 0, full};
    return {x, y, std::min(full, uint32_t(int32_t(ww) - x)), high, full};
}
// Where the sheet goes: the middle, its own size by the window's, smaller where that doesn't fit.
inline NoticePlace sheet_place(uint32_t w, uint32_t h, uint32_t ww, uint32_t wh) {
    if (!w || !h || !ww || !wh) return {0, 0, 0, 0, 0};
    const double s = std::min({notice_scale(ww, wh), 0.96 * ww / w, 0.96 * wh / h});
    const auto full = uint32_t(w * s + 0.5), high = uint32_t(h * s + 0.5);
    return {int32_t(ww - full) / 2, int32_t(wh - high) / 2, full, high, full};
}
}  // namespace d1::ng
