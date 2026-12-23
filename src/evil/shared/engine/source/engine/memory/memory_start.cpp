// The memory manager's start and its tidying (include/engine/memory/memory_start.h). Verified by
// tests/replay/verify_memory_start.py. The file path is a proposal (docs/source-tree.md).
#include "engine/memory/memory_start.h"

namespace d1::engine {
namespace {
void make_mutex(uint64_t* slot) {
    game_function<D1_GAME_ABI int32_t(uint64_t*, const void*, const char*)>(0x012ab130)(slot, nullptr, &image_global<const char>(0x0161395d));  // scePthreadMutexInit
}
}  // namespace

D1_GAME_ABI void memory_start(const MemorySizes* sizes) { memory_start_with(sizes, make_mutex); }
D1_FAITHFUL(000b3820, memory_start);
D1_GAME_ABI void main_heap_make(uint64_t bytes) {
    block_heap_make_with(image_global<BlockHeap>(kMainBlockHeap), bytes, 0x016139c0, make_mutex);  // "Main/Base Heap"
}
D1_FAITHFUL(000b4b30, main_heap_make);
D1_GAME_ABI void scratch_heap_make(uint64_t bytes) {
    block_heap_make_with(image_global<BlockHeap>(kScratchBlockHeap), bytes, 0x016139cf, make_mutex);  // "Scratch Heap"
}
D1_FAITHFUL(000b4c40, scratch_heap_make);
D1_GAME_ABI uint8_t memory_tidy() {
    uint64_t* const mutex = &image_global<uint64_t>(kMemoryMutex);
    memory_tidy_with([&] { game_function<D1_GAME_ABI int32_t(uint64_t*)>(0x012ab110)(mutex); },    // scePthreadMutexLock
                     [&] { game_function<D1_GAME_ABI int32_t(uint64_t*)>(0x012ab120)(mutex); });  // scePthreadMutexUnlock
    return 1;
}
D1_FAITHFUL(000b41b0, memory_tidy);

}  // namespace d1::engine
