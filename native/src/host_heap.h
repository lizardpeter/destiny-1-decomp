#pragma once
// The PC's heap for the game's own malloc family: one allocator (mimalloc, host_heap.cpp) behind the
// engine's user-malloc hooks (enhanced/.../engine/memory/user_malloc.cpp) and the executable's malloc,
// free, memalign, new and delete imports, so a pointer from any of them can be freed by any other. No
// console memory, mspace or Sony error codes: C semantics (an alignment that is not a power of two is
// rounded up to one, as the console's mspace does; posix_memalign answers EINVAL / ENOMEM).
#include <cstddef>
#include <cstdint>

namespace d1 {

void* native_heap_alloc(size_t size);
void native_heap_free(void* p);
void* native_heap_calloc(size_t count, size_t size);
void* native_heap_realloc(void* p, size_t size);
void* native_heap_memalign(size_t align, size_t size);
int native_heap_posix_memalign(void** out, size_t align, size_t size);
void* native_heap_reallocalign(void* p, size_t size, size_t align);
size_t native_heap_usable_size(const void* p);
// Memory the heap has from the PC (committed), now and at its peak.
struct NativeHeapUse { uint64_t current, peak; };
NativeHeapUse native_heap_use();

// The executable's allocator imports that go straight to the heap (malloc, free, memalign, operator
// new / delete and their array forms), by NID; nullptr for any other.
void* native_heap_import(const char* nid);

}  // namespace d1
