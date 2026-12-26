// Scalar sampling, range conversion and the damped update. Names and source path are proposals.
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <xmmintrin.h>

#include "d1/image.h"

namespace d1 {
namespace {

D1_GAME_ABI float jittered_sample(float jitter, uint32_t* seed, int32_t index, int32_t count) {
    if (!count) return 0.0f;
    const float base = float(index) + (1.0f - jitter) * 0.5f;
    *seed = *seed * 0x19660du + 0x3c6ef35fu;
    const float unit = float(*seed >> 16) * (1.0f / 65535.0f);
    return (base + unit * jitter) / float(count);
}
D1_FAITHFUL(00090da0, jittered_sample);

D1_GAME_ABI float approach_scalar(float from, float to, float step) {
    float delta = to - from;
    if (!(delta + step >= 0.0f)) delta = -step;
    if (delta - step >= 0.0f) delta = step;
    return delta + from;
}
D1_FAITHFUL(000915f0, approach_scalar);

D1_GAME_ABI float range_fraction(float value, float low, float high) {
    const float span = high - low;
    const float offset = value - low;
    if (span <= 0.0f) return offset >= 0.0f ? 1.0f : 0.0f;
    const float t = offset / span;
    if (!(t >= 0.0f)) return 0.0f;
    return t - 1.0f >= 0.0f ? 1.0f : t;
}
D1_FAITHFUL(00091620, range_fraction);

D1_GAME_ABI float remap_clamped(float a, float b, float start, float end, float value) {
    const float span = b - a;
    if (std::fabs(span) <= 0.001f) return start;
    const float mapped = (end - start) * ((value - a) / span) + start;
    // The original tests the sign of differences. Preserve the ordered comparisons on NaN.
    if (end > start) {
        const float upper = mapped - end >= 0.0f ? end : mapped;
        return upper - start >= 0.0f ? upper : start;
    }
    const float upper = mapped - start >= 0.0f ? start : mapped;
    return upper - end >= 0.0f ? upper : end;
}
D1_FAITHFUL(00091690, remap_clamped);

D1_GAME_ABI float smooth_cubic_clamped(float x) {
    // B0294: the clamp follows the cubic. An input of 2 produces 0.
    const float y = (x * x) * (x * -2.0f + 3.0f);
    if (!(y >= 0.0f)) return 0.0f;
    return y - 1.0f >= 0.0f ? 1.0f : y;
}
D1_FAITHFUL(00091750, smooth_cubic_clamped);

// Integer arithmetic is modulo 2^32, but the clamp and float conversions are signed.
// B0295: an empty range still applies the upper clamp, even when that bound is negative.
int32_t bin_for(float x, float lo, float hi, uint32_t levels, bool endpoints) {
    if (endpoints && x == lo) return 0;
    if (endpoints && x == hi) return int32_t(levels - 1);
    const uint32_t first = endpoints ? 1 : 0;
    const int32_t count = int32_t(levels - 2 * first);
    const float width = (hi - lo) / float(count);
    // CVTTSS2SI produces INT_MIN on NaN and out-of-range input, unlike a C++ cast.
    const int32_t raw = _mm_cvtt_ss2si(_mm_set_ss((x - lo) / width));
    const int32_t code = int32_t(uint32_t(raw) + first);
    return std::min(std::max(code, int32_t(first)), int32_t(levels - first - 1));
}

D1_GAME_ABI int32_t quantize_range(float x, float lo, float hi, int32_t count, uint8_t reserve, uint8_t endpoints) {
    return bin_for(x, lo, hi, uint32_t(count) - reserve, endpoints != 0);
}
D1_FAITHFUL(000917c0, quantize_range);

D1_GAME_ABI float dequantize_range(float lo, float hi, int32_t index, int32_t count, uint8_t reserve,
                                    uint8_t endpoints) {
    const uint32_t levels = uint32_t(count) - reserve;
    const uint32_t code = uint32_t(index);
    if (reserve && code * 2 == levels - 1) return (lo + hi) * 0.5f;
    if (endpoints) {
        if (!index) return lo;
        if (code == levels - 1) return hi;
        const float width = (hi - lo) / float(int32_t(levels - 2));
        return float(int32_t(code - 1)) * width + (width * 0.5f + lo);
    }
    const float width = (hi - lo) / float(int32_t(levels));
    return width * 0.5f + (float(index) * width + lo);
}
D1_FAITHFUL(00091850, dequantize_range);

D1_GAME_ABI bool same_range_bin(float a, float b, float lo, float hi, int32_t count, uint8_t reserve,
                               uint8_t endpoints, uint8_t wrap) {
    const uint32_t levels = uint32_t(count) - reserve;
    const uint32_t left = uint32_t(bin_for(a, lo, hi, levels, endpoints != 0));
    const uint32_t right = uint32_t(bin_for(b, lo, hi, levels, endpoints != 0));
    const uint32_t diff = left - right;
    const uint32_t magnitude = int32_t(diff) < 0 ? 0u - diff : diff;
    return !diff || (wrap && magnitude == levels - 1);
}
D1_FAITHFUL(000918e0, same_range_bin);

// The coefficients change meaning with the damping regime. Only the oscillating branch
// uses the sixth coefficient. The other two read at most five and four words respectively.
struct DampedCoefficients {
    float damping, a, b, c, d, decay;
};
static_assert(sizeof(DampedCoefficients) == 24 && offsetof(DampedCoefficients, a) == 4 &&
              offsetof(DampedCoefficients, b) == 8 && offsetof(DampedCoefficients, c) == 12 &&
              offsetof(DampedCoefficients, d) == 16 && offsetof(DampedCoefficients, decay) == 20);

D1_GAME_ABI void damped_scalar_step(float target, const DampedCoefficients* terms, float* value, float* velocity) {
    const float offset = *value - target;
    const float speed = *velocity;
    const float a = terms->a, b = terms->b;
    if (terms->damping < 0.9999f) {
        if (!(std::fabs(b) > 0.0001f)) return;
        const float u = offset * a;
        const float v = (speed + u) / b;
        const float c = terms->c, d = terms->d, decay = terms->decay;
        *value = decay * (offset * c + d * v);
        *velocity = -(decay * (c * (u - b * v) + d * (offset * b + a * v)));
    } else if (terms->damping > 1.0001f) {
        const float diff = a - b;
        if (!(std::fabs(diff) > 0.0001f)) return;
        const float u = (speed - offset * b) / diff;
        const float v = offset - u;
        const float c = terms->c, d = terms->d;
        *value = c * u + d * v;
        *velocity = c * (a * u) + d * (b * v);
    } else {
        const float u = offset * a;
        const float v = speed + u;
        const float c = terms->c;
        *value = c * (offset + b * v);
        *velocity = c * (v * (1.0f - a * b) - u);
    }
    *value = target + *value;
}
D1_FAITHFUL(00091c60, damped_scalar_step);

}  // namespace
}  // namespace d1
