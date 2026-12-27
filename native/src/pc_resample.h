#pragma once
// The game's 48 kHz sound at the device's own rate (audio_wasapi.cpp; tests/pc_audio_test.cpp), so that a device at any usual
// rate gets Windows' shortest period, which no converter of its own can be in front of.
//
// A windowed sinc at every output sample, from a table with one row for each place between two input samples that comes up
// (4 for 192 kHz, 147 for 44.1). Flat to 20 kHz, and what it makes that wasn't there is 90 dB down or above 20 kHz. Its
// delay is half its length: 0.36 ms, 0.7 for 44.1 kHz.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <numeric>
#include <vector>

namespace d1::audio {

class Resampler {
public:
    static bool takes(uint32_t from, uint32_t to) { return from && to >= 44100 && to <= 768000 && to / std::gcd(from, to) <= 640; }

    void set(uint32_t from, uint32_t to, uint32_t channels) {
        const uint32_t g = std::gcd(from, to);
        up_ = to / g, down_ = from / g, channels_ = channels, place_ = 0;
        constexpr double kPi = 3.14159265358979323846, kHeard = 20000, kBeta = 0.1102 * (90 - 8.7);
        // (stopped where what is folded or mirrored would come down to 20 kHz)
        const double stop = std::min<double>(from, to) - kHeard, middle = (kHeard + stop) / 2 / from;
        taps_ = uint32_t(std::ceil((90 - 7.95) / (14.36 * (stop - kHeard) / from))) + 1;
        taps_ += taps_ & 1;
        const auto bessel = [](double x) {
            double sum = 1, term = 1;
            for (int k = 1; k < 40; ++k) term *= x / (2 * k) * (x / (2 * k)), sum += term;
            return sum;
        };
        table_.assign(size_t(up_) * taps_, 0);
        for (uint32_t p = 0; p < up_; ++p) {
            double row[1024], sum = 0;
            for (uint32_t t = 0; t < taps_; ++t) {
                const double x = double(t) - (taps_ / 2 - 1) - double(p) / up_, w = x / (taps_ / 2.);
                const double sinc = x ? std::sin(2 * kPi * middle * x) / (kPi * x) : 2 * middle;
                sum += row[t] = sinc * bessel(kBeta * std::sqrt(std::max(0., 1 - w * w)));
            }
            for (uint32_t t = 0; t < taps_; ++t) table_[size_t(p) * taps_ + t] = float(row[t] / sum);
        }
        held_.assign(size_t(taps_ - 1) * channels, 0);
    }
    double delay() const { return taps_ / 2.; }  // in input samples

    // The next n frames at the device's rate. take(float*, frames, channels): the input they need.
    template <class Take>
    void fill(float* out, uint32_t n, Take&& take) {
        if (!n) return;
        const uint32_t c = channels_, have = uint32_t(held_.size() / c);
        const uint32_t need = uint32_t((place_ + uint64_t(n - 1) * down_) / up_) + taps_;
        if (need > have) held_.resize(size_t(need) * c), take(held_.data() + size_t(have) * c, need - have, c);
        const float* in = held_.data();
        for (uint32_t i = 0; i < n; ++i, out += c) {
            const float *k = table_.data() + size_t(place_) * taps_, *s = in;
            float sum[8] = {};
            for (uint32_t t = 0; t < taps_; ++t, s += c)
                for (uint32_t ch = 0; ch < c; ++ch) sum[ch] += k[t] * s[ch];
            std::memcpy(out, sum, c * sizeof *out);
            place_ += down_, in += size_t(place_ / up_) * c, place_ %= up_;
        }
        held_.erase(held_.begin(), held_.begin() + (in - held_.data()));
    }

private:
    uint32_t up_ = 1, down_ = 1, channels_ = 2, taps_ = 2, place_ = 0;
    std::vector<float> table_, held_;
};

}  // namespace d1::audio
