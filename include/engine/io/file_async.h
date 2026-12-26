// The file async device (01ac4be0): the "FILE ASYNC IO" thread's reader of package data. Requests queued
// on its pending list (+0x300) go into a ring of four slots; each slot reads a block, then takes one of
// the "file async compressed read buffers" for the decompress and hash jobs ("file async decompress
// block", "file async hash block"), then completes its requests. Strings in the binary name the parts;
// the struct and field names are made up (records/names.tsv). Fields not yet understood are padding.
#pragma once
#include <cstddef>
#include <cstdint>

#include "d1/image.h"
#include "engine/containers/index_list.h"

namespace d1::engine {

constexpr uint64_t kFileAsyncDevice = 0x01ac4be0;
constexpr uint64_t kFileRequestQueue = 0x01a23920;

struct FileAsyncJob {
    uint32_t word;
    uint16_t index;          // 0xffff: none
    uint16_t unknown_06;
};
static_assert(sizeof(FileAsyncJob) == 8 && offsetof(FileAsyncJob, index) == 4);

struct FileAsyncBlock {
    uint32_t offset;
    uint32_t size;
    uint8_t unknown_08[2];
    uint8_t flags;           // bit 0: needs decompression
    uint8_t unknown_0b[0x15];
};
static_assert(sizeof(FileAsyncBlock) == 0x20 && offsetof(FileAsyncBlock, flags) == 0xa);

struct FileAsyncDestination {
    uint8_t* data;
    uint32_t size;
    uint32_t offset;
};
static_assert(sizeof(FileAsyncDestination) == 0x10 && offsetof(FileAsyncDestination, offset) == 0xc);

// Offsets in the enclosing slot. The job handles and request list survive across polling passes.
struct FileAsyncWork {
    uint8_t unknown_18[0x20];
    uint32_t counter;        // +0x38
    uint32_t unknown_3c;
    uint64_t context;        // +0x40
    FileAsyncJob jobs[2];    // +0x48
    IndexChain requests;     // +0x58
    int32_t file;            // +0x60
    int32_t priority;        // +0x64
    FileAsyncBlock block;    // +0x68
};
static_assert(offsetof(FileAsyncWork, counter) == 0x20 && offsetof(FileAsyncWork, context) == 0x28);
static_assert(offsetof(FileAsyncWork, jobs) == 0x30 && offsetof(FileAsyncWork, requests) == 0x40);
static_assert(offsetof(FileAsyncWork, file) == 0x48 && offsetof(FileAsyncWork, block) == 0x50);

#pragma pack(push, 4)
struct FileAsyncProgress {
    int32_t result;          // +0x8c
    uint8_t retries;         // +0x90
    uint8_t unknown_91;
    uint16_t read_request;   // +0x92
    uint8_t unknown_94[4];
    uint32_t unknown_98;
    uint32_t destination_count;
    uint32_t unknown_a0;
    uint16_t destinations_id;
    uint8_t unknown_a6[2];
    FileAsyncDestination* destinations;  // +0xa8
};
#pragma pack(pop)
static_assert(offsetof(FileAsyncProgress, retries) == 4 && offsetof(FileAsyncProgress, read_request) == 6);
static_assert(offsetof(FileAsyncProgress, destination_count) == 0x10);
static_assert(offsetof(FileAsyncProgress, destinations_id) == 0x18 && offsetof(FileAsyncProgress, destinations) == 0x1c);

// One slot of the ring (0xb0 bytes). State (+0x88): 1 read to issue, 2 reading, 3 decompress and hash
// (00081800: takes a read buffer and starts the jobs; with none free it stays here), 4 complete its
// requests, 5 done (retired when it is the ring's head), 0 free.
struct FileAsyncSlot {
    union {
        uint8_t unknown_00[0x10];
        uint8_t* read_data;
    };
    void* buffer;            // +0x10 the compressed read buffer it holds (none: waiting for one in state 3)
    union {
        uint8_t unknown_18[0x70];
        FileAsyncWork work;
    };
    int32_t state;           // +0x88
    union {
        uint8_t unknown_8c[0x24];
        FileAsyncProgress progress;
    };
};
static_assert(sizeof(FileAsyncSlot) == 0xb0);
static_assert(offsetof(FileAsyncSlot, buffer) == 0x10 && offsetof(FileAsyncSlot, state) == 0x88);

static_assert(offsetof(FileAsyncSlot, work) == 0x18 && offsetof(FileAsyncSlot, progress) == 0x8c);

struct FileAsyncPools {
    uint16_t data_id, buffers_id;
    uint8_t unknown_30c[4];
    uint8_t* data;
    uint8_t* buffers;
};
static_assert(offsetof(FileAsyncPools, data) == 8 && offsetof(FileAsyncPools, buffers) == 0x10);

struct FileAsyncDevice {
    uint32_t job_queues[2];  // +0x000
    void* read_buffers[4];   // +0x008 the free compressed read buffers (taken ones are null)
    union {
        uint8_t unknown_028[8];
        uint32_t pause_count;
    };
    int32_t slot_capacity;   // +0x030 (4)
    int32_t head;            // +0x034 the ring's oldest slot
    int32_t count;           // +0x038 slots in use
    uint8_t unknown_03c[4];
    FileAsyncSlot slots[4];  // +0x040
    uint16_t pending_head;   // +0x300 the pending request list (request ids)
    uint16_t pending_tail;
    int32_t pending_count;   // +0x304
    union {
        uint8_t unknown_308[0x18];
        FileAsyncPools pools;
    };
    uint8_t enabled;         // +0x320
};
static_assert(offsetof(FileAsyncDevice, read_buffers) == 0x08 && offsetof(FileAsyncDevice, slot_capacity) == 0x30);
static_assert(offsetof(FileAsyncDevice, slots) == 0x40 && offsetof(FileAsyncDevice, pending_head) == 0x300);
static_assert(offsetof(FileAsyncDevice, pending_count) == 0x304 && offsetof(FileAsyncDevice, enabled) == 0x320);

static_assert(offsetof(FileAsyncDevice, pause_count) == 0x28 && offsetof(FileAsyncDevice, pools) == 0x308);
static_assert(sizeof(FileAsyncDevice) == 0x328);

// 000813e0 and 00081d20 share these reset sequences. Retirement does not clear the
// destination allocation, context, request list or attached read data.
inline void file_async_clear_counter(FileAsyncSlot& slot) {
    auto& word = slot.work.counter;
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
    auto old = __atomic_load_n(&word, __ATOMIC_RELAXED);
    while (!__atomic_compare_exchange_n(&word, &old, 0, false, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST)) {}
}

inline void file_async_reset_slot(FileAsyncSlot& slot) {
    slot.work.file = -1;
    slot.work.priority = -1;
    slot.work.jobs[1] = {0, 0xffff, 0};
    slot.work.jobs[0] = {0, 0xffff, 0};
    file_async_clear_counter(slot);
    slot.progress.destination_count = 0;
    slot.progress.unknown_a0 = 0;
    slot.progress.unknown_98 = 0;
    slot.work.block = {};
    slot.state = 0;
    slot.progress.result = 1;
    slot.progress.read_request = 0xffff;
    slot.progress.retries = 0;
    slot.work.unknown_3c = 0;
}

// 00081d20: one sweep of the slot ring from its head, advancing each slot's state machine.
inline void file_async_advance_slots(FileAsyncDevice* d) {
    game_function<D1_GAME_ABI void(FileAsyncDevice*)>(0x00081d20)(d);
}
// 00082140: pending requests into free slots, their reads issued.
inline void file_async_fill_slots(FileAsyncDevice* d) {
    game_function<D1_GAME_ABI void(FileAsyncDevice*)>(0x00082140)(d);
}

}  // namespace d1::engine
