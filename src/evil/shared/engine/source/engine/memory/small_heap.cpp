// The heap of small blocks (include/engine/memory/small_heap.h), as the console build has it: when there is no room the
// C library's errno says so. Verified by tests/replay/verify_small_heap.py. The file path is a proposal.
#include "engine/memory/small_heap.h"

namespace d1::engine::small_heap {
namespace {
void no_memory() { *game_function<D1_GAME_ABI int32_t*()>(0x012aaeb0)() = 12; }  // __error; ENOMEM
}  // namespace

D1_GAME_ABI void* heap_alloc(Heap* h, uint64_t bytes) {
    return alloc_with(h, bytes, [] {
        Numbers& n = image_global<Numbers>(kNumbers);
        if (n.magic == 0) {
            n.granularity = n.page = 0x10000, n.map_from = uint64_t(-1), n.trim_at = 0x200000, n.flags = 4;
            n.magic = (game_function<D1_GAME_ABI uint64_t()>(0x00069780)() & ~uint64_t(0xf)) ^ 0x55555558;  // (the time-stamp counter)
        }
        no_memory();
    });
}
D1_FAITHFUL(000b5b60, heap_alloc);
D1_GAME_ABI void* heap_resize(Heap* h, void* memory, uint64_t bytes) { return resize_with(h, memory, bytes, no_memory); }
D1_FAITHFUL(000b69e0, heap_resize);
D1_GAME_ABI void* heap_alloc_aligned(Heap* h, uint64_t align, uint64_t bytes) { return alloc_aligned_with(h, align, bytes, no_memory); }
D1_FAITHFUL(000b6b70, heap_alloc_aligned);

}  // namespace d1::engine::small_heap
