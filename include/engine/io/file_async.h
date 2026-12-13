// The file async device (01ac4be0): the "FILE ASYNC IO" thread's reader of package data. Requests queued
// on its pending list (+0x300) go into a ring of four slots; each slot reads a block, then takes one of
// the "file async compressed read buffers" for the decompress and hash jobs ("file async decompress
// block", "file async hash block"), then completes its requests. Strings in the binary name the parts;
// the struct and field names are made up (records/names.tsv). Fields not yet understood are padding.
#pragma once
#include <cstddef>
#include <cstdint>

#include "d1/image.h"

namespace d1::engine {

// One slot of the ring (0xb0 bytes). State (+0x88): 1 read to issue, 2 reading, 3 decompress and hash
// (00081800: takes a read buffer and starts the jobs; with none free it stays here), 4 complete its
// requests, 5 done (retired when it is the ring's head), 0 free.
struct FileAsyncSlot {
    uint8_t unknown_00[0x10];
    void* buffer;            // +0x10 the compressed read buffer it holds (none: waiting for one in state 3)
    uint8_t unknown_18[0x70];
    int32_t state;           // +0x88
    uint8_t unknown_8c[0x24];
};
static_assert(sizeof(FileAsyncSlot) == 0xb0);
static_assert(offsetof(FileAsyncSlot, buffer) == 0x10 && offsetof(FileAsyncSlot, state) == 0x88);

struct FileAsyncDevice {
    uint32_t job_queues[2];  // +0x000
    void* read_buffers[4];   // +0x008 the free compressed read buffers (taken ones are null)
    uint8_t unknown_028[8];
    int32_t slot_capacity;   // +0x030 (4)
    int32_t head;            // +0x034 the ring's oldest slot
    int32_t count;           // +0x038 slots in use
    uint8_t unknown_03c[4];
    FileAsyncSlot slots[4];  // +0x040
    uint16_t pending_head;   // +0x300 the pending request list (request ids)
    uint16_t pending_tail;
    int32_t pending_count;   // +0x304
    uint8_t unknown_308[0x18];
    uint8_t enabled;         // +0x320
};
static_assert(offsetof(FileAsyncDevice, read_buffers) == 0x08 && offsetof(FileAsyncDevice, slot_capacity) == 0x30);
static_assert(offsetof(FileAsyncDevice, slots) == 0x40 && offsetof(FileAsyncDevice, pending_head) == 0x300);
static_assert(offsetof(FileAsyncDevice, pending_count) == 0x304 && offsetof(FileAsyncDevice, enabled) == 0x320);

// 00081d20: one sweep of the slot ring from its head, advancing each slot's state machine.
inline void file_async_advance_slots(FileAsyncDevice* d) {
    game_function<D1_GAME_ABI void(FileAsyncDevice*)>(0x00081d20)(d);
}
// 00082140: pending requests into free slots, their reads issued.
inline void file_async_fill_slots(FileAsyncDevice* d) {
    game_function<D1_GAME_ABI void(FileAsyncDevice*)>(0x00082140)(d);
}

}  // namespace d1::engine
