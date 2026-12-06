// The engine's graphics device and its command-list records, as far as cmdlist_begin (007dcce0) uses them.
// Names made up (records/names.tsv); fields not yet understood are padding.
#pragma once
#include <cstddef>
#include <cstdint>

#include "d1/image.h"

namespace d1::engine::gfx {

// A command-list record: one per list the device begins, 32 of them in the device globals at +0x2e0.
struct CmdListRecord {
    uint8_t unknown_000[0x18];
    int32_t ready;            // +0x018 set when the list is closed and queued (cleared at begin)
    int32_t order_slot;       // +0x01c the ordering system's slot (007ef890 registers it)
    uint32_t context_index;   // +0x020 the GfxContext the list records on
    int32_t unknown_024;      // +0x024
    uint8_t unknown_028;      // +0x028
    uint8_t unknown_029[7];
    uint8_t ranges[0x604];    // +0x030 command ranges, cleared at begin
    uint8_t unknown_634[0x730 - 0x634];
    uint32_t count_730;       // +0x730
    uint8_t unknown_734[0xFC];
    uint32_t count_830;       // +0x830
    uint8_t unknown_834[0xFC];
    uint32_t count_930;       // +0x930
    uint8_t unknown_934[4];
};
static_assert(sizeof(CmdListRecord) == 0x938);
static_assert(offsetof(CmdListRecord, ready) == 0x18 && offsetof(CmdListRecord, ranges) == 0x30);
static_assert(offsetof(CmdListRecord, count_930) == 0x930);

// The device's shared globals (*device).
struct GfxGlobals {
    uint8_t unknown_000[0xB4];
    uint32_t context_index;   // +0x0b4 which of the device's two GfxContexts records next
    uint8_t unknown_0b8[0x2DC - 0xB8];
    uint32_t next_record;     // +0x2dc records used (index of the next one)
    CmdListRecord records[32];// +0x2e0
};
static_assert(offsetof(GfxGlobals, context_index) == 0xB4 && offsetof(GfxGlobals, records) == 0x2E0);

// A GfxContext: the device records on one of two, 0xe60 bytes each, at device +0x60. Only the cached
// state the begin invalidates is named.
struct GfxContext {
    uint8_t unknown_000[0xD0];
    int64_t cached_d0[4];     // +0x0d0..+0x0f0 set to -1 (none) at begin
    uint16_t cached_f0;       // +0x0f0
    uint8_t cached_f2;        // +0x0f2
    uint8_t unknown_0f3[7];
    uint8_t cached_fa[0xC4];  // +0x0fa
    uint8_t unknown_1be[7];
    uint32_t cached_1c5;      // +0x1c5 (unaligned)
    uint16_t cached_1c9;      // +0x1c9
    uint8_t cached_1cb;       // +0x1cb
    uint8_t unknown_1cc[0xE60 - 0x1CC];
} __attribute__((packed));
static_assert(sizeof(GfxContext) == 0xE60);
static_assert(offsetof(GfxContext, cached_d0) == 0xD0 && offsetof(GfxContext, cached_fa) == 0xFA);
static_assert(offsetof(GfxContext, cached_1c5) == 0x1C5 && offsetof(GfxContext, cached_1cb) == 0x1CB);

// The engine's graphics device (one per thread that records: the main one and four workers).
struct GfxDevice {
    GfxGlobals* globals;      // +0x00
    uint8_t unknown_08[0x48];
    GfxContext* context;      // +0x50 the context recording now
    CmdListRecord* record;    // +0x58 the list being recorded
    GfxContext contexts[2];   // +0x60
};
static_assert(offsetof(GfxDevice, context) == 0x50 && offsetof(GfxDevice, contexts) == 0x60);

// cmdlist_begin (007dcce0): take the next record, reset it, register it with the ordering system,
// invalidate the cached state of the context it records on. Returns the record.
D1_GAME_ABI CmdListRecord* cmdlist_begin(GfxDevice* device);

}  // namespace d1::engine::gfx
