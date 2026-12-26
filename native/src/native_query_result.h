#pragma once
#include <atomic>
#include <cstdint>
#include <stdexcept>

namespace d1 {
// A guarded completion destination captured by the engine. The renderer
// never uses the destination address to find or name a query.
struct NativeQueryResult {
    uint64_t address = 0, mapping = 0;
    void (*publish)(uint64_t, uint64_t, uint64_t) = nullptr;
};
// The engine reads eight pairs of start/end counters with bit 63 set
// on completion. D3D12 gives the difference directly in one value.
inline void publish_samples(uint64_t* out, uint64_t samples) {
    constexpr uint64_t valid = 1ull << 63;
    for (int i = 0; i < 15; ++i)
        std::atomic_ref(out[i]).store(valid | (i == 1 ? samples : 0), std::memory_order_relaxed);
    std::atomic_ref(out[15]).store(valid, std::memory_order_release);
}
namespace dx12 {
constexpr uint32_t query_count = 1024;
inline uint32_t query_token(uint64_t epoch, uint32_t slot) {
    return uint32_t(epoch % 0x3fffff + 1) * query_count + slot;
}
inline uint32_t query_slot(uint64_t epoch, uint32_t token) {
    const auto slot = token % query_count;
    if (query_token(epoch, slot) != token) throw std::logic_error("expired DX12 query");
    return slot;
}
}
}
