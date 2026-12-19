// P0066: the executable's malloc replacement on the PC's heap (native/src/host_heap.h). Sony's libc copies
// these hooks into its allocator table at start, so every allocation libc.prx makes for itself or for the
// game reaches the same heap as the executable's own malloc / new imports (which the linker binds to the
// heap directly): one allocator, so any pointer can be freed by any of them. No direct memory, mapping or
// mspace exists; init and finalize have nothing to set up or tear down.
#include "engine/memory/user_malloc.h"

#include "host_heap.h"

namespace d1::engine {

D1_GAME_ABI uint32_t user_malloc_init_enhanced() { return 0; }
D1_ENHANCED(00002450, user_malloc_init_enhanced);

D1_GAME_ABI uint32_t user_malloc_finalize_enhanced() { return 0; }
D1_ENHANCED(00002510, user_malloc_finalize_enhanced);

D1_GAME_ABI void* user_malloc_enhanced(size_t size) { return native_heap_alloc(size); }
D1_ENHANCED(00002550, user_malloc_enhanced);

D1_GAME_ABI void user_free_enhanced(void* p) { native_heap_free(p); }
D1_ENHANCED(00002570, user_free_enhanced);

D1_GAME_ABI void* user_calloc_enhanced(size_t count, size_t size) { return native_heap_calloc(count, size); }
D1_ENHANCED(00002590, user_calloc_enhanced);

D1_GAME_ABI void* user_realloc_enhanced(void* p, size_t size) { return native_heap_realloc(p, size); }
D1_ENHANCED(000025b0, user_realloc_enhanced);

D1_GAME_ABI void* user_memalign_enhanced(size_t align, size_t size) { return native_heap_memalign(align, size); }
D1_ENHANCED(000025d0, user_memalign_enhanced);

D1_GAME_ABI int32_t user_posix_memalign_enhanced(void** out, size_t align, size_t size) {
    return native_heap_posix_memalign(out, align, size);
}
D1_ENHANCED(000025f0, user_posix_memalign_enhanced);

D1_GAME_ABI void* user_reallocalign_enhanced(void* p, size_t size, size_t align) {
    return native_heap_reallocalign(p, size, align);
}
D1_ENHANCED(00002610, user_reallocalign_enhanced);

// The console's statistics are its mspace's (system bytes: the mspace's footprint; in use: its allocated
// chunks). The PC heap reports what it has committed from the PC for both; the request is checked as the
// console's mspace checks it (size 0x28, version 1, else 1).
D1_GAME_ABI int32_t user_malloc_stats_enhanced(MallocManagedSize* stats) {
    if (!stats || stats->size != sizeof(MallocManagedSize) || stats->version != 1) return 1;
    const NativeHeapUse use = native_heap_use();
    stats->max_system_size = use.peak, stats->current_system_size = use.current;
    stats->max_inuse_size = use.peak, stats->current_inuse_size = use.current;
    return 0;
}
D1_ENHANCED(00002630, user_malloc_stats_enhanced);
D1_ENHANCED(00002650, user_malloc_stats_enhanced);  // (the fast form: the same figures)

D1_GAME_ABI size_t user_malloc_usable_size_enhanced(void* p) { return native_heap_usable_size(p); }
D1_ENHANCED(00002670, user_malloc_usable_size_enhanced);

}  // namespace d1::engine
