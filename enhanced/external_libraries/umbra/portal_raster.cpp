// P0205. Paired edge equations and tile bounds for Umbra's portal rasterizer.
#include "external_libraries/umbra/portal_edges.h"

#define RASTER_AVX2 __attribute__((target("avx2")))
#define RASTER_INLINE __attribute__((target("avx2"), always_inline)) inline

namespace umbra {
namespace {
using namespace raster;

RASTER_INLINE __m256 add_pair(__m256 a, __m256 b) {
    __m256 result;
    __asm__("%{vex3%} vaddps {%2, %1, %0|%0, %1, %2}" : "=x"(result) : "x"(a), "x"(b));
    return result;
}

RASTER_INLINE __m256 join(__m128 a, __m128 b) {
    return _mm256_insertf128_ps(_mm256_castps128_ps256(a), b, 1);
}

// Two edge equations, four pixel columns per half.
template<int Lane>
RASTER_INLINE __m256 spread(__m128 v) {
    const __m256i order = _mm256_setr_epi32(Lane, Lane, Lane, Lane, Lane+1, Lane+1, Lane+1, Lane+1);
    return _mm256_permutevar8x32_ps(_mm256_castps128_ps256(v), order);
}

struct PixelSteps {
    __m256 x01, x23, y01, y23;

    RASTER_INLINE explicit PixelSteps(const Edges& e) {
        const __m256 cols = _mm256_broadcast_ps(&constants().columns);
        x01 = _mm256_mul_ps(spread<0>(e.dx), cols);
        x23 = _mm256_mul_ps(spread<2>(e.dx), cols);
        y01 = spread<0>(e.dy);
        y23 = spread<2>(e.dy);
    }

