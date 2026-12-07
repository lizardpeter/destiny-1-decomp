// Scalar interpolation and piecewise-linear curves. Names made up (records/names.tsv).
#pragma once

#include <cstdint>

#include "d1/image.h"

namespace d1 {

// A point of a piecewise-linear curve.
struct CurvePoint {
    float x;
    float y;
};
static_assert(sizeof(CurvePoint) == 8);

// The points as a tag array stores them: count, then an offset relative to itself (data at &offset + offset + 0x10).
struct CurvePoints {
    int64_t count;
    int64_t offset;
    const CurvePoint* data() const {
        return reinterpret_cast<const CurvePoint*>(reinterpret_cast<const uint8_t*>(&offset) + offset + 0x10);
    }
};
static_assert(sizeof(CurvePoints) == 0x10);

constexpr uint64_t kLerp = 0x000915e0;
constexpr uint64_t kCurveEvaluate = 0x01017850;

// 000915e0: (b - a) * t + a.
D1_GAME_ABI float lerp(float a, float b, float t);
// 01017850: the curve at x, clamped to its first and last points; 0 with no points.
D1_GAME_ABI float curve_evaluate(const CurvePoints* curve, float x);

}  // namespace d1
