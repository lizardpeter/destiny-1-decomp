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
    int32_t submit_count;     // +0x024 command buffers to submit (cmdlist_begin clears it)
    uint8_t final_close;      // +0x028 closed with a nonzero kind (cmdlist_end)
    uint8_t unknown_029[7];
    // +0x030..+0x634 cleared at begin: the command ranges 007db810 records as the list closes
    uint8_t dcb_ranges[0x400];// +0x030
    int32_t dcb_range_count;  // +0x430
    uint8_t ccb_ranges[0xFC]; // +0x434
    int32_t ccb_range_count;  // +0x530
    uint8_t unknown_534[0x100];  // (+0x230 inside dcb_ranges: the constant buffers' addresses, for the submit)
    uint8_t unknown_634[0x730 - 0x634];
    uint32_t count_730;       // +0x730
    uint8_t unknown_734[0xFC];
    uint32_t count_830;       // +0x830
    uint8_t unknown_834[0xFC];
    uint32_t count_930;       // +0x930 (cmdlist_end: the record's slot in the submit ring)
    uint8_t unknown_934[4];
};
static_assert(sizeof(CmdListRecord) == 0x938);
static_assert(offsetof(CmdListRecord, ready) == 0x18 && offsetof(CmdListRecord, dcb_ranges) == 0x30);
static_assert(offsetof(CmdListRecord, dcb_range_count) == 0x430 && offsetof(CmdListRecord, ccb_range_count) == 0x530);
static_assert(offsetof(CmdListRecord, count_930) == 0x930);

// The device's shared globals (*device).
// A flip's timing sample (8 at globals +0x13310): the flip argument, when it was submitted, when the
// display flipped it, and the queue depths then.
struct FlipSample {
    int64_t arg;              // +0x00
    uint64_t submit_tsc;      // +0x08
    uint64_t flip_tsc;        // +0x10 (0 until seen flipped)
    int32_t gc_queue;         // +0x18
    int32_t flip_pending;     // +0x1c
};
static_assert(sizeof(FlipSample) == 0x20);

struct GfxGlobals {
    uint8_t unknown_000[0x80];
    int32_t video_out;        // +0x080 the video-out handle
    uint8_t unknown_084[0x2C];
    int32_t display_buffer;   // +0x0b0 the display buffer the next flip shows
    uint32_t context_index;   // +0x0b4 which of the device's two GfxContexts records next
    uint32_t last_label;      // +0x0b8 the ordering label of the last list closed for a flip
    uint32_t prev_label;      // +0x0bc the one before
    int32_t queued;           // +0x0c0 lists queued
    uint8_t unknown_0c4[4];
    CmdListRecord* ring[64];  // +0x0c8 the submit ring
    uint32_t ring_head;       // +0x2c8
    uint32_t ring_tail;       // +0x2cc the next list to submit
    int32_t ring_count;       // +0x2d0
    uint32_t lock;            // +0x2d4 the scheduler lock id (when threaded)
    uint8_t threaded;         // +0x2d8
    uint8_t unknown_2d9[3];
    uint32_t next_record;     // +0x2dc records used (index of the next one)
    CmdListRecord records[32];// +0x2e0
    uint8_t unknown_129e0[0x13310 - 0x129E0];
    FlipSample samples[8];    // +0x13310
    int64_t sample_count;     // +0x13410
    int64_t flip_count;       // +0x13418 flip arguments handed out
    int64_t last_arg;         // +0x13420 the newest flipped argument measured
    int32_t flip_rate;        // +0x13428 0: every vertical blank, 1: every other
    uint8_t unknown_1342c[4];
    uint64_t last_flip_tsc;   // +0x13430
};
static_assert(offsetof(GfxGlobals, context_index) == 0xB4 && offsetof(GfxGlobals, records) == 0x2E0);
static_assert(offsetof(GfxGlobals, ring) == 0xC8 && offsetof(GfxGlobals, ring_head) == 0x2C8 && offsetof(GfxGlobals, ring_count) == 0x2D0);
static_assert(offsetof(GfxGlobals, threaded) == 0x2D8 && offsetof(GfxGlobals, samples) == 0x13310);
static_assert(offsetof(GfxGlobals, flip_rate) == 0x13428 && offsetof(GfxGlobals, last_flip_tsc) == 0x13430);

// A GfxContext: the device records on one of two, 0xe60 bytes each, at device +0x60. Only the cached
// state the begin invalidates is named.
struct GfxContext {
    uint64_t dcb_begin;       // +0x000 the draw command buffer: where this list's commands start
    uint64_t dcb_end;         // +0x008 its end
    uint64_t dcb_cursor;      // +0x010 the next command
    uint8_t unknown_018[0x68];
    uint64_t ccb_begin;       // +0x080 the constant command buffer, the same way
    uint8_t unknown_088[8];
    uint64_t ccb_cursor;      // +0x090
    uint8_t unknown_098[0x38];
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
static_assert(offsetof(GfxContext, dcb_cursor) == 0x10 && offsetof(GfxContext, ccb_cursor) == 0x90);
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

// cmdlist_end (007dcec0): close the list (kind 1: the frame's last, before a flip): its end label, the
// command ranges, mark it ready and, if it holds commands, queue it in the submit ring and flip the context.
D1_GAME_ABI void cmdlist_end(GfxDevice* device, uint64_t unused, int32_t kind);

// device_submit_queued (007dd060): submit every ready list in the submit ring, in order; a list closed
// for a flip is submitted with the flip, after the flip timing samples are measured.
D1_GAME_ABI bool device_submit_queued(GfxDevice* device);

}  // namespace d1::engine::gfx
