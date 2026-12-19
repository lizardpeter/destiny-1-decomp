// The executable's malloc replacement (include/engine/memory/user_malloc.h), as the console build does it:
// 64 MiB of direct memory allocated and mapped, one mspace made over it, and every hook a call into that
// mspace (Sony's sceLibcMspace*, through the executable's import stubs).
// The file path is a proposal (docs/source-tree.md); the names follow the SDK's convention (records/names.tsv).
#include "engine/memory/user_malloc.h"

namespace d1::engine {
namespace {
void*& space() { return image_global<void*>(kUserMallocSpace); }
int64_t& physical() { return image_global<int64_t>(kUserMallocPhysical); }
template <class F>
F* stub(uint64_t va) { return game_function<F>(va); }
}  // namespace

D1_GAME_ABI uint32_t user_malloc_init() {
    const uint64_t end = stub<D1_GAME_ABI uint64_t()>(0x012aa880)();  // sceKernelGetDirectMemorySize
    if (stub<D1_GAME_ABI int32_t(int64_t, uint64_t, uint64_t, uint64_t, int, int64_t*)>(0x012aa890)(  // AllocateDirectMemory
            0, end, kUserMallocBytes, kUserMallocBytes, 0, &physical()) < 0)
        return 1;
    void* at = nullptr;
    if (stub<D1_GAME_ABI int32_t(void**, uint64_t, int, int, int64_t, uint64_t)>(0x012aa8a0)(  // MapDirectMemory
            &at, kUserMallocBytes, 3, 0, physical(), kUserMallocBytes) < 0)
        return 1;
    space() = stub<D1_GAME_ABI void*(const char*, void*, uint64_t, uint32_t)>(0x012aa8b0)(  // sceLibcMspaceCreate
        "User Malloc", at, kUserMallocBytes, 0);
    return space() == nullptr;
}
D1_FAITHFUL(00002450, user_malloc_init);

D1_GAME_ABI uint32_t user_malloc_finalize() {
    if (space() && stub<D1_GAME_ABI int32_t(void*)>(0x012aa8c0)(space()) != 0) return 1;  // sceLibcMspaceDestroy
    return uint32_t(stub<D1_GAME_ABI int32_t(int64_t, uint64_t)>(0x012aa8d0)(physical(), kUserMallocBytes)) >> 31;  // ReleaseDirectMemory
}
D1_FAITHFUL(00002510, user_malloc_finalize);

D1_GAME_ABI void* user_malloc(size_t size) { return stub<D1_GAME_ABI void*(void*, size_t)>(0x012aa8e0)(space(), size); }
D1_FAITHFUL(00002550, user_malloc);

D1_GAME_ABI void user_free(void* p) { stub<D1_GAME_ABI void(void*, void*)>(0x012aa8f0)(space(), p); }
D1_FAITHFUL(00002570, user_free);

D1_GAME_ABI void* user_calloc(size_t count, size_t size) {
    return stub<D1_GAME_ABI void*(void*, size_t, size_t)>(0x012aa900)(space(), count, size);
}
D1_FAITHFUL(00002590, user_calloc);

D1_GAME_ABI void* user_realloc(void* p, size_t size) {
    return stub<D1_GAME_ABI void*(void*, void*, size_t)>(0x012aa910)(space(), p, size);
}
D1_FAITHFUL(000025b0, user_realloc);

D1_GAME_ABI void* user_memalign(size_t align, size_t size) {
    return stub<D1_GAME_ABI void*(void*, size_t, size_t)>(0x012aa920)(space(), align, size);
}
D1_FAITHFUL(000025d0, user_memalign);

D1_GAME_ABI int32_t user_posix_memalign(void** out, size_t align, size_t size) {
    return stub<D1_GAME_ABI int32_t(void*, void**, size_t, size_t)>(0x012aa930)(space(), out, align, size);
}
D1_FAITHFUL(000025f0, user_posix_memalign);

// (the mspace's own reallocalign takes the alignment before the size)
D1_GAME_ABI void* user_reallocalign(void* p, size_t size, size_t align) {
    return stub<D1_GAME_ABI void*(void*, void*, size_t, size_t)>(0x012aa940)(space(), p, align, size);
}
D1_FAITHFUL(00002610, user_reallocalign);

D1_GAME_ABI int32_t user_malloc_stats(MallocManagedSize* stats) {
    return stub<D1_GAME_ABI int32_t(void*, MallocManagedSize*)>(0x012aa950)(space(), stats);
}
D1_FAITHFUL(00002630, user_malloc_stats);

D1_GAME_ABI int32_t user_malloc_stats_fast(MallocManagedSize* stats) {
    return stub<D1_GAME_ABI int32_t(void*, MallocManagedSize*)>(0x012aa960)(space(), stats);
}
D1_FAITHFUL(00002650, user_malloc_stats_fast);

// (a jump straight into the import: the pointer alone, no mspace)
D1_GAME_ABI size_t user_malloc_usable_size(void* p) { return stub<D1_GAME_ABI size_t(void*)>(0x012aa970)(p); }
D1_FAITHFUL(00002670, user_malloc_usable_size);

}  // namespace d1::engine
