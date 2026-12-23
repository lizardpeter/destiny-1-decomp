// P0119: the memory manager's mutexes are made and taken as the PC's (host_sync.h), like those of its other calls (P0076).
#include "engine/memory/memory_start.h"

#include "host_sync.h"

namespace d1::engine {
namespace {
void make_mutex(uint64_t* slot) { *reinterpret_cast<HostMutex**>(slot) = host_mutex_create(kMutexChecked, "cortex"); }
}  // namespace

D1_GAME_ABI void memory_start_enhanced(const MemorySizes* sizes) { memory_start_with(sizes, make_mutex); }
D1_ENHANCED(000b3820, memory_start_enhanced);
D1_GAME_ABI void main_heap_make_enhanced(uint64_t bytes) {
    block_heap_make_with(image_global<BlockHeap>(kMainBlockHeap), bytes, 0x016139c0, make_mutex);
}
D1_ENHANCED(000b4b30, main_heap_make_enhanced);
D1_GAME_ABI void scratch_heap_make_enhanced(uint64_t bytes) {
    block_heap_make_with(image_global<BlockHeap>(kScratchBlockHeap), bytes, 0x016139cf, make_mutex);
}
D1_ENHANCED(000b4c40, scratch_heap_make_enhanced);
D1_GAME_ABI uint8_t memory_tidy_enhanced() {
    HostMutex* const mutex = host_mutex_at(&image_global<HostMutex*>(kMemoryMutex));
    memory_tidy_with([&] { host_mutex_lock(mutex); }, [&] { host_mutex_unlock(mutex); });
    return 1;
}
D1_ENHANCED(000b41b0, memory_tidy_enhanced);

}  // namespace d1::engine
