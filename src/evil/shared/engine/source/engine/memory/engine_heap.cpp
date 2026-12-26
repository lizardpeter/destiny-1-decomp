// Allocation and accounting for the two BlockHeaps made by memory_start.
// Proposed path and names. The two small thunks call heap_chunk and heap_usable_size.
// See tests/replay/verify_engine_heap.py.
#include "engine/memory/engine_heap.h"

namespace d1::engine {
namespace {
struct ConsoleMutex {
    void take(BlockHeap* h) { game_function<D1_GAME_ABI int32_t(uint64_t*)>(0x012ab110)(&h->mutex); }
    void leave(BlockHeap* h) { game_function<D1_GAME_ABI int32_t(uint64_t*)>(0x012ab120)(&h->mutex); }
};
}  // namespace

D1_GAME_ABI void* engine_heap_alloc(BlockHeap* h, uint64_t bytes, uint32_t id, uint8_t halt) { return engine_heap_alloc_with(h, bytes, id, halt, ConsoleMutex{}); }
D1_FAITHFUL(01009cb0, engine_heap_alloc);
D1_GAME_ABI void* engine_heap_resize(BlockHeap* h, void* old, uint64_t bytes) { return engine_heap_resize_with(h, old, bytes, ConsoleMutex{}); }
D1_FAITHFUL(01009e00, engine_heap_resize);
D1_GAME_ABI void engine_heap_free(BlockHeap* h, void* p) { return engine_heap_free_with(h, p, ConsoleMutex{}); }
D1_FAITHFUL(01009f70, engine_heap_free);
D1_GAME_ABI void* engine_heap_alloc_aligned(BlockHeap* h, uint64_t bytes, uint32_t bits, uint32_t id, uint8_t halt) { return engine_heap_alloc_aligned_with(h, bytes, bits, id, halt, ConsoleMutex{}); }
D1_FAITHFUL(0100a040, engine_heap_alloc_aligned);

}  // namespace d1::engine
