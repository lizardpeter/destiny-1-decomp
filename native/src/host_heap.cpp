// The PC's heap for the game's malloc family (host_heap.h): mimalloc, statically linked, alongside the
// host C runtime's own allocator (native code keeps using that; no pointer crosses between the two).
#include "host_heap.h"

#include <bit>
#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <string>
#include <unordered_map>

#include <mimalloc.h>

#include "port.h"
#include "nid.h"

namespace d1 {
namespace {
// the console mspace's alignment rule: a power of two, at least the heap's own (16 bytes)
size_t alignment(size_t align) { return std::bit_ceil(align < 16 ? size_t(16) : align); }
}  // namespace

void* native_heap_alloc(size_t size) { return mi_malloc(size); }
void native_heap_free(void* p) { mi_free(p); }
void* native_heap_calloc(size_t count, size_t size) { return mi_calloc(count, size); }
void* native_heap_realloc(void* p, size_t size) { return mi_realloc(p, size); }
void* native_heap_memalign(size_t align, size_t size) {
    if (align > (size_t(1) << 62)) return nullptr;
    return mi_malloc_aligned(size, alignment(align));
}
int native_heap_posix_memalign(void** out, size_t align, size_t size) {
    if (!align || (align & (sizeof(void*) - 1)) || (align & (align - 1))) return EINVAL;
    void* p = mi_malloc_aligned(size, alignment(align));
    if (!p) return ENOMEM;
    *out = p;
    return 0;
}
void* native_heap_reallocalign(void* p, size_t size, size_t align) {
    if (align > (size_t(1) << 62)) return nullptr;
    return mi_realloc_aligned(p, size, alignment(align));
}
size_t native_heap_usable_size(const void* p) { return p ? mi_usable_size(p) : 0; }
NativeHeapUse native_heap_use() {
    size_t elapsed, user, sys, rss, peak_rss, commit = 0, peak_commit = 0, faults;
    mi_process_info(&elapsed, &user, &sys, &rss, &peak_rss, &commit, &peak_commit, &faults);
    return {commit, peak_commit};
}

namespace {
// The executable's imports, as C and C++ define them. operator new has no new_handler (the executable
// installs none) and no exception to throw across the game's frames: a PC allocation failure is fatal and
// says so in the log.
[[noreturn]] void out_of_memory(size_t size) {
    log("heap: operator new of %zu bytes failed: out of memory", size);
    std::abort();
}
void* operator_new(size_t size) {
    void* p = mi_malloc(size ? size : 1);
    if (!p) out_of_memory(size);
    return p;
}
void* import_malloc(size_t size) { return mi_malloc(size); }
void import_free(void* p) { mi_free(p); }
void* import_memalign(size_t align, size_t size) { return native_heap_memalign(align, size); }
void operator_delete(void* p) { mi_free(p); }
}  // namespace

void* native_heap_import(const char* nid) {
    static const std::unordered_map<std::string, void*> entries{
        {nid_of("malloc"), guest_entry<&import_malloc>()},
        {nid_of("free"), guest_entry<&import_free>()},
        {nid_of("memalign"), guest_entry<&import_memalign>()},
        {nid_of("_Znwm"), guest_entry<&operator_new>()},     // operator new(size_t)
        {nid_of("_Znam"), guest_entry<&operator_new>()},     // operator new[](size_t)
        {nid_of("_ZdlPv"), guest_entry<&operator_delete>()},  // operator delete(void*)
        {nid_of("_ZdaPv"), guest_entry<&operator_delete>()},  // operator delete[](void*)
    };
    const auto it = entries.find(nid);
    return it == entries.end() ? nullptr : it->second;
}

}  // namespace d1
