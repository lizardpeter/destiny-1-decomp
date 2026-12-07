// Scalar interpolation and piecewise-linear curves. The file path is a proposal (docs/source-tree.md); the names
// are made up (records/names.tsv).
#include "engine/math/curve.h"

namespace d1 {

D1_GAME_ABI float lerp(float a, float b, float t) { return (b - a) * t + a; }
D1_FAITHFUL(000915e0, lerp);

D1_GAME_ABI float curve_evaluate(const CurvePoints* curve, float x) {
    const int32_t n = int32_t(curve->count);
    if (n <= 0) return 0.0f;
    const CurvePoint* points = curve->data();
    const float first = points[0].x;
    if (!(x - first >= 0.0f)) x = first;
    const float last = points[n - 1].x;
    const float at = x - last >= 0.0f ? last : x;
    if (first >= at) return points[0].y;
    if (at >= last) return points[n - 1].y;
    float result = 0.0f;
    if (n < 2) return result;
    // Every segment holding the point is evaluated; the last one wins.
    for (int32_t i = 0; i <= n - 2; ++i) {
        const float a = points[i].x;
        if (!(at >= a)) continue;
        const float b = points[i + 1].x;
        if (!(b > at)) continue;
        result = game_function<D1_GAME_ABI float(float, float, float)>(kLerp)(points[i].y, points[i + 1].y,
                                                                              (at - a) / (b - a));
    }
    return result;
}
D1_FAITHFUL(01017850, curve_evaluate);

}  // namespace d1
