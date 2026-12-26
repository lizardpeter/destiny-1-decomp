// Registry access, and the existing allocator to generate fragmented arenas for free and walk.
#include "engine/memory/small_heap.h"

extern "C" const void* arena_function(uint64_t va) {
    const void* result = nullptr;
    for (auto* e = d1::reconstructed_functions(); e; e = e->next) {
        if (e->va != va || e->enhanced) continue;
        if (result) return nullptr;
        result = e->fn;
    }
    return result;
}

extern "C" void* populate(d1::engine::small_heap::Heap* h, uint64_t bytes) {
    return d1::engine::small_heap::alloc_with(h, bytes, [] {});
}
