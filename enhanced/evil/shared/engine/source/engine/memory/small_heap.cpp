// P0119: the heap of small blocks says that it has no room by its answer alone: its callers look at that, and nobody at
// the errno the console's set. (The library's numbers are set already: the heap was made.)
#include "engine/memory/small_heap.h"

namespace d1::engine::small_heap {
namespace {
void nothing() {}
}  // namespace

D1_GAME_ABI void* heap_alloc_enhanced(Heap* h, uint64_t bytes) { return alloc_with(h, bytes, nothing); }
D1_ENHANCED(000b5b60, heap_alloc_enhanced);
D1_GAME_ABI void* heap_resize_enhanced(Heap* h, void* memory, uint64_t bytes) { return resize_with(h, memory, bytes, nothing); }
D1_ENHANCED(000b69e0, heap_resize_enhanced);
D1_GAME_ABI void* heap_alloc_aligned_enhanced(Heap* h, uint64_t align, uint64_t bytes) { return alloc_aligned_with(h, align, bytes, nothing); }
D1_ENHANCED(000b6b70, heap_alloc_aligned_enhanced);

}  // namespace d1::engine::small_heap
