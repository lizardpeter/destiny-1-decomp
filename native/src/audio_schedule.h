#pragma once
// When the game's mixer makes its next frame of sound (native_audio.cpp; tests/pc_audio_test.cpp).
//
// The delay. A sound the game starts is heard from the front of the next frame, so a frame begun too early makes it late
// twice: it isn't in that frame, and that frame waits in the queue. The device takes a period of samples at a time, at
// even times; so the time at which it will come up short is known as soon as a frame is queued, and the next one is begun
// just early enough for that: what the slowest mix of late took, and a margin. When the output runs dry the margin
// grows; after half a minute in which so much was always to spare it shrinks again.
#include <algorithm>
#include <cstdint>

namespace d1::audio {

class Schedule {  // (times in ms, of any clock)
public:
    static constexpr double kLeastMargin = 3, kStep = 16 / 3., kMostMargin = 80, kSettle = 30000, kSlowestMix = 60;

    explicit Schedule(uint32_t frame) : frame_(frame), fade_(1 - 0.0005 * frame / 1024) {}  // the samples of one mix

    // A device was opened at `now`. Until it takes its first samples, which can be a while, one frame waits for it.
    void set_device(double now, uint32_t period, uint32_t rate) {
        period_ = std::max(period, 1u), rate_ = rate / 1000., known_ = mixing_ = false, spare_ = kNone, last_ = settled_ = now;
    }

    // The device took frames. Its even times are told from the takes: one can be late, never early.
    void taken(double now, uint32_t frames) {
        const double due = last_ + frames / rate_, late = now - due;
        if (!known_ || late > 4 * length() || late < -4 * length()) last_ = now;
        else last_ = due + (late > 0 ? late * 0.05 : late);
        known_ = true;
    }
    // When the next mix is to begin, with so many frames queued. (A period longer than a mix's frame can take several:
    // one of them may be the slowest, not all.)
    double begin_at(uint32_t queued) const {
        if (!known_) return queued < period_ ? last_ : last_ + kNotYet;
        return short_at(queued) - slowest_ - usual_ * (mixes(queued) - 1) - margin_;
    }
    void begun(double now, uint32_t queued) { begun_ = now, needed_ = short_at(queued), mixing_ = true; }
    void done(double now) {
        if (!mixing_) return;
        mixing_ = false;
        // (half in 30 s. Longer than kSlowestMix isn't a mix but a thread held up, by a sleeping PC for one: to begin that
        // much earlier from then on would queue as much sound.)
        const double took = std::min(now - begun_, kSlowestMix);
        slowest_ = std::max(took, slowest_ * fade_), usual_ += (took - usual_) * 0.05;
        spare_ = std::min(spare_, needed_ - now);
        if (now - settled_ < kSettle) return;
        if (spare_ != kNone && spare_ > kStep + kLeastMargin / 2) margin_ = std::max(margin_ - kStep, kLeastMargin);
        spare_ = kNone, settled_ = now;
    }
    void ran_dry(double now) { margin_ = std::min(margin_ + kStep, kMostMargin), spare_ = kNone, settled_ = now; }
    double budget() const { return slowest_ + margin_; }

private:
    static constexpr double kNone = 1e9, kNotYet = 1000;
    double length() const { return period_ / rate_; }
    double short_at(uint32_t queued) const { return last_ + (queued / period_ + 1) * length(); }
    // The mixes it takes until the device's next period that isn't there yet is whole.
    uint32_t mixes(uint32_t queued) const { return (period_ - queued % period_ + frame_ - 1) / frame_; }
    uint32_t period_ = 480, frame_;
    double fade_, rate_ = 48, last_ = 0, margin_ = kLeastMargin, slowest_ = 2, usual_ = 1, begun_ = 0, needed_ = 0, spare_ = kNone, settled_ = 0;
    bool known_ = false, mixing_ = false;
};

// The samples a device's own buffer is kept at: two periods at first. One would do, were the device's thread never late; so
// once it has been punctual for ten seconds a period is left out, down to one (never under 5 ms), which nobody hears. A wake
// that then comes too late adds one again, for good.
class DeviceBuffer {
public:
    // room: the buffer's size. steady: the device takes whole periods (no converter of Windows' between).
    void set(uint32_t period, uint32_t room, bool steady, uint32_t rate = 48000) {
        period_ = std::max(period, 1u), room_ = room;
        least_ = std::max((rate / 200 + period_ - 1) / period_, steady ? 1u : 2u) * period_;
        keep_ = std::min(room, std::max(least_, 2 * period_));
        settling_ = true, calm_ = 0, wakes_ = 0;
    }
    uint32_t keep() const { return keep_; }
    enum Change { kNone, kLess, kMore };
    // The device's thread woke, elapsed ms after it last did, and found held samples left.
    Change woke(double elapsed, double rate_ms, uint32_t held) {
        if (elapsed > 200) return calm_ = 0, wakes_ = 0, kNone;  // (it stood still, or has just begun)
        if (++wakes_ < 8) return kNone;
        const double length = period_ / rate_ms;
        // held >= keep: woken before the device took its period, so the next one may be missed
        const bool late = elapsed > length * 1.3 || held >= keep_, missed = elapsed > keep_ / rate_ms + length * 0.5 || held >= keep_;
        if (missed && keep_ < std::min(room_, 4 * period_)) {
            keep_ = std::min(keep_ + period_, room_), settling_ = false, wakes_ = 0;
            return kMore;
        }
        calm_ = late ? 0 : calm_ + elapsed;
        if (!settling_ || calm_ < 10000 || keep_ < least_ + period_) return kNone;
        keep_ -= period_, calm_ = 0, wakes_ = 0;
        return kLess;
    }

private:
    uint32_t period_ = 480, room_ = 960, least_ = 480, keep_ = 960, wakes_ = 0;
    double calm_ = 0;
    bool settling_ = true;
};

}  // namespace d1::audio
