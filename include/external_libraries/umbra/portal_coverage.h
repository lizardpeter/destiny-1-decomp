// Umbra portal coverage. Names inferred from 00f5e470 and 00f5cfc0, see docs/portal-coverage.md.
#pragma once

#include <cstddef>
#include <cstdint>
#include <immintrin.h>

#include "d1/image.h"
#include "external_libraries/umbra/depth_tile.h"

namespace umbra {

// Half-open bounds in 8 x 4 blocks. Each word holds two adjacent 4 x 4 blocks,
// left in the low half, with four bits for each successive row of pixels.
struct Coverage {
    uint8_t x0, y0, x1, y1;
    uint8_t unknown_04[4];
    uint32_t* words;

    int stride() const { return x1 - x0; }
    int index(int x, int y) const { return (y - y0) * stride() + x - x0; }
};
static_assert(sizeof(Coverage) == 0x10 && offsetof(Coverage, words) == 8);

struct PixelRect { int32_t x0, y0, x1, y1; };
static_assert(sizeof(PixelRect) == 0x10);

struct DepthGrid {
    uint8_t unknown_00[8];
    DepthTile* tiles;  // 16 tiles per row, indexed from the screen origin
    float maximum;

    // Update the maximum and say whether fully covered groups can be
    // overwritten. UCOMISS leaves the invalid flag clear for a quiet NaN.
    bool record_depth(float value) {
        const __m128 old = _mm_set_ss(maximum), incoming = _mm_set_ss(value);
        if (!_mm_ucomige_ss(old, incoming)) maximum = value;
        return _mm_ucomige_ss(incoming, old);
    }
};
static_assert(offsetof(DepthGrid, tiles) == 8);
static_assert(offsetof(DepthGrid, maximum) == 0x10);

// Callers have clipped the pixel rectangle to coverage. The depth test works
// in half-words to follow depth tiles, the plain test in whole words.
template<int Pixels>
struct CoverageWindow {
    static_assert(Pixels == 4 || Pixels == 8);
    int x, y, width, height;
    uint32_t left, right, top, bottom;

    explicit CoverageWindow(const PixelRect& r)
        : x(r.x0 / Pixels), y(r.y0 / 4), width((r.x1 + Pixels - 1) / Pixels - x), height((r.y1 + 3) / 4 - y),
          left(d1::image_global<uint32_t[Pixels]>(Pixels == 4 ? 0x016b6dd0 : 0x01606db0)[r.x0 & (Pixels - 1)]),
          right(d1::image_global<uint32_t[Pixels]>(Pixels == 4 ? 0x016b6de0 : 0x01606dd0)[r.x1 & (Pixels - 1)]),
          top(d1::image_global<uint32_t[4]>(Pixels == 4 ? 0x016b6df0 : 0x016b6db0)[r.y0 & 3]),
          bottom(d1::image_global<uint32_t[4]>(Pixels == 4 ? 0x016b6e00 : 0x016b6dc0)[r.y1 & 3]) {}

    uint32_t row_mask(int i) const {
        return (i == 0 ? top : ~0u) & (i == height - 1 ? bottom : ~0u);
    }
};

D1_GAME_ABI bool merge_coverage(Coverage* dst, const Coverage* src);
D1_GAME_ABI bool coverage_any(const Coverage* coverage, const PixelRect* rect);
D1_GAME_ABI bool coverage_depth(const Coverage* coverage, const PixelRect* rect, const DepthGrid* grid, float threshold);
D1_GAME_ABI void update_depth(const Coverage* coverage, DepthGrid* grid, float value);

}  // namespace umbra
