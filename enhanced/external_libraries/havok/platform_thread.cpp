// P0118: Havok's locks are the PC's (host_sync.h). A critical section holds a HostMutex and a semaphore a HostSemaphore, which
// keeps the count. The engine's thread-safe allocator for Havok's cloth locks it directly.
#include "external_libraries/havok/platform_thread.h"

#include "host_sync.h"

namespace d1::havok {
namespace {
HostMutex* mutex(CriticalSection& c) { return host_mutex_at(reinterpret_cast<HostMutex**>(&c.mutex)); }
HostSemaphore*& semaphore(Semaphore* s) { return *reinterpret_cast<HostSemaphore**>(&s->mutex); }

void enter(CriticalSection& c) {
    HostMutex* const m = mutex(c);
    for (uint32_t left = c.spins; left; --left) {
        if (host_mutex_trylock(m) == 0) return;
        __builtin_ia32_pause();
    }
    host_mutex_lock(m);
}
struct Held {
    CriticalSection& c;
    explicit Held(CriticalSection& l) : c(l) { enter(c); }
    ~Held() { host_mutex_unlock(mutex(c)); }
};
}  // namespace

D1_GAME_ABI void critical_section_create_enhanced(CriticalSection* c, uint32_t spins) {
    c->spins = spins;
    c->mutex = reinterpret_cast<uint64_t>(host_mutex_create(kMutexRecursive, "Havok"));
}
D1_ENHANCED(010137b0, critical_section_create_enhanced);

D1_GAME_ABI void semaphore_create_enhanced(Semaphore* s, int32_t initial, int32_t most) {
    s->count = initial, s->most = most;  // (only to be seen: the count is the PC's semaphore's)
    semaphore(s) = host_semaphore_create(initial, most, "Havok");
    s->condition = 0;
}
D1_ENHANCED(00c40900, semaphore_create_enhanced);
D1_GAME_ABI void semaphore_destroy_enhanced(Semaphore* s) {
    host_semaphore_destroy(semaphore(s));
    semaphore(s) = nullptr;
}
D1_ENHANCED(00c40a20, semaphore_destroy_enhanced);
D1_GAME_ABI void semaphore_acquire_enhanced(Semaphore* s) { host_semaphore_wait(semaphore(s), 1, nullptr); }
D1_ENHANCED(00c40ab0, semaphore_acquire_enhanced);
D1_GAME_ABI void semaphore_release_enhanced(Semaphore* s, int32_t n) { host_semaphore_fill(semaphore(s), n); }
D1_ENHANCED(00c40bb0, semaphore_release_enhanced);

D1_GAME_ABI void allocator_destroy_enhanced(ThreadSafeAllocator* a) {
    a->table = &image_global<const uint64_t>(0x01908c80);
    a->extended = &image_global<const uint64_t>(0x01908d40);
    host_mutex_destroy(reinterpret_cast<HostMutex**>(&a->lock.mutex));
}
D1_ENHANCED(010136d0, allocator_destroy_enhanced);
D1_GAME_ABI void allocator_destroy_extended_enhanced(const uint64_t** extended) {
    allocator_destroy_enhanced(reinterpret_cast<ThreadSafeAllocator*>(extended - 1));
}
D1_ENHANCED(01013740, allocator_destroy_extended_enhanced);
D1_GAME_ABI void allocator_lock_enhanced(ThreadSafeAllocator* a) { enter(a->lock); }
D1_ENHANCED(0021aa20, allocator_lock_enhanced);
D1_GAME_ABI void allocator_unlock_enhanced(ThreadSafeAllocator* a) { host_mutex_unlock(mutex(a->lock)); }
D1_ENHANCED(0021aaa0, allocator_unlock_enhanced);
D1_GAME_ABI void* allocator_block_alloc_enhanced(ThreadSafeAllocator* a, int32_t bytes) { return ask_held<Held, void*>(a, 0x10, bytes); }
D1_ENHANCED(0021aaf0, allocator_block_alloc_enhanced);
D1_GAME_ABI void allocator_block_free_enhanced(ThreadSafeAllocator* a, void* p, int32_t bytes) { ask_held<Held, void>(a, 0x18, p, bytes); }
D1_ENHANCED(0021abc0, allocator_block_free_enhanced);
D1_GAME_ABI void* allocator_buffer_alloc_enhanced(ThreadSafeAllocator* a, int32_t* bytes) { return ask_held<Held, void*>(a, 0x20, bytes); }
D1_ENHANCED(0021aca0, allocator_buffer_alloc_enhanced);
D1_GAME_ABI void allocator_buffer_free_enhanced(ThreadSafeAllocator* a, void* p, int32_t bytes) { ask_held<Held, void>(a, 0x28, p, bytes); }
D1_ENHANCED(0021ad70, allocator_buffer_free_enhanced);
D1_GAME_ABI void* allocator_buffer_realloc_enhanced(ThreadSafeAllocator* a, void* p, int32_t old, int32_t* bytes) { return ask_held<Held, void*>(a, 0x30, p, old, bytes); }
D1_ENHANCED(0021ae50, allocator_buffer_realloc_enhanced);
D1_GAME_ABI void allocator_block_alloc_batch_enhanced(ThreadSafeAllocator* a, void** p, int32_t n, int32_t bytes) { ask_held<Held, void>(a, 0x38, p, n, bytes); }
D1_ENHANCED(0021af40, allocator_block_alloc_batch_enhanced);
D1_GAME_ABI void allocator_block_free_batch_enhanced(ThreadSafeAllocator* a, void** p, int32_t n, int32_t bytes) { ask_held<Held, void>(a, 0x40, p, n, bytes); }
D1_ENHANCED(0021b020, allocator_block_free_batch_enhanced);
D1_GAME_ABI void allocator_statistics_enhanced(ThreadSafeAllocator* a, void* to) { ask_held<Held, void>(a, 0x48, to); }
D1_ENHANCED(0021b100, allocator_statistics_enhanced);
D1_GAME_ABI int32_t allocator_allocated_size_enhanced(ThreadSafeAllocator* a, const void* p, int32_t bytes) { return ask_held<Held, int32_t>(a, 0x50, p, bytes); }
D1_ENHANCED(0021b1c0, allocator_allocated_size_enhanced);
D1_GAME_ABI void allocator_reset_peak_enhanced(ThreadSafeAllocator* a) { ask_held<Held, void>(a, 0x58); }
D1_ENHANCED(0021b2a0, allocator_reset_peak_enhanced);
D1_GAME_ABI void allocator_collect_enhanced(ThreadSafeAllocator* a) { ask_extended<Held, void>(a, 0x10); }
D1_ENHANCED(0021b390, allocator_collect_enhanced);
D1_GAME_ABI void allocator_collect_some_enhanced(ThreadSafeAllocator* a, int32_t blocks) { ask_extended<Held, void>(a, 0x18, blocks); }
D1_ENHANCED(0021b470, allocator_collect_some_enhanced);
D1_GAME_ABI int32_t allocator_set_soft_limit_enhanced(ThreadSafeAllocator* a, uint64_t bytes) { return ask_extended<Held, int32_t>(a, 0x20, bytes); }
D1_ENHANCED(0021b550, allocator_set_soft_limit_enhanced);
D1_GAME_ABI uint64_t allocator_soft_limit_enhanced(ThreadSafeAllocator* a) { return ask_extended<Held, uint64_t>(a, 0x28); }
D1_ENHANCED(0021b630, allocator_soft_limit_enhanced);
D1_GAME_ABI uint8_t allocator_can_alloc_enhanced(ThreadSafeAllocator* a, int32_t bytes) { return ask_extended<Held, uint8_t>(a, 0x30, bytes); }
D1_ENHANCED(0021b710, allocator_can_alloc_enhanced);
D1_GAME_ABI int32_t allocator_walk_enhanced(ThreadSafeAllocator* a, const void* each, void* with) { return ask_extended<Held, int32_t>(a, 0x38, each, with); }
D1_ENHANCED(0021b7f0, allocator_walk_enhanced);
D1_GAME_ABI void allocator_set_scrub_enhanced(ThreadSafeAllocator* a, uint32_t allocated, uint32_t freed) { ask_extended<Held, void>(a, 0x48, allocated, freed); }
D1_ENHANCED(0021b930, allocator_set_scrub_enhanced);
D1_GAME_ABI int32_t allocator_add_to_snapshot_enhanced(ThreadSafeAllocator* a, void* snapshot, int32_t provider) { return ask_extended<Held, int32_t>(a, 0x50, snapshot, provider); }
D1_ENHANCED(0021ba20, allocator_add_to_snapshot_enhanced);

}  // namespace d1::havok
