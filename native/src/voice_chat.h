#pragma once
// Voice chat's sound: the microphone's samples made into the engine's voice frames (Opus) and another player's frames
// made into samples again, played smoothly however they arrive (native_voice.cpp; tests/voice_test.cpp).
//
// 48 kHz mono, 64 kbit/s, in frames of 10 ms: the whole band. Silence isn't sent.
#include <opus.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <deque>
#include <vector>

#include "voice_numbers.h"
#include "voice_queue.h"

namespace d1::voice {

constexpr int kRate = 48000, kFrameSamples = kRate / 100, kBitRate = 64000;
constexpr size_t kMostWaiting = 30;  // frames, for a tick that comes late; older ones are dropped

// The microphone's side.
class Speaking {
public:
    Speaking() {
        int error = 0;
        encoder_ = opus_encoder_create(kRate, 1, OPUS_APPLICATION_AUDIO, &error);
        if (!encoder_) return;
        opus_encoder_ctl(encoder_, OPUS_SET_BITRATE(kBitRate));
        opus_encoder_ctl(encoder_, OPUS_SET_COMPLEXITY(10));
        opus_encoder_ctl(encoder_, OPUS_SET_DTX(1));
    }
    ~Speaking() {
        if (encoder_) opus_encoder_destroy(encoder_);
    }
    Speaking(const Speaking&) = delete;
    Speaking& operator=(const Speaking&) = delete;

