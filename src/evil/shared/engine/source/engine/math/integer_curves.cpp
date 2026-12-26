// Integer-key forms of the piecewise-linear curve. Names and source path are proposals.
#include <cstddef>

#include "engine/math/curve.h"

namespace d1 {
namespace {

// The same tag-array header and stride as CurvePoints, but keys are signed integers.
// Values are loaded with VMOVSS at 01017530 and VCVTSI2SS at the other two entries.
template<class Y>
struct IntegerKey {
    int32_t x;
    Y y;
};
static_assert(sizeof(IntegerKey<float>) == 8 && offsetof(IntegerKey<float>, y) == 4);
static_assert(sizeof(IntegerKey<int32_t>) == 8 && offsetof(IntegerKey<int32_t>, y) == 4);

float interpolate_integer_keys(int32_t a, int32_t b, float x, float left, float right) {
    // B0317: SUB runs before conversion. Preserve wrapping without signed C++ overflow.
    const int32_t width = int32_t(uint32_t(b) - uint32_t(a));
    const float t = (x - float(a)) / float(width);
    return game_function<D1_GAME_ABI float(float, float, float)>(kLerp)(left, right, t);
}

template<class Y>
float evaluate_keys(const CurvePoints* curve, float x) {
    const int32_t count = int32_t(curve->count);
    if (count <= 0) return 0.0f;
    const auto* keys = reinterpret_cast<const IntegerKey<Y>*>(curve->data());
    const float first = float(keys[0].x), last = float(keys[count - 1].x);
    if (!(x - first >= 0.0f)) x = first;
    if (x - last >= 0.0f) x = last;
    if (first >= x) return float(keys[0].y);
    if (x >= last) return float(keys[count - 1].y);

    // With overlapping ascending intervals, the last matching pair wins.
    float value = 0.0f;
    for (int32_t i = 0; i < count - 1; ++i) {
        const auto& a = keys[i];
        const auto& b = keys[i + 1];
        if (x >= float(a.x) && float(b.x) > x)
            value = interpolate_integer_keys(a.x, b.x, x, float(a.y), float(b.y));
    }
    return value;
}

D1_GAME_ABI float integer_float_curve(const CurvePoints* curve, float x) {
    return evaluate_keys<float>(curve, x);
}
D1_FAITHFUL(01017530, integer_float_curve);

D1_GAME_ABI float integer_curve(const CurvePoints* curve, float x) {
    return evaluate_keys<int32_t>(curve, x);
}
D1_FAITHFUL(01017640, integer_curve);

D1_GAME_ABI float inverse_integer_curve(const CurvePoints* curve, float y) {
    const int32_t count = int32_t(curve->count);
    if (count <= 0) return 0.0f;
    const auto* keys = reinterpret_cast<const IntegerKey<int32_t>*>(curve->data());
    if (y >= float(keys[count - 1].y)) return float(keys[count - 1].x);
    const float first = float(keys[0].y);
    if (!(y - first >= 0.0f)) y = first;
    // B0318: no early return at the lower bound. A single point below the threshold yields zero.
    float x = 0.0f;
    for (int32_t i = 0; i < count - 1; ++i) {
        const auto& a = keys[i];
        const auto& b = keys[i + 1];
        if (y >= float(a.y) && float(b.y) > y)
            x = interpolate_integer_keys(a.y, b.y, y, float(a.x), float(b.x));
    }
    return x;
}
D1_FAITHFUL(01017750, inverse_integer_curve);

}  // namespace
}  // namespace d1
