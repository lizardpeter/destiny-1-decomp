#pragma once
// The PC's own reservations (native_memory_reserve): their alignment, the address they are kept below
// (1 << 40, as every earlier mapping of the runtime), and range overlap.
#include <cstdint>

namespace d1::asset_region {
constexpr uint64_t alignment=0x10000;
constexpr uint64_t address_limit=uint64_t(1)<<40;
constexpr bool overlaps(uint64_t a,uint64_t n,uint64_t b,uint64_t m) {
    return n&&m&&(a<=b?b-a<n:a-b<m);
}
} // namespace d1::asset_region
