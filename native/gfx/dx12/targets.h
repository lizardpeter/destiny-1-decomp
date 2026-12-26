#pragma once
#include <array>
#include <cmath>
#include <bit>
#include <cstdint>
#include <stdexcept>

namespace d1::dx12 {
struct Bias {
    int32_t units = 0;
    uint32_t slope_bits = 0;
    static Bias make(float units, float slope) {
        const auto value = std::round(double(units));
        if (!std::isfinite(value) || value < INT32_MIN || value > INT32_MAX || !std::isfinite(slope))
            throw std::invalid_argument("invalid DX12 depth bias");
        return {int32_t(value), std::bit_cast<uint32_t>(slope)};
    }
    bool operator==(const Bias&) const = default;
};
// Pipeline compatibility depends on attachment formats, never on which fill
// or back buffer is bound. Zero denotes an absent color attachment.
struct Formats {
    std::array<uint32_t, 4> colors{0xfac00a};
    bool depth = true;
    bool operator==(const Formats&) const = default;
    unsigned count() const {
        unsigned n = 0;
        while (n < colors.size() && colors[n]) ++n;
        for (unsigned i = n; i < colors.size(); ++i)
            if (colors[i]) throw std::invalid_argument("non-contiguous DX12 color targets");
        return n;
    }
};
struct Attachments {
    // The implicit window and its test depth surface have no engine fill.
    static constexpr uint32_t window = 1, window_depth = 0xfffffffe;
    std::array<uint32_t, 4> colors{window};
    uint32_t depth = window_depth;
    bool operator==(const Attachments&) const = default;
};
struct Region {
    int32_t sx, sy, width, height, dx, dy;
    bool fits(uint32_t sw, uint32_t sh, uint32_t dw, uint32_t dh) const {
        return sx >= 0 && sy >= 0 && dx >= 0 && dy >= 0 && width > 0 && height > 0 &&
            uint64_t(sx) + width <= sw && uint64_t(sy) + height <= sh &&
            uint64_t(dx) + width <= dw && uint64_t(dy) + height <= dh;
    }
};
}
