// Hashes for keys and content, 8 bytes at a time (descriptors and keys are hashed for every draw).
#pragma once
#include <cstdint>
#include <cstring>

namespace d1 {

// (h * K1 + v, not h ^ v: with h ^ v, two keys collide whenever their first two values XOR to
// the same thing - (address, size) pairs of vertex ranges, (vs, ps) shader pairs - and a cache
// then hands back another buffer's geometry or another draw's pipeline)
inline uint64_t mix(uint64_t h, uint64_t v) {
    h = (h * 0xC2B2AE3D27D4EB4Full + v) * 0x9E3779B97F4A7C15ull;
    return h ^ (h >> 31);
}
inline uint64_t hash_bytes(const void* p, size_t n, uint64_t h = 0xcbf29ce484222325ull) {
    const uint8_t* b = static_cast<const uint8_t*>(p);
    size_t i = 0;
    for (; i + 8 <= n; i += 8) {
        uint64_t v;
        std::memcpy(&v, b + i, 8);
        h = mix(h, v);
    }
    if (i < n) {
        uint64_t v = 0;
        std::memcpy(&v, b + i, n - i);
        h = mix(h, v ^ (uint64_t(n) << 56));
    }
    return h;
}

}  // namespace d1
