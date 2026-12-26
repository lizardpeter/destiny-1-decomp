// Proposed layout for the FILE ASYNC IO request manager, 0007bc20..0007c280.
#pragma once
#include "engine/containers/index_list.h"
#include "engine/io/file_platform.h"

namespace d1::engine {

struct FileRequestQueue {
    uint8_t initialized;
    uint8_t unknown_01;
    uint16_t allocation;
    uint16_t reserved;
    uint8_t unknown_06[2];
    IndexListPool* pool;
    IndexChain available;
    IndexChain finished;
    IndexChain active;
    IndexChain groups[4][6];
};
static_assert(offsetof(FileRequestQueue, allocation) == 2 && offsetof(FileRequestQueue, reserved) == 4);
static_assert(offsetof(FileRequestQueue, pool) == 8 && offsetof(FileRequestQueue, available) == 0x10);
static_assert(offsetof(FileRequestQueue, finished) == 0x18 && offsetof(FileRequestQueue, active) == 0x20);
static_assert(offsetof(FileRequestQueue, groups) == 0x28 && sizeof(FileRequestQueue) == 0xe8);

struct FileRequestStorage {
    IndexListPool pool;
    FileRequestEntry entries[1700];
    IndexLink links[1700];
};
static_assert(offsetof(FileRequestStorage, entries) == 0x30 && offsetof(FileRequestStorage, links) == 0x4c610);
static_assert(sizeof(FileRequestStorage) == 0x4e0a0);

}  // namespace d1::engine
