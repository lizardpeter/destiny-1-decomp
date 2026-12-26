#pragma once
#include <algorithm>
#include <array>
#include <bit>
#include <cstdint>
#include <cstring>
#include <stdexcept>

namespace d1::dx12 {
// The engine copies texture objects by value, including into saved views.
// A copy never holds a COM pointer and cannot revive an evicted allocation.
struct Texture {
    static constexpr uint32_t tag = 0x31545844;
    uint32_t mark = 0, slot = 0;
    uint64_t generation = 0;
    static Texture read(const void* object) {
        Texture t{};
        if (object) std::memcpy(&t, object, sizeof t);
        return t;
    }
};
static_assert(sizeof(Texture) == 16);

struct Surface {
    uint32_t format, width, height, mips;
    uint32_t code() const { return format & 63; }
    uint32_t type() const { return format >> 8 & 15; }
    bool blocks() const { return code() >= 35 && code() <= 41; }
    unsigned unit() const {
        const auto t = type();
        switch (code()) {
        case 1: return t <= 1 ? 1 : 0;
        case 2: case 3: return t <= 1 || (t == 7 && code() == 2) ? 2 : 0;
        case 4: return t == 7 ? 4 : 0;
        case 5: return t <= 1 || t == 7 ? 4 : 0;
        case 10: return t <= 1 || t == 9 ? 4 : 0;
        case 12: return t <= 1 || t == 7 ? 8 : 0;
        case 14: return t == 7 ? 16 : 0;
        case 35: return t == 0 || t == 9 ? 8 : 0;
        case 36: case 37: case 41: return t == 0 || t == 9 ? 16 : 0;
        case 38: return t <= 1 ? 8 : 0;
        case 39: return t <= 1 ? 16 : 0;
        case 40: return t <= 1 || t == 7 ? 16 : 0;
        default: return 0;
        }
    }
    static unsigned extent(unsigned size, unsigned level, bool compressed) {
        const auto n = level < 32 ? size >> level : 0;
        return std::max(1u, compressed ? (n + 3) / 4 : n);
    }
    unsigned pitch(unsigned level) const { return unit() * extent(width, level, blocks()); }
    unsigned rows(unsigned level) const { return extent(height, level, blocks()); }
    uint64_t bytes() const {
        if (!width || !height || width > 16384 || height > 16384 || !mips ||
            mips > unsigned(std::bit_width(std::max(width, height))) || !unit()) return 0;
        if (blocks() && ((width | height) & 3)) return 0;
        for (unsigned i = 0; i < 4; ++i) {
            const auto select = format >> (12 + 3 * i) & 7;
            if (select == 2 || select == 3) return 0;
        }
        uint64_t n = 0;
        for (unsigned i = 0; i < mips; ++i) n += uint64_t(pitch(i)) * rows(i);
        return n;
    }
    // The engine selects 0, 1 and X..W as 0, 1 and 4..7. D3D12 encodes
    // X..W first, then the two constants. Bit 12 is always set.
    unsigned mapping() const {
        unsigned result = 1u << 12;
        for (unsigned i = 0; i < 4; ++i) result |= (((format >> (12 + 3*i)) & 7) ^ 4) << (3*i);
        return result;
    }
    void check_rows(uint32_t stride, uint32_t row_bytes, uint32_t n) const {
        if (!unit() || blocks() || !row_bytes || row_bytes > pitch(0) || row_bytes % unit() ||
            !n || n > height || (stride && stride < row_bytes))
            throw std::invalid_argument("bad DX12 texture rows");
    }
};
}
