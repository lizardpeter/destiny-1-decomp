#pragma once
// The audio output's streams and their mix for the device (native_audio.cpp; tests/pc_audio_test.cpp).
//
// The delay. The game makes sound in frames of 1024 samples and is asked for the next one when the device has less
// than `lead` samples left, so what is queued stays between lead and lead + 1024. lead starts at the device's
// period and a quarter frame. When the output runs dry (a late frame) it grows by a quarter frame; after half a
// minute in which that much was always to spare it shrinks again.
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <vector>

namespace d1::audio {

class Mix {
public:
    static constexpr uint32_t kStep = 256, kMostLead = 4096, kSettle = 48000 * 30;

    void set_period(uint32_t frames) { least_ = std::min(frames + kStep, kMostLead), lead_ = std::max(lead_, least_); }

    int open(uint32_t channels) {
        if (channels != 1 && channels != 2 && channels != 8) return 0;
        streams_.push_back({++last_id_, channels, false, false, {}, 0});
        return last_id_;
    }
    void close(int id) {
        if (Stream* s = find(id)) s->closed = true;
        forget_played();
    }
    void write(int id, const float* samples, uint32_t frames) {
        Stream* s = find(id);
        if (!s || s->closed) return;
        s->samples.erase(s->samples.begin(), s->samples.begin() + ptrdiff_t(s->read)), s->read = 0;
        s->samples.insert(s->samples.end(), samples, samples + size_t(frames) * s->channels);
        s->started = true;
    }

    uint32_t stream_channels(int id) const {
        for (const Stream& s : streams_)
            if (s.id == id) return s.channels;
        return 0;
    }

    // Frames the open stream with the least left still has; no open stream: more than any lead.
    uint32_t queued() const {
        uint32_t least = UINT32_MAX;
        for (const Stream& s : streams_)
            if (!s.closed) least = std::min(least, s.left());
        return least;
    }
    bool wants_more() const { return queued() < lead_; }
    uint32_t lead() const { return lead_; }
    uint32_t dry_runs() const { return dry_runs_; }

    // The next frames for a device with these channels (1, 2, 4: front and back, 6: 5.1, 8: 7.1).
    void take(float* out, uint32_t frames, uint32_t channels) {
        std::memset(out, 0, size_t(frames) * channels * sizeof(float));
        for (Stream& s : streams_) {
            const uint32_t n = std::min(frames, s.left());
            const float* in = s.samples.data() + s.read;
            for (uint32_t i = 0; i < n; ++i) add(out + size_t(i) * channels, channels, in + size_t(i) * s.channels, s.channels);
            s.read += size_t(n) * s.channels;
            if (s.closed || !s.started) continue;
            if (n < frames) {
                s.started = false;  // (one gap counts once, however long)
                ++dry_runs_;
                lead_ = std::min(lead_ + kStep, kMostLead);
                spare_ = UINT32_MAX, settled_ = 0;
            } else {
                spare_ = std::min(spare_, s.left());
            }
        }
        forget_played();
        if ((settled_ += frames) >= kSettle) {
            if (spare_ != UINT32_MAX && spare_ > 2 * kStep && lead_ > least_) lead_ = std::max(lead_ - kStep, least_);
            spare_ = UINT32_MAX, settled_ = 0;
        }
    }

private:
    struct Stream {
        int id;
        uint32_t channels;
        bool closed, started;
        std::vector<float> samples;
        size_t read;
        uint32_t left() const { return uint32_t((samples.size() - read) / channels); }
    };
    Stream* find(int id) {
        for (Stream& s : streams_)
            if (s.id == id) return &s;
        return nullptr;
    }
    void forget_played() {
        streams_.erase(std::remove_if(streams_.begin(), streams_.end(), [](const Stream& s) { return s.closed && !s.left(); }),
                       streams_.end());
    }
    // One frame. A stream the device's layout was chosen for passes as it is; others are placed on the speakers
    // that are there (-3 dB for a channel two speakers share or that joins another).
    static void add(float* out, uint32_t channels, const float* in, uint32_t in_channels) {
        constexpr float k = 0.70710678f;
        if (in_channels == channels) {
            for (uint32_t c = 0; c < channels; ++c) out[c] += in[c];
            return;
        }
        float f[8] = {};
        if (in_channels == 1) f[0] = f[1] = in[0] * k;
        else std::copy(in, in + in_channels, f);
        if (channels == 6) {  // the sides join the back
            for (int c = 0; c < 6; ++c) out[c] += f[c];
            out[4] += f[6] * k, out[5] += f[7] * k;
        } else if (channels == 8) {
            for (int c = 0; c < 8; ++c) out[c] += f[c];
        } else {
            const float left = f[0] + f[2] * k, right = f[1] + f[2] * k;
            const float back_left = f[4] + f[6] * k, back_right = f[5] + f[7] * k;
            if (channels == 4) out[0] += left, out[1] += right, out[2] += back_left, out[3] += back_right;
            else if (channels == 2) out[0] += left + (f[4] + f[6]) * k, out[1] += right + (f[5] + f[7]) * k;
            else out[0] += (left + right + (f[4] + f[5] + f[6] + f[7]) * k) * (in_channels == 1 ? k : 0.5f);
        }
    }

    std::vector<Stream> streams_;
    int last_id_ = 0;
    uint32_t least_ = 480 + kStep, lead_ = 480 + kStep;
    uint32_t spare_ = UINT32_MAX, settled_ = 0, dry_runs_ = 0;
};

}  // namespace d1::audio
