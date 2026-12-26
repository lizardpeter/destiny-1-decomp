#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>

namespace d1::dx12 {
// Sampler tags are converted once on publication. Normalise the asset fields
// before interning, so unused bits do not consume descriptor heap entries.
struct SamplerState {
    enum Address : uint8_t { Repeat, Mirror, Edge, Once, Border };
    std::array<Address, 3> address;
    uint8_t border, anisotropy;
    bool min_linear, mag_linear, mip_linear;
    int16_t bias;
    uint16_t low, high;
    bool operator==(const SamplerState&) const = default;
    static SamplerState asset(const void* data) {
        uint32_t s[4];
        std::memcpy(s, data, sizeof s);
        SamplerState a{};
        constexpr Address modes[] = {Repeat, Mirror, Edge, Once, Border, Once, Border, Once};
        for (unsigned i = 0; i < 3; ++i) a.address[i] = modes[(s[0] >> (3 * i)) & 7];
        a.border = uint8_t(s[3] >> 30);
        if (a.border == 3) a.border = 0;
        const unsigned mag = (s[2] >> 20) & 3, min = (s[2] >> 22) & 3, mip = (s[2] >> 26) & 3;
        a.anisotropy = (mag >= 2 || min >= 2) ? 1u << std::min((s[0] >> 9) & 7u, 4u) : 1;
        a.min_linear = min & 1;
        a.mag_linear = mag & 1;
        a.mip_linear = mip == 2;
        a.bias = int16_t(std::clamp(int(s[2] & 0x3fff) - ((s[2] & 0x2000) ? 0x4000 : 0), -4095, 4095));
        a.low = s[1] & 0xfff;
        a.high = mip ? std::max(a.low, uint16_t((s[1] >> 12) & 0xfff)) : a.low;
        return a;
    }
};
struct Sampler {
    uint32_t descriptor, reserved[2], mark;
    static constexpr uint32_t tag = 0x53313244;
};
static_assert(sizeof(Sampler) == 16);
}
