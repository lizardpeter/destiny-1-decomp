// 00f615f0. See tests/replay/verify_portal_raster.py.
#include "external_libraries/umbra/portal_edges.h"

namespace umbra {
namespace {
using namespace raster;

// Prefix of the C library import used by the raster initializer.
struct RasterFloatLimits {
    uint8_t unknown_00[0x20];
    float epsilon;
};
static_assert(offsetof(RasterFloatLimits, epsilon) == 0x20);

template<int Lane>
__m128 broadcast(__m128 v) {
    return _mm_shuffle_ps(v, v, _MM_SHUFFLE(Lane, Lane, Lane, Lane));
}

template<int Lane>
__m128 first_row(const Edges& e, __m128 origin) {
    return add(broadcast<Lane>(origin), _mm_mul_ps(broadcast<Lane>(e.dx), constants().columns));
}

// Four pixels per row. Preserve the repeated additions, including for the
// final row. Multiplying the increment by the row index can flip a sign.
uint16_t pixels(const Edges& e, __m128 origin) {
    __m128 a = first_row<0>(e, origin), b = first_row<1>(e, origin);
    __m128 c = first_row<2>(e, origin), d = first_row<3>(e, origin);
    uint16_t mask = 0;
    for (int y = 0; y < 4; ++y) {
        mask |= _mm_movemask_ps(_mm_and_ps(_mm_and_ps(a, b), _mm_and_ps(c, d))) << (4 * y);
        if (y != 3) {
            a = add(broadcast<0>(e.dy), a);
            b = add(broadcast<1>(e.dy), b);
            c = add(broadcast<2>(e.dy), c);
            d = add(broadcast<3>(e.dy), d);
        }
    }
    return mask;
}

template<bool Classify, bool Group = false>
uint32_t tiles(Coverage& dst, const Coverage& src, const Region& r, const Edges& e,
               const Step& step, __m128 first) {
    const Corners corners(e, step);
    uint32_t changed = 0;
    unsigned char* previous = nullptr;
    uint16_t pending = 0;
    for (int y = r.y0; y < r.y1; ++y) {
        __m128 current = first;
        for (int x = r.x0; x < r.x1; ++x) {
            const uint16_t bits = load<uint16_t>(tile(src, x, y));
            uint16_t mask;
            if constexpr (Classify) {
                const bool initial = !Group && x == r.x0 && y == r.y0;
                const int low = _mm_movemask_ps(initial ? add(current, corners.low) : add(corners.low, current));
                const int high = _mm_movemask_ps(initial ? add(current, corners.high) : add(corners.high, current));
                if (low != 15 || !bits) mask = 0;
                else if (high == 15) mask = 0xffff;
                else mask = pixels(e, current);
                // 00f61ca2 and 00f62461 load the next source before the
                // preceding destination is written. The buffers can overlap.
                if (previous) changed |= merge(previous, pending);
                previous = tile(dst, x, y);
                pending = bits & mask;
            } else {
                mask = pixels(e, current);
                changed |= merge(tile(dst, x, y), uint16_t(bits & mask));
            }
            if (x + 1 < r.x1) current = add(step.x, current);
        }
        if (Classify || y + 1 < r.y1) first = add(step.y, first);
    }
    if constexpr (Classify) {
        finish(first, corners);
        changed |= merge(previous, pending);
    }
    return changed;
}

// Fully accepted groups are copied in complete coverage words, rounding
// both sides out to 8 pixels even for an odd first or last tile.
uint32_t fill(Coverage& dst, const Coverage& src, const Region& r) {
    uint32_t changed = 0;
    for (int y = r.y0; y < r.y1; ++y)
        for (int x = r.x0 / 2; x < (r.x1 + 1) / 2; ++x) {
            uint32_t& word = dst.words[dst.index(x, y)];
            const uint32_t old = word;
            word |= src.words[src.index(x, y)];
            changed |= old ^ word;
        }
    return changed;
}
}  // namespace

D1_GAME_ABI void init_raster_constants() {
    const auto* limits = d1::image_global<const RasterFloatLimits*>(0x01a1ffa8);
    auto& c = constants();
    c.tile_size = d1::image_global<__m128>(0x016b6d50);
    c.scale = d1::image_global<__m128>(0x016b6d60);
    c.pixel_offset = d1::image_global<__m128>(0x016b6d70);
    c.group_size = d1::image_global<__m128>(0x016b6d80);
    c.bias = d1::image_global<__m128>(0x016b6d90);
    c.epsilon = _mm_set1_ps(limits->epsilon);
    c.columns = d1::image_global<__m128>(0x016b6da0);
}
D1_FAITHFUL(00f626a0, init_raster_constants);

D1_GAME_ABI bool raster_portal(Coverage* dst, const PixelRect* rect, const PortalQuad* quad,
                              const PortalDirections* directions, const Coverage* src) {
    const Region r = Region::from_pixels(*rect);
    const Edges e = project(*quad, *directions);
    const Step step(e, constants().tile_size);
    if (r.count() <= 10 || r.width() == 1 || r.height() == 1)
        return tiles<false>(*dst, *src, r, e, step, step.start(e, r)) != 0;
    if (r.count() <= 40)
        return tiles<true>(*dst, *src, r, e, step, step.start(e, r)) != 0;

    const Region groups = r.enclosing_groups();
    const Step coarse(e, constants().group_size);
    const Corners corners(e, coarse);
    const __m128 x_offset = _mm_mul_ps(_mm_set1_ps(float(r.x0 & 3)), step.x);
    const __m128 y_offset = _mm_mul_ps(_mm_set1_ps(float(r.y0 & 3)), step.y);
    __m128 first = coarse.start(e, groups);
    __m128 offset = add(x_offset, y_offset);
    uint32_t changed = 0;
    for (int y = groups.y0; y < groups.y1; ++y) {
        __m128 current = first;
        for (int x = groups.x0; x < groups.x1; ++x) {
            const bool initial = x == groups.x0 && y == groups.y0;
            const int low = _mm_movemask_ps(initial ? add(current, corners.low) : add(corners.low, current));
            const int high = _mm_movemask_ps(initial ? add(current, corners.high) : add(corners.high, current));
            const __m128 start = add(current, offset);
            if (low == 15) {
                const Region part = r.clip_group(x, y);
                if (high == 15) changed |= fill(*dst, *src, part);
                else changed |= tiles<true, true>(*dst, *src, part, e, step, start);
            }
            if (x + 1 < groups.x1) current = add(coarse.x, current);
            offset = y == groups.y0 ? y_offset : _mm_setzero_ps();
        }
        first = add(coarse.y, first);
        offset = x_offset;
    }
    finish(first, corners);
    return changed != 0;
}
D1_FAITHFUL(00f615f0, raster_portal);

}  // namespace umbra
