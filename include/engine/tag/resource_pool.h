// The engine's package resource pools (names made up, records/names.tsv): a table at *01a238b8 of 16,384
// pool nodes (0x40 bytes each: +0x3c next, +0x3e previous in the live list, whose head is +0x402c2), an
// occupancy bitmap (+0x40010), and per pool a descriptor (+0x402a0 base, +0x402b0 stride): +0x18 its datum,
// +0x38 its tag (0xffff: none), +0x3a its kind.
#pragma once

#include <cstdint>

#include "d1/image.h"

namespace d1::engine {

// Whether pool i is live (its occupancy bit).
inline bool resource_pool_occupied(uint32_t i) {
    const uint64_t root = image_global<uint64_t>(0x01a238b8);
    if (!root || i >= 16384) return false;
    const auto* bits = *reinterpret_cast<const uint32_t* const*>(root + 0x40010);
    return bits[i >> 5] >> (i & 31) & 1;
}
// resource_pool_destroy (0006fbc0): pool `value & 0x3fff` destroyed, if live: the two pool callbacks
// (01a238f0, 01a238f8) told (pool, kind), its datum's memory handed to 00075860 (a RET: nothing), the datum
// and descriptor cleared, its tag released (000af8f0), the node unlinked from the live list and cleared, its
// occupancy bit cleared (the table read again after the callbacks, which may change it).
D1_GAME_ABI void resource_pool_destroy(uint32_t value);

}  // namespace d1::engine
