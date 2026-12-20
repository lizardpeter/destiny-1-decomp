// resource_pool_destroy (include/engine/tag/resource_pool.h), as the original does it. The file path is a
// proposal (docs/source-tree.md); the names are made up (records/names.tsv).
#include "engine/tag/resource_pool.h"

#include <cstring>

namespace d1::engine {
namespace {
template <class T> T& at(uint64_t p) { return *reinterpret_cast<T*>(p); }
}  // namespace

D1_GAME_ABI void resource_pool_destroy(uint32_t value) {
    const uint64_t root = image_global<uint64_t>(0x01a238b8);
    const uint32_t bit = 1u << (value & 31);
    const uint32_t i = value & 0x3fff;
    const uint64_t word = i >> 5;
    if (!(at<uint32_t>(at<uint64_t>(root + 0x40010) + word * 4) & bit)) return;
    const uint64_t entry = at<uint64_t>(root + 0x402a0) + uint32_t(at<uint32_t>(root + 0x402b0) * i);
    const uint16_t kind = at<uint16_t>(entry + 0x3a);
    using Notify = D1_GAME_ABI void (*)(uint32_t, uint32_t);
    if (const uint64_t cb = image_global<uint64_t>(0x01a238f0)) reinterpret_cast<Notify>(cb)(uint16_t(i), kind);
    if (const uint64_t cb = image_global<uint64_t>(0x01a238f8)) reinterpret_cast<Notify>(cb)(uint16_t(i), kind);
    const uint64_t datum = at<uint64_t>(entry + 0x18);
    game_function<D1_GAME_ABI void(uint64_t)>(0x00075860)(at<uint64_t>(datum));
    at<uint64_t>(datum + 8) = 0, at<uint32_t>(datum + 0x34) = 0xFFFFFFFFu, at<uint8_t>(datum + 0x40) = 0;
    std::memset(reinterpret_cast<void*>(entry + 0x10), 0, 0x20);
    game_function<D1_GAME_ABI bool(uint32_t)>(0x000af8f0)(at<uint16_t>(entry + 0x38));
    at<uint16_t>(entry + 0x38) = 0xFFFF;
    const uint64_t now = image_global<uint64_t>(0x01a238b8);
    const uint64_t node = now + uint64_t(uint16_t(i)) * 0x40;
    const uint16_t prev = at<uint16_t>(node + 0x3e), next = at<uint16_t>(node + 0x3c);
    if (next != 0xFFFF) at<uint16_t>(now + uint64_t(next) * 0x40 + 0x3e) = prev;
    if (prev == 0xFFFF) at<uint16_t>(now + 0x402c2) = next;
    else at<uint16_t>(now + uint64_t(prev) * 0x40 + 0x3c) = next;
    at<uint32_t>(at<uint64_t>(now + 0x40010) + word * 4) &= ~bit;
    std::memset(reinterpret_cast<void*>(node), 0, 0x40);
}
D1_FAITHFUL(0006fbc0, resource_pool_destroy);

}  // namespace d1::engine
