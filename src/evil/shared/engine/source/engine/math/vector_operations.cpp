// Scalar vector operations. Names and source path are proposals.
#include <cmath>
#include <cstddef>
#include <emmintrin.h>

#include "d1/image.h"

namespace d1 {
namespace {

float root(float x) { return _mm_cvtss_f32(_mm_sqrt_ss(_mm_set_ss(x))); }

D1_GAME_ABI float* perpendicular_xy(const float v[2], float out[2]) {
    const float x = v[0];
    out[0] = -v[1];
    out[1] = x;
    return out;
}
D1_FAITHFUL(000a88c0, perpendicular_xy);

D1_GAME_ABI float* rotate_about_axis(float s, float c, float v[3], const float axis[3]) {
    const float x = v[0], y = v[1], z = v[2];
    const float a = axis[0], b = axis[1], d = axis[2];
    const float along = (1.0f - c) * ((x * a + y * b) + z * d);
    v[0] = (x * c + a * along) - (y * d - b * z) * s;
    v[1] = (y * c + along * b) - (a * z - x * d) * s;
    v[2] = (z * c + along * d) - (x * b - a * y) * s;
    return v;
}
D1_FAITHFUL(000a8a10, rotate_about_axis);

float norm_xyz(const float v[3]) {
    return root((v[0] * v[0] + v[1] * v[1]) + v[2] * v[2]);
}

D1_GAME_ABI void closest_on_segment(const float point[3], const float origin[3], const float delta[3],
                                    float out[3], float* fraction) {
    const float length = norm_xyz(delta);
    float t = 0.0f;
    if (length > 0.0001f) {
        // The dot product uses a normalized displacement, then is divided by length again.
        const float inv = 1.0f / length;
        const float x = delta[0] * inv * (point[0] - origin[0]);
        const float y = delta[1] * inv * (point[1] - origin[1]);
        const float z = delta[2] * inv * (point[2] - origin[2]);
        t = ((x + y) + z) / length;
        if (!(t >= 0.0f)) t = 0.0f;
        if (t - 1.0f >= 0.0f) t = 1.0f;
        out[0] = origin[0] + delta[0] * t;
        out[1] = t * delta[1] + origin[1];
        out[2] = t * delta[2] + origin[2];
    } else {
        out[2] = origin[2];
        out[0] = origin[0];
        out[1] = origin[1];
    }
    if (fraction) *fraction = t;
}
D1_FAITHFUL(000a9b00, closest_on_segment);

D1_GAME_ABI float rescale_xy(float v[2]) {
    const float square = v[0] * v[0] + v[1] * v[1];
    if (!(std::fabs(square) > image_global<float>(0x01612c8c))) return 0.0f;
    // VSQRTSS at 000a9c7b puts the length in XMM0. The numerator in the following
    // division is a separate data word, obscured by the decompiler's constant folding.
    const float length = root(square);
    const float scale = image_global<float>(0x01612c90) / length;
    v[0] = v[0] * scale;
    v[1] = scale * v[1];
    return length;
}
D1_FAITHFUL(000a9c50, rescale_xy);

D1_GAME_ABI float* set_xy(float x, float y, float out[2]) {
    out[0] = x;
    out[1] = y;
    return out;
}
D1_FAITHFUL(000aa760, set_xy);

D1_GAME_ABI float normalize_xyz_or(float v[3], const float fallback[3]) {
    const float length = norm_xyz(v);
    if (std::fabs(length) < 0.0001f) {
        v[2] = fallback[2];
        v[0] = fallback[0];
        v[1] = fallback[1];
        return 0.0f;
    }
    const float scale = 1.0f / length;
    v[0] = v[0] * scale;
    v[1] = scale * v[1];
    v[2] = scale * v[2];
    return length;
}
D1_FAITHFUL(000aacc0, normalize_xyz_or);

D1_GAME_ABI double length_xy_double(const double v[2]) {
    const __m128d square = _mm_set_sd(v[0] * v[0] + v[1] * v[1]);
    return _mm_cvtsd_f64(_mm_sqrt_sd(square, square));
}
D1_FAITHFUL(000ab190, length_xy_double);

D1_GAME_ABI float* scale_xy(float scale, const float v[2], float out[2]) {
    out[0] = scale * v[0];
    out[1] = scale * v[1];
    return out;
}
D1_FAITHFUL(000ab1b0, scale_xy);

D1_GAME_ABI float* negate_xy(const float v[2], float out[2]) {
    out[0] = -v[0];
    out[1] = -v[1];
    return out;
}
D1_FAITHFUL(000ab210, negate_xy);

D1_GAME_ABI float* add_xy(const float a[2], const float b[2], float out[2]) {
    out[0] = a[0] + b[0];
    out[1] = a[1] + b[1];
    return out;
}
D1_FAITHFUL(000ab260, add_xy);

D1_GAME_ABI float* rotate_xy(float s, float c, const float v[2], float out[2]) {
    const float x = v[0], y = v[1];
    out[0] = x * c - y * s;
    out[1] = x * s + y * c;
    return out;
}
D1_FAITHFUL(000ab280, rotate_xy);

struct IntervalsXY {
    float x0, x1, y0, y1;
};
static_assert(sizeof(IntervalsXY) == 16 && offsetof(IntervalsXY, x1) == 4 &&
              offsetof(IntervalsXY, y0) == 8 && offsetof(IntervalsXY, y1) == 12);

D1_GAME_ABI IntervalsXY* translate_intervals_xy(float x, float y, IntervalsXY* bounds) {
    bounds->x0 = x + bounds->x0;
    bounds->y0 = y + bounds->y0;
    bounds->x1 = x + bounds->x1;
    bounds->y1 = y + bounds->y1;
    return bounds;
}
D1_FAITHFUL(000ab360, translate_intervals_xy);

D1_GAME_ABI float* set_yx(float y, float x, float out[2]) {
    out[1] = y;
    out[0] = x;
    return out;
}
D1_FAITHFUL(000ab3c0, set_yx);

}  // namespace
}  // namespace d1