    RASTER_INLINE uint16_t mask(__m128 origin) const {
        __m256 a = add_pair(spread<0>(origin), x01);
        __m256 b = add_pair(spread<2>(origin), x23);
        __m256i rows[4];
        for (int i = 0; i < 4; ++i) {
            rows[i] = _mm256_castps_si256(_mm256_and_ps(a, b));
            if (i != 3) {
                a = add_pair(y01, a);
                b = add_pair(y23, b);
            }
        }
        // Signed saturation preserves the sign even on arbitrary float
        // bit patterns. The low half tests edges 0 and 2, the high 1 and 3.
        const __m256i top = _mm256_packs_epi32(rows[0], rows[1]);
        const __m256i bottom = _mm256_packs_epi32(rows[2], rows[3]);
        const uint32_t signs = _mm256_movemask_epi8(_mm256_packs_epi16(top, bottom));
        return signs & (signs >> 16);
    }
};

RASTER_INLINE unsigned classify(__m128 current, __m256 corners, bool initial) {
    const __m256 origin = join(current, current);
    return _mm256_movemask_ps(initial ? add_pair(origin, corners) : add_pair(corners, origin));
}

template<bool Classify, bool Group = false>
RASTER_INLINE uint32_t tiles(Coverage& dst, const Coverage& src, const Region& r, const PixelSteps& pixels,
                             const Step& step, __m128 first, __m256 corners) {
    uint32_t changed = 0;
    for (int y = r.y0; y < r.y1; ++y) {
        __m128 current = first;
        const auto* in = tile(src, r.x0, y);
        auto* out = tile(dst, r.x0, y);
        for (int x = 0; x < r.width(); ++x) {
            uint16_t bits = load<uint16_t>(in + 2*x);
            if constexpr (Classify) {
                const unsigned signs = classify(current, corners, !Group && x == 0 && y == r.y0);
                if ((signs & 15) == 15 && bits) {
                    if (signs != 255) bits &= pixels.mask(current);
                    changed |= merge(out + 2*x, bits);
                }
            } else {
                bits &= pixels.mask(current);
                changed |= merge(out + 2*x, bits);
            }
            if (x + 1 < r.width()) current = add(step.x, current);
        }
        if (Classify || y + 1 < r.y1) first = add(step.y, first);
    }
    if constexpr (Classify)
        __asm__ volatile("" : : "x"(add_pair(corners, join(first, first))));
    return changed;
}

template<class T>
RASTER_INLINE uint64_t fill(Coverage& dst, const Coverage& src, const Region& r) {
    const int x = r.x0 / 2;
    uint64_t changes = 0;
    for (int y = r.y0; y < r.y1; ++y) {
        auto* out = dst.words + dst.index(x, y);
        T old, bits;
        std::memcpy(&old, out, sizeof(T));
        std::memcpy(&bits, src.words + src.index(x, y), sizeof(T));
        bits |= old;
        std::memcpy(out, &bits, sizeof(T));
        changes |= old ^ bits;
    }
    return changes;
}
}  // namespace

RASTER_AVX2 D1_GAME_ABI bool raster_portal_enhanced(Coverage* dst, const PixelRect* rect, const PortalQuad* quad,
                                                   const PortalDirections* directions, const Coverage* src) {
    const Region r = Region::from_pixels(*rect);
    const Edges e = project(*quad, *directions);
    const Step step(e, constants().tile_size);
    const PixelSteps pixels(e);
    if (r.count() <= 10 || r.width() == 1 || r.height() == 1) {
        const __m128 first = step.start(e, r);
        if (r.count() == 1) {
            const uint16_t bits = load<uint16_t>(tile(*src, r.x0, r.y0)) & pixels.mask(first);
            return merge(tile(*dst, r.x0, r.y0), bits) != 0;
        }
        return tiles<false>(*dst, *src, r, pixels, step, first, _mm256_setzero_ps()) != 0;
    }

    // Preserve the original one-tile delay when a write could supply
    // a later source value.
    const uintptr_t a = reinterpret_cast<uintptr_t>(dst->words), b = reinterpret_cast<uintptr_t>(src->words);
    if (a < b + src->stride() * (src->y1 - src->y0) * 4 && b < a + dst->stride() * (dst->y1 - dst->y0) * 4)
        return raster_portal(dst, rect, quad, directions, src);

    const Corners fine(e, step);
    const __m256 clip = join(fine.low, fine.high);
    if (r.count() <= 40)
        return tiles<true>(*dst, *src, r, pixels, step, step.start(e, r), clip) != 0;

    const Region groups = r.enclosing_groups();
    const Step coarse(e, constants().group_size);
    const Corners bounds(e, coarse);
    const __m256 group_clip = join(bounds.low, bounds.high);
    const __m128 x_offset = _mm_mul_ps(_mm_set1_ps(float(r.x0 & 3)), step.x);
    const __m128 y_offset = _mm_mul_ps(_mm_set1_ps(float(r.y0 & 3)), step.y);
    __m128 first = coarse.start(e, groups);
    __m128 offset = add(x_offset, y_offset);
    uint64_t changes = 0;
    for (int y = groups.y0; y < groups.y1; ++y) {
        __m128 current = first;
        for (int x = groups.x0; x < groups.x1; ++x) {
            const unsigned signs = classify(current, group_clip, x == groups.x0 && y == groups.y0);
            if ((signs & 15) == 15) {
                const Region part = r.clip_group(x, y);
                if (signs != 255) {
                    const __m128 start = add(current, offset);
                    changes |= tiles<true, true>(*dst, *src, part, pixels, step, start, clip);
                } else if ((part.x1 + 1) / 2 - part.x0 / 2 == 2) {
                    changes |= fill<uint64_t>(*dst, *src, part);
                } else {
                    changes |= fill<uint32_t>(*dst, *src, part);
                }
            }
            if (x + 1 < groups.x1) current = add(coarse.x, current);
            offset = y == groups.y0 ? y_offset : _mm_setzero_ps();
        }
        first = add(coarse.y, first);
        offset = x_offset;
    }
    finish(first, bounds);
    return changes != 0;
}
D1_ENHANCED(00f615f0, raster_portal_enhanced);

}  // namespace umbra
