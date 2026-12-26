#pragma once
#include <cstdint>
#include <limits>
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
    if (primitive != 3 && primitive != 6 && primitive != 7) throw std::invalid_argument("unsupported DX12 primitive");
    const uint64_t n = uint64_t(primitives) * (primitive == 7 ? 4 : 3);
    if (n > std::numeric_limits<uint32_t>::max()) throw std::overflow_error("DX12 vertex count");
    return uint32_t(n);
}
}
