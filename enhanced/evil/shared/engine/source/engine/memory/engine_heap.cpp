// P0153: the engine heap's allocations take the PC's mutex (host_sync.h), the one memory_start makes for it (P0119).
#include "engine/memory/engine_heap.h"

#include "host_sync.h"

namespace d1::engine {
namespace {
struct PcMutex {
    HostMutex* held = nullptr;
    void take(BlockHeap* h) { host_mutex_lock(held = host_mutex_at(reinterpret_cast<HostMutex**>(&h->mutex))); }
    void leave(BlockHeap*) { host_mutex_unlock(held); }
};
}  // namespace

D1_GAME_ABI void* engine_heap_alloc_enhanced(BlockHeap* h, uint64_t bytes, uint32_t id, uint8_t halt) { return engine_heap_alloc_with(h, bytes, id, halt, PcMutex{}); }
D1_ENHANCED(01009cb0, engine_heap_alloc_enhanced);
D1_GAME_ABI void* engine_heap_resize_enhanced(BlockHeap* h, void* old, uint64_t bytes) { return engine_heap_resize_with(h, old, bytes, PcMutex{}); }
D1_ENHANCED(01009e00, engine_heap_resize_enhanced);
D1_GAME_ABI void engine_heap_free_enhanced(BlockHeap* h, void* p) { return engine_heap_free_with(h, p, PcMutex{}); }
D1_ENHANCED(01009f70, engine_heap_free_enhanced);
D1_GAME_ABI void* engine_heap_alloc_aligned_enhanced(BlockHeap* h, uint64_t bytes, uint32_t bits, uint32_t id, uint8_t halt) { return engine_heap_alloc_aligned_with(h, bytes, bits, id, halt, PcMutex{}); }
D1_ENHANCED(0100a040, engine_heap_alloc_aligned_enhanced);

}  // namespace d1::engine
