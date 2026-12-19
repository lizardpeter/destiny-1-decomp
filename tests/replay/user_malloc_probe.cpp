// The probe for verify_user_malloc.py: the reconstructions of the executable's user-malloc hooks
// (00002450..00002670, engine/memory/user_malloc.cpp) and their enhanced overrides; a stand-in for the
// console calls they make (kernel direct memory and Sony's mspace, answers from the case's seed, every call
// logged), and for the PC heap the enhanced overrides call (logged the same way, so a hook that hands the
// heap the request the original hands its mspace leaves the same log).
#include <cstdint>
#include <cstring>

#include "engine/memory/user_malloc.h"
#include "host_heap.h"

using d1::engine::MallocManagedSize;

namespace d1::engine {
D1_GAME_ABI uint32_t user_malloc_init_enhanced();
D1_GAME_ABI uint32_t user_malloc_finalize_enhanced();
D1_GAME_ABI void* user_malloc_enhanced(size_t);
D1_GAME_ABI void user_free_enhanced(void*);
D1_GAME_ABI void* user_calloc_enhanced(size_t, size_t);
D1_GAME_ABI void* user_realloc_enhanced(void*, size_t);
D1_GAME_ABI void* user_memalign_enhanced(size_t, size_t);
D1_GAME_ABI int32_t user_posix_memalign_enhanced(void**, size_t, size_t);
D1_GAME_ABI void* user_reallocalign_enhanced(void*, size_t, size_t);
D1_GAME_ABI int32_t user_malloc_stats_enhanced(MallocManagedSize*);
D1_GAME_ABI size_t user_malloc_usable_size_enhanced(void*);
}  // namespace d1::engine

namespace {
uint64_t g_seed, g_log, g_heap_log;
bool g_succeed;
uint64_t next() { return g_seed = g_seed * 6364136223846793005ull + 1442695040888963407ull, g_seed >> 11; }
void log(uint64_t v) { g_log = (g_log ^ v) * 0x100000001B3ull; }
// the request alone (what is asked of the allocator, the mspace handle left out), shared by the console's
// mspace and the PC heap
void request(uint64_t v) { g_heap_log = (g_heap_log ^ v) * 0x100000001B3ull; }
int32_t result() { return g_succeed || next() % 4 ? 0 : int32_t(0x8002000C); }
uint64_t answer() { return next() & ~0xFull; }
uint64_t text(const char* s) {
    uint64_t h = 0xcbf29ce484222325ull;
    for (; *s; ++s) h = (h ^ uint8_t(*s)) * 0x100000001B3ull;
    return h;
}
alignas(16) MallocManagedSize g_stats;
}  // namespace

// the console (the executable's import stubs are patched to these)
D1_GAME_ABI uint64_t k_dmsize() { log(1); return 0x150000000ull + (next() & 0xFFFF0000ull); }
D1_GAME_ABI int32_t k_alloc(int64_t start, uint64_t end, uint64_t len, uint64_t align, int type, int64_t* phys) {
    log(2), log(start), log(end), log(len), log(align), log(uint64_t(type)), log(uint64_t(phys));
    const int32_t r = result();
    if (!r) *phys = int64_t(next() & ~0xFFFFull);
    return r;
}
D1_GAME_ABI int32_t k_map(void** addr, uint64_t len, int prot, int flags, int64_t phys, uint64_t align) {
    log(3), log(uint64_t(*addr)), log(len), log(uint64_t(prot)), log(uint64_t(flags)), log(uint64_t(phys)), log(align);
    const int32_t r = result();
    if (!r) *addr = reinterpret_cast<void*>(0x200000000ull + (next() & 0xFFFF0000ull));
    return r;
}
D1_GAME_ABI int32_t k_release(int64_t phys, uint64_t len) { log(4), log(uint64_t(phys)), log(len); return result(); }
D1_GAME_ABI void* m_create(const char* name, void* base, uint64_t size, uint32_t flags) {
    log(5), log(text(name)), log(uint64_t(base)), log(size), log(flags);
    return next() % 4 ? reinterpret_cast<void*>(answer()) : nullptr;
}
D1_GAME_ABI int32_t m_destroy(void* m) { log(6), log(uint64_t(m)); return next() % 4 ? 0 : 1; }
D1_GAME_ABI void* m_malloc(void* m, size_t n) { log(7), log(uint64_t(m)), request(7), request(n); return (void*)answer(); }
D1_GAME_ABI void m_free(void* m, void* p) { log(8), log(uint64_t(m)), request(8), request(uint64_t(p)); }
D1_GAME_ABI void* m_calloc(void* m, size_t c, size_t n) {
    log(9), log(uint64_t(m)), request(9), request(c), request(n);
    return (void*)answer();
}
D1_GAME_ABI void* m_realloc(void* m, void* p, size_t n) {
    log(10), log(uint64_t(m)), request(10), request(uint64_t(p)), request(n);
    return (void*)answer();
}
D1_GAME_ABI void* m_memalign(void* m, size_t a, size_t n) {
    log(11), log(uint64_t(m)), request(11), request(a), request(n);
    return (void*)answer();
}
D1_GAME_ABI int32_t m_posix_memalign(void* m, void** out, size_t a, size_t n) {
    log(12), log(uint64_t(m)), request(12), request(uint64_t(out)), request(a), request(n);
    *out = (void*)answer();
    return int32_t(next() % 3) * 11;  // 0, EINVAL 22, ENOMEM... (any)
}
// (the mspace's reallocalign: alignment before size)
D1_GAME_ABI void* m_reallocalign(void* m, void* p, size_t a, size_t n) {
    log(13), log(uint64_t(m)), request(13), request(uint64_t(p)), request(n), request(a);
    return (void*)answer();
}
D1_GAME_ABI int32_t m_stats(void* m, MallocManagedSize* s) { log(14), log(uint64_t(m)), log(uint64_t(s)); return int32_t(next() % 2); }
D1_GAME_ABI int32_t m_stats_fast(void* m, MallocManagedSize* s) { log(15), log(uint64_t(m)), log(uint64_t(s)); return int32_t(next() % 2); }
D1_GAME_ABI size_t m_usable(void* p) { log(16), request(16), request(uint64_t(p)); return answer(); }

