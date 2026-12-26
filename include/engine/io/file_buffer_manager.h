// Simple read buffers and the per-group operation limits. Proposed layout, 0007c2a0..0007cf20.
#pragma once
#include <cstring>

#include "engine/io/file_request_queue.h"

namespace d1::engine {
constexpr uint64_t kFileBufferManager = 0x01a23a10;

struct FileBufferManager {
    uint16_t allocation, buffer_allocation;
    uint8_t unknown_04[0xc];
    uint8_t locations[0x80];
    uint8_t accessors[0x80];
    uint16_t limit;
    uint16_t in_flight[4];
    uint16_t fallback_count;
    uint8_t unknown_11c[4];
    IndexListPool pool;
    FileBuffer buffers[4];
    IndexLink links[4];
    IndexChain active;
    uint8_t enabled;
};
static_assert(offsetof(FileBufferManager, buffer_allocation) == 2 && offsetof(FileBufferManager, locations) == 0x10);
static_assert(offsetof(FileBufferManager, accessors) == 0x90 && offsetof(FileBufferManager, limit) == 0x110);
static_assert(offsetof(FileBufferManager, in_flight) == 0x112 && offsetof(FileBufferManager, pool) == 0x120);
static_assert(offsetof(FileBufferManager, buffers) == 0x150 && offsetof(FileBufferManager, links) == 0x1b0);
static_assert(offsetof(FileBufferManager, active) == 0x1c0 && offsetof(FileBufferManager, enabled) == 0x1c8);
static_assert(kFileBufferManager + offsetof(FileBufferManager, pool) == kFileBufferPool);
static_assert(sizeof(FileBuffer) == 0x18 && offsetof(FileBuffer, capacity) == 8);

static_assert(offsetof(FileBufferManager, fallback_count) == 0x11a);

struct FileRequestLocation {
    int32_t handle;
    int32_t state;
    uint8_t unknown_08[4];
    uint32_t category;
};
static_assert(offsetof(FileRequestLocation, state) == 4 && offsetof(FileRequestLocation, category) == 0xc);

inline int32_t file_location_handle(const FileObject& file) {
    static_assert(offsetof(FileObject, unknown_00) == 0);
    int32_t value;
    std::memcpy(&value, file.unknown_00, sizeof(value));
    return value;
}

inline FileRequestLocation* file_location(int32_t handle) {
    return reinterpret_cast<FileRequestLocation*>(const_cast<uint8_t*>(tag_data(handle)));
}

inline int32_t file_transfer_group(uint32_t category) {
    return category < 5 ? image_global<int32_t[5]>(0x015b4da0)[category] : 4;
}

inline uint16_t& file_transfer_count(FileBufferManager& m, int32_t group) {
    // B0348: fallback is one word beyond the four initialized counters.
    return group == 4 ? m.fallback_count : m.in_flight[group];
}

}  // namespace d1::engine
