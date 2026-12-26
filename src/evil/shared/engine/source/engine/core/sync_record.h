// Shared prefix of the synchronization records, including type 6.
#pragma once
#include <cstddef>
#include <cstdint>
#include <immintrin.h>

namespace d1::engine::sync {
struct SyncHeader {
    uint32_t handle, flags, result, unknown_0c;
    uint32_t owner, state;
};
static_assert(offsetof(SyncHeader, result) == 8 && offsetof(SyncHeader, owner) == 16 && sizeof(SyncHeader) == 24);

inline void atomic_store_loop(uint32_t& word, uint32_t value) {
    uint32_t expected = __atomic_load_n(&word, __ATOMIC_RELAXED);
    while (!__atomic_compare_exchange_n(&word, &expected, value, false, __ATOMIC_SEQ_CST, __ATOMIC_RELAXED)) {}
}

inline void initialize(SyncHeader& header, uint32_t handle, uint32_t result) {
    header.handle = handle;
    header.result = UINT32_MAX;
    header.flags = 0;
    atomic_store_loop(header.owner, UINT32_MAX);
    atomic_store_loop(header.state, 0);
    header.result = result;
}
}  // namespace d1::engine::sync