// the PC's heap (host_heap.h), for the enhanced overrides: the same requests in the same order
namespace d1 {
void* native_heap_alloc(size_t n) { request(7), request(n); return (void*)answer(); }
void native_heap_free(void* p) { request(8), request(uint64_t(p)); }
void* native_heap_calloc(size_t c, size_t n) { request(9), request(c), request(n); return (void*)answer(); }
void* native_heap_realloc(void* p, size_t n) { request(10), request(uint64_t(p)), request(n); return (void*)answer(); }
void* native_heap_memalign(size_t a, size_t n) { request(11), request(a), request(n); return (void*)answer(); }
int native_heap_posix_memalign(void** out, size_t a, size_t n) {
    request(12), request(uint64_t(out)), request(a), request(n);
    *out = (void*)answer();
    return int(next() % 3) * 11;
}
void* native_heap_reallocalign(void* p, size_t n, size_t a) { request(13), request(uint64_t(p)), request(n), request(a); return (void*)answer(); }
size_t native_heap_usable_size(const void* p) { request(16), request(uint64_t(p)); return answer(); }
NativeHeapUse native_heap_use() { return {0x1234000, 0x5678000}; }
}  // namespace d1

extern "C" {
uint64_t probe_fn(int i) {
    const void* f[] = {(void*)&k_dmsize, (void*)&k_alloc, (void*)&k_map, (void*)&k_release, (void*)&m_create,
                       (void*)&m_destroy, (void*)&m_malloc, (void*)&m_free, (void*)&m_calloc, (void*)&m_realloc,
                       (void*)&m_memalign, (void*)&m_posix_memalign, (void*)&m_reallocalign, (void*)&m_stats,
                       (void*)&m_stats_fast, (void*)&m_usable};
    return uint64_t(f[i]);
}
uint64_t probe_log() { return g_log; }
uint64_t probe_heap_log() { return g_heap_log; }
uint64_t probe_stats() { return uint64_t(&g_stats); }
void probe_case(uint64_t seed, bool succeed) { g_seed = seed, g_log = 0, g_heap_log = 0, g_succeed = succeed; }

// The reconstruction (side 0: faithful, 1: enhanced) of hook `which`, with up to three arguments.
uint64_t recon(int side, int which, uint64_t a, uint64_t b, uint64_t c) {
    using namespace d1::engine;
    void* pa = reinterpret_cast<void*>(a);
    auto* ps = reinterpret_cast<MallocManagedSize*>(a);
    if (side == 0) switch (which) {
        case 0: return user_malloc_init();
        case 1: return user_malloc_finalize();
        case 2: return uint64_t(user_malloc(a));
        case 3: user_free(pa); return 0;
        case 4: return uint64_t(user_calloc(a, b));
        case 5: return uint64_t(user_realloc(pa, b));
        case 6: return uint64_t(user_memalign(a, b));
        case 7: return uint32_t(user_posix_memalign(reinterpret_cast<void**>(a), b, c));
        case 8: return uint64_t(user_reallocalign(pa, b, c));
        case 9: return uint32_t(user_malloc_stats(ps));
        case 10: return uint32_t(user_malloc_stats_fast(ps));
        case 11: return user_malloc_usable_size(pa);
    }
    switch (which) {
    case 0: return user_malloc_init_enhanced();
    case 1: return user_malloc_finalize_enhanced();
    case 2: return uint64_t(user_malloc_enhanced(a));
    case 3: user_free_enhanced(pa); return 0;
    case 4: return uint64_t(user_calloc_enhanced(a, b));
    case 5: return uint64_t(user_realloc_enhanced(pa, b));
    case 6: return uint64_t(user_memalign_enhanced(a, b));
    case 7: return uint32_t(user_posix_memalign_enhanced(reinterpret_cast<void**>(a), b, c));
    case 8: return uint64_t(user_reallocalign_enhanced(pa, b, c));
    case 9: case 10: return uint32_t(user_malloc_stats_enhanced(ps));
    case 11: return user_malloc_usable_size_enhanced(pa);
    }
    return 0;
}
}
