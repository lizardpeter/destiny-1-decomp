// Shared projection and clipping arithmetic for 00f615f0. See docs/portal-raster.md.
#pragma once

#include "external_libraries/umbra/portal_raster.h"

#include <algorithm>
#include <cstring>

namespace umbra::raster {

// Both operands can be NaNs with different signs. The sign becomes a
// coverage bit. Force VEX3 because Clang's assembler can otherwise
// exchange high and low registers to save one byte of encoding.
inline __m128 add(__m128 a, __m128 b) {
    __m128 result;
    __asm__("%{vex3%} vaddps {%2, %1, %0|%0, %1, %2}" : "=x"(result) : "x"(a), "x"(b));
    return result;
}
inline __m128 product(__m128 a, __m128 b) {
    __m128 result;
    __asm__("%{vex3%} vmulps {%2, %1, %0|%0, %1, %2}" : "=x"(result) : "x"(a), "x"(b));
    return result;
}

struct alignas(16) Constants {
    __m128 tile_size, scale, pixel_offset, group_size, bias, epsilon, columns;
};
static_assert(offsetof(Constants, columns) == 0x60 && sizeof(Constants) == 0x70);

inline Constants& constants() {
    return d1::image_global<Constants>(0x0294e4c0);  // initialized at 00f626a0
}

// A rectangle in units of 4 x 4 tiles, half open on both axes.
struct Region {
    int x0, y0, x1, y1;
    static Region from_pixels(const PixelRect& r) {
        return {r.x0 >> 2, r.y0 >> 2, (r.x1 + 3) >> 2, (r.y1 + 3) >> 2};
    }
    int width() const { return x1 - x0; }
    int height() const { return y1 - y0; }
    int count() const { return width() * height(); }

    Region enclosing_groups() const {
        return {x0 >> 2, y0 >> 2, (x1 + 3) >> 2, (y1 + 3) >> 2};
    }
    Region clip_group(int x, int y) const {
        return {std::max(x0, 4*x), std::max(y0, 4*y), std::min(x1, 4*x + 4), std::min(y1, 4*y + 4)};
    }
};

struct Edges {
    __m128 dx, dy, origin;  // one lane per edge
};

inline Edges project(const PortalQuad& q, const PortalDirections& d) {
    const __m128 x = _mm_load_ps(q.x), y = _mm_load_ps(q.y), w = _mm_load_ps(q.w);
    const __m128 dot = add(_mm_mul_ps(x, _mm_load_ps(d.x)),
                           add(_mm_mul_ps(y, _mm_load_ps(d.y)), _mm_mul_ps(w, _mm_load_ps(d.w))));
    const __m128 move = _mm_cmplt_ps(_mm_setzero_ps(), dot);
    const __m128 tx = _mm_and_ps(_mm_set1_ps(q.displacement[0]), move);
    const __m128 ty = _mm_and_ps(_mm_set1_ps(q.displacement[1]), move);
    const __m128 tw = _mm_and_ps(_mm_set1_ps(q.displacement[2]), move);
    const __m128 x0 = add(x, tx), x1 = add(_mm_shuffle_ps(x, x, 0x39), tx);
    const __m128 y0 = add(y, ty), y1 = add(_mm_shuffle_ps(y, y, 0x39), ty);
    const __m128 w0 = add(w, tw), w1 = add(_mm_shuffle_ps(w, w, 0x39), tw);
    const auto& c = constants();
    const __m128 dx = _mm_mul_ps(c.scale, _mm_sub_ps(product(y0, w1), product(w0, y1)));
    const __m128 dy = _mm_mul_ps(c.scale, _mm_sub_ps(product(w0, x1), product(x0, w1)));
    const __m128 z = _mm_sub_ps(product(x0, y1), product(y0, x1));
    const __m128 base = add(_mm_mul_ps(c.pixel_offset, dy),
                            add(z, _mm_mul_ps(c.pixel_offset, dx)));
    const __m128 magnitude = _mm_castsi128_ps(_mm_set1_epi32(0x7fffffff));
    const __m128 sum = add(_mm_and_ps(dx, magnitude), _mm_and_ps(dy, magnitude));
    return {dx, dy, add(_mm_mul_ps(_mm_max_ps(sum, c.epsilon), c.bias), base)};
}

struct Step {
    __m128 x, y;

    Step(const Edges& e, __m128 size) : x(_mm_mul_ps(e.dx, size)), y(_mm_mul_ps(e.dy, size)) {}
    __m128 start(const Edges& e, const Region& r) const {
        return add(_mm_mul_ps(_mm_set1_ps(float(r.y0)), y),
                   add(e.origin, _mm_mul_ps(_mm_set1_ps(float(r.x0)), x)));
    }
};

// Add the most negative and most positive corner offsets to classify
// a whole square. A sign bit on all four edges means inside.
struct Corners {
    __m128 low, high;

    Corners(const Edges& e, const Step& step) {
        const __m128 sx = _mm_cmplt_ps(e.dx, _mm_setzero_ps());
        const __m128 sy = _mm_cmplt_ps(e.dy, _mm_setzero_ps());
        const __m128 x = _mm_sub_ps(step.x, e.dx), y = _mm_sub_ps(step.y, e.dy);
        low = add(_mm_and_ps(x, sx), _mm_and_ps(y, sy));
        high = add(_mm_andnot_ps(sx, x), _mm_andnot_ps(sy, y));
    }
};

// The classified loops compute the bounds for the next row before
// checking the remaining count. The final calculation can still set MXCSR.
inline void finish(__m128 next, const Corners& corners) {
    __asm__ volatile("" : : "x"(add(corners.low, next)), "x"(add(corners.high, next)));
}

inline unsigned char* tile(const Coverage& c, int x, int y) {
    return reinterpret_cast<unsigned char*>(c.words + c.index(x >> 1, y)) + (x & 1) * 2;
}

template<class T>
inline T load(const unsigned char* p) {
    T bits;
    std::memcpy(&bits, p, sizeof(T));
    return bits;
}

template<class T>
inline uint32_t merge(unsigned char* p, T bits) {
    const T old = load<T>(p);
    bits |= old;
    std::memcpy(p, &bits, sizeof(T));
    return old ^ bits;
}

}  // namespace umbra::raster
