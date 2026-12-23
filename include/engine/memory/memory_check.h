#pragma once
// The engine's look at its own memory for the sign-on report (names made up, records/names.tsv): the sizes of
// the executable's segments and of what is mapped (memory_report_refresh, 00058490, into the report at
// 01a22e98 that 002ae270 copies into its message), and the checks that a range is readable before it is
// hashed (crc32_lanes_update_checked, 002aec30; hash_update_checked, 002aed70); and where a module's code is, when
// the server asks for its hash (module_code_range, 002aee30).
#include <cstddef>
#include <cstdint>

#include "d1/image.h"

namespace d1::engine {

// The report at 01a22e98 (seven words)
struct MemoryReport {
    int64_t segment[4];   // +0x00 four of the executable's segments: end - start (from the globals at 01a1f120)
    int64_t prx_bytes;    // +0x20 bytes of the flexible or direct memory mappings whose name ends in "prx"
    int64_t total;        // +0x28 the four segments and prx_bytes
    int64_t remaining;    // +0x30 0x120000000 less every flexible or direct memory mapping (not read by the report)
};
static_assert(sizeof(MemoryReport) == 0x38 && offsetof(MemoryReport, remaining) == 0x30);
constexpr uint64_t kMemoryReport = 0x01a22e98;
constexpr uint64_t kCodeBytes = 0x18d4394;  // the executable's first segment, from the image's start

// A CRC-32 kept in lanes: with one lane the plain running CRC; with more, the bytes go to the lanes in turn,
// `stride` bytes to each (the reflected polynomial's table at 0265b090, no inversion here).
struct Crc32Lanes {
    uint32_t unknown_0;  // +0x00
    int32_t lanes;       // +0x04
    int32_t stride;      // +0x08
    uint32_t crc[1];     // +0x0c one per lane
};
static_assert(offsetof(Crc32Lanes, crc) == 0x0c);

// 00058490: the report refreshed.
D1_GAME_ABI void memory_report_refresh();
// 002aec30: `bytes` at `p` added to the lanes once all of them are readable; 0, or 0x13 when they are not.
D1_GAME_ABI int32_t crc32_lanes_update_checked(Crc32Lanes* crc, const uint8_t* p, int64_t bytes);
// 002aed70: `bytes` at `p` added to the hash at `context` (0006d960) once all of them are readable; 0, 0x14
// when they are not readable, 0x17 when the hash refuses them.
D1_GAME_ABI int32_t hash_update_checked(void* context, const uint8_t* p, int64_t bytes);

// 002aee30: the first segment (its code) of the module of that name, "" for the first one: 0, or 0x15 when the
// console doesn't tell its modules, 0xa when none is so called (both numbers 0 then). `section` is not read.
D1_GAME_ABI int32_t module_code_range(const char* name, const char* section, uint64_t* start, uint64_t* bytes);

}  // namespace d1::engine
