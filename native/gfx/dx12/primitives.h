#pragma once
#include <cstdint>
#include <limits>
#include <cstring>
#include <span>
#include <stdexcept>

namespace d1::dx12 {
inline constexpr uint32_t quad_capacity = 16384;
inline void make_quad_indices(std::span<uint16_t> out) {
    if (out.size() != quad_capacity * 6) throw std::invalid_argument("wrong quad index buffer size");
    for (uint32_t q = 0; q < quad_capacity; ++q) {
        const uint16_t i = uint16_t(q * 4);
        auto* p = out.data() + q * 6;
        p[0] = i;
        p[1] = i + 1;
        p[2] = i + 2;
        p[3] = i;
        p[4] = i + 2;
        p[5] = i + 3;
    }
}
// The enhanced inline and shared-index entry points pass primitive counts.
// Ordinary draws already supply the number of vertices or indices.
inline uint32_t vertex_count(uint32_t primitive, int32_t primitives) {
    if (primitives < 0) throw std::invalid_argument("negative primitive count");
    if (primitive >= 8) throw std::invalid_argument("unsupported DX12 primitive");
    if (!primitives) return 0;
    constexpr unsigned mul[] = {1,2,1,3,1,1,3,4}, add[] = {0,0,1,0,2,2,0,0};
    const uint64_t n = uint64_t(primitives) * mul[primitive] + add[primitive];
    if (n > std::numeric_limits<uint32_t>::max()) throw std::overflow_error("DX12 vertex count");
    return uint32_t(n);
}

// Engine order from the 01.33 primitive table. Fans and quads lower to
// triangle lists. Only strips need hardware restart in the pipeline.
enum class Assembly : uint8_t { Triangles, Points, Lines, Lines16, Lines32, Triangles16, Triangles32, TrianglePatches };
inline void check_triangle_patch(uint32_t n, bool indexed, uint32_t first, uint32_t available) {
    if (n % 3) throw std::invalid_argument("incomplete triangle patch");
    if (indexed && (first > available || n > available - first))
        throw std::out_of_range("patch indices exceed buffer");
}
inline Assembly assembly(uint32_t prim, bool indexed, bool wide) {
    switch (prim) {
    case 0: return Assembly::Points;
    case 1: return Assembly::Lines;
    case 2: return !indexed ? Assembly::Lines : wide ? Assembly::Lines32 : Assembly::Lines16;
    case 5: if (indexed) return wide ? Assembly::Triangles32 : Assembly::Triangles16;
            [[fallthrough]];
    case 3: case 4: case 6: case 7: return Assembly::Triangles;
    default: throw std::invalid_argument("unsupported DX12 topology");
    }
}
inline uint32_t expanded_capacity(bool fan, uint32_t n) {
    if (!fan && n % 4) throw std::invalid_argument("incomplete quad");
    const uint64_t count = fan ? (n > 2 ? uint64_t(n - 2) * 3 : 0) : uint64_t(n / 4) * 6;
    if (count > (UINT32_MAX - 255) / sizeof(uint32_t)) throw std::overflow_error("DX12 index expansion");
    return uint32_t(count);
}
// A null source denotes consecutive vertices. Each restart starts a new
// fan with its own anchor. Partial fans produce no triangles.
template<class T>
uint32_t expand_triangles(std::span<uint32_t> out, const uint8_t* src, uint32_t n, bool fan) {
    if (out.size() < expanded_capacity(fan, n)) throw std::out_of_range("short DX12 index output");
    auto read = [&](uint32_t i) -> uint32_t {
        if (!src) return i;
        T value;
        std::memcpy(&value, src + size_t(i) * sizeof(T), sizeof(T));
        return value;
    };
    uint32_t used = 0;
    if (fan) {
        uint32_t anchor = 0, last = 0, length = 0;
        for (uint32_t i = 0; i < n; ++i) {
            const auto v = read(i);
            if (src && v == std::numeric_limits<T>::max()) { length = 0; continue; }
            if (!length) anchor = v;
            if (length >= 2) {
                out[used++] = anchor;
                out[used++] = last;
                out[used++] = v;
            }
            last = v;
            ++length;
        }
    } else for (uint32_t i = 0; i < n; i += 4) {
        const auto a = read(i), c = read(i + 2);
        out[used++] = a;
        out[used++] = read(i + 1);
        out[used++] = c;
        out[used++] = a;
        out[used++] = c;
        out[used++] = read(i + 3);
    }
    return used;
}
}