    void add(const float* samples, uint32_t n) {
        while (encoder_ && n) {
            const uint32_t some = std::min<uint32_t>(n, kFrameSamples - held_);
            for (uint32_t i = 0; i < some; ++i) frame_[held_ + i] = std::isfinite(samples[i]) ? std::clamp(samples[i], -1.f, 1.f) : 0;
            samples += some, n -= some, held_ += some;
            if (held_ < uint32_t(kFrameSamples)) return;
            held_ = 0;
            Coded f;
            f.size = opus_encode_float(encoder_, frame_, kFrameSamples, f.bytes, kFrameBytes);
            if (f.size <= 2) continue;  // silence (or an error)
            if (waiting_.size() == kMostWaiting) waiting_.pop_front();
            waiting_.push_back(f);
        }
    }
    void set_rate(int bits) {
        if (encoder_) opus_encoder_ctl(encoder_, OPUS_SET_BITRATE(bits));
    }
    bool waiting() const { return !waiting_.empty(); }
    // The next frame's bytes, at most kFrameBytes; 0: none.
    uint32_t next(uint8_t* out) {
        if (waiting_.empty()) return 0;
        const Coded f = waiting_.front();
        waiting_.pop_front();
        std::memcpy(out, f.bytes, size_t(f.size));
        return uint32_t(f.size);
    }
    // What is half said is forgotten.
    void stop() {
        held_ = 0;
        if (encoder_) opus_encoder_ctl(encoder_, OPUS_RESET_STATE);
    }

private:
    struct Coded {
        int size;
        uint8_t bytes[kFrameBytes];
    };
    OpusEncoder* encoder_ = nullptr;
    float frame_[kFrameSamples];
    uint32_t held_ = 0;
    std::deque<Coded> waiting_;
};

// The bit rate a connection takes: down a step when frames wait too long for their packets (those that wait 300 ms are
// lost), up again when they haven't for a while.
class Rate {
public:
    static constexpr int kLeast = 16000;
    // waited: how long the oldest frame has waited, each tick. Returns whether the rate is another.
    bool tick(double waited, double now_ms) {
        if (waited > 150) {
            calm_since_ = now_ms;
            if (now_ms - changed_ < 400 || rate_ == kLeast) return false;
            return changed_ = now_ms, rate_ = std::max(rate_ * 2 / 3, kLeast), true;
        }
        if (waited > 110) calm_since_ = now_ms;
        if (rate_ == kBitRate || now_ms - calm_since_ < 5000) return false;
        return calm_since_ = changed_ = now_ms, rate_ = std::min(rate_ * 5 / 4, kBitRate), true;
    }
    int bits() const { return rate_; }

private:
    int rate_ = kBitRate;
    double changed_ = -1e9, calm_since_ = -1e9;
};

// Samples that come in bursts (the network's ticks) and are taken evenly. Playing starts when as much waits as the
// widest pause between two bursts lately, so none is heard; what is always to spare is cut again.
class Playout {
public:
    void add(const float* samples, uint32_t n, double now_ms) {
        const double gap = now_ms - last_added_;
        if (gap < kSpurtMs) widest_ = std::max(widest_ - 0.5, gap);
        last_added_ = now_ms;
        if (!left()) first_waiting_ = now_ms;
        samples_.erase(samples_.begin(), samples_.begin() + ptrdiff_t(read_)), read_ = 0;
        samples_.insert(samples_.end(), samples, samples + n);
        if (left() > kMost) read_ = samples_.size() - kMost;
    }
    // How many of the frames asked for there are: all, or none between two spurts of speech.
    uint32_t take(float* out, uint32_t n, double now_ms) {
        const uint32_t target = uint32_t(delay_ms() * kRate / 1000);
        if (!playing_) {
            if (!left() || (left() < target && now_ms - first_waiting_ < delay_ms())) return 0;
            playing_ = true, least_ = UINT32_MAX, taken_ = 0;
        }
        const uint32_t some = std::min(n, left());
        std::memcpy(out, samples_.data() + read_, some * sizeof *out);
        read_ += some;
        if (some) last_ = out[some - 1];
        if (some < n) {  // the end of a spurt, or a frame that is late
            for (uint32_t i = some; i < n; ++i) out[i] = last_ *= 0.99f;
            playing_ = false, last_ = 0;
            return n;
        }
        least_ = std::min(least_, left());
        if ((taken_ += n) >= uint32_t(kRate)) {
            if (least_ > kSpare) skip(least_ - kSpare / 2);
            least_ = UINT32_MAX, taken_ = 0;
        }
        return n;
    }
    void clear() { *this = Playout{}; }
    double delay_ms() const { return std::clamp(widest_ + 10, 30.0, 200.0); }
    uint32_t left() const { return uint32_t(samples_.size() - read_); }

private:
    static constexpr double kSpurtMs = 250;
    static constexpr uint32_t kMost = kRate / 2, kSpare = kRate * 30 / 1000, kBlend = kRate / 200;
    void skip(uint32_t n) {
        const uint32_t blend = std::min(kBlend, left() - n);
        float* const to = samples_.data() + read_ + n;
        for (uint32_t i = 0; i < blend; ++i) {
            const float k = float(i + 1) / float(blend + 1);
            to[i] = to[i] * k + samples_[read_ + i] * (1 - k);
        }
        read_ += n;
    }
    std::vector<float> samples_;
    size_t read_ = 0;
    bool playing_ = false;
    float last_ = 0;
    double widest_ = 30, last_added_ = -1e9, first_waiting_ = 0;
    uint32_t least_ = UINT32_MAX, taken_ = 0;
};

// Another player's frames to samples.
class Listening {
public:
    ~Listening() {
        if (decoder_) opus_decoder_destroy(decoder_);
    }
    Listening() = default;
    Listening(const Listening&) = delete;
    Listening& operator=(const Listening&) = delete;

    // lost: frames missing before this one; a few are filled in. The samples are good until the next call.
    const std::vector<float>& decode(const uint8_t* frame, uint32_t size, uint32_t lost) {
        samples_.clear();
        int error = 0;
        if (!decoder_) decoder_ = opus_decoder_create(kRate, 1, &error);
        if (!decoder_ || !size) return samples_;
        for (uint32_t i = 0; lost <= 5 && i < lost; ++i) one(nullptr, 0);
        one(frame, size);
        return samples_;
    }
    void reset() {
        if (decoder_) opus_decoder_ctl(decoder_, OPUS_RESET_STATE);
    }

private:
    void one(const uint8_t* frame, uint32_t size) {
        // (as much as a packet may hold: another player's bytes are not to be trusted)
        constexpr int kMost = kRate * 120 / 1000;
        const size_t at = samples_.size();
        const int want = frame ? kMost : kFrameSamples;
        samples_.resize(at + size_t(want));
        const int n = opus_decode_float(decoder_, frame, opus_int32(size), samples_.data() + at, want, 0);
        samples_.resize(at + size_t(std::max(n, 0)));
    }
    OpusDecoder* decoder_ = nullptr;
    std::vector<float> samples_;
};

}  // namespace d1::voice
