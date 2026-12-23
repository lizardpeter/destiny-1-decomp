// Havok's locks on the platform: hkCriticalSection (hkPosixCriticalSection.inl) and hkSemaphore (hkPosixSemaphore.cpp), and
// Bungie's c_havok_thread_safe_allocator, which guards the two heaps of Havok's cloth (0084c4b0). Havok makes no threads of its own
// here: its job queue (00c3b730) runs on the engine's. On the PC (P0118) the locks are the PC's.
// Entering, leaving and ending a critical section are compiled into 54 other functions (0084xxxx, 00c35xxx..00c3dxxx, 00c5dxxx,
// 00cbxxxx, 00cfxxxx, 00fd8d10), which still go through the console's names to the same HostMutex. Names of the
// functions are made up unless Havok's own messages give them (records/names.tsv).
#pragma once
#include <cstddef>
#include <cstdint>

#include "d1/image.h"

namespace d1::havok {

struct CriticalSection {  // hkCriticalSection
    uint64_t mutex;       // +0x00 recursive
    uint32_t spins;       // +0x08 how often it is tried before a thread waits
    uint32_t pad_c;
};
static_assert(sizeof(CriticalSection) == 0x10);

struct Semaphore {    // hkSemaphore
    int32_t count;    // +0x00
    int32_t most;     // +0x04
    uint64_t mutex;   // +0x08 (on the PC: the PC's semaphore, which has the count)
    uint64_t condition;  // +0x10
};
static_assert(sizeof(Semaphore) == 0x18);

struct Object {  // something with a table of functions
    const uint64_t* table;
};
struct ThreadSafeAllocator {  // c_havok_thread_safe_allocator (01908da0)
    const uint64_t* table;     // +0x00 01908c80: hkMemoryAllocator
    const uint64_t* extended;  // +0x08 01908d40: hkMemoryAllocator::ExtendedInterface
    CriticalSection lock;      // +0x10 400 tries
    Object* inner;             // +0x20 the allocator that does the work
};
static_assert(offsetof(ThreadSafeAllocator, lock) == 0x10 && offsetof(ThreadSafeAllocator, inner) == 0x20);

D1_GAME_ABI void critical_section_create(CriticalSection* c, uint32_t spins);  // 010137b0

D1_GAME_ABI void semaphore_create(Semaphore* s, int32_t initial, int32_t most);  // 00c40900
D1_GAME_ABI void semaphore_destroy(Semaphore* s);                                // 00c40a20
D1_GAME_ABI void semaphore_acquire(Semaphore* s);                                // 00c40ab0
D1_GAME_ABI void semaphore_release(Semaphore* s, int32_t n);                     // 00c40bb0: as many as fit under the most

D1_GAME_ABI void allocator_destroy(ThreadSafeAllocator* a);               // 010136d0
D1_GAME_ABI void allocator_destroy_extended(const uint64_t** extended);   // 01013740: the same, given its second table
D1_GAME_ABI void allocator_lock(ThreadSafeAllocator* a);                  // 0021aa20
D1_GAME_ABI void allocator_unlock(ThreadSafeAllocator* a);                // 0021aaa0
// The allocator's functions, in its tables' order: each takes the lock and asks the inner allocator the same.
D1_GAME_ABI void* allocator_block_alloc(ThreadSafeAllocator* a, int32_t bytes);                      // 0021aaf0
D1_GAME_ABI void allocator_block_free(ThreadSafeAllocator* a, void* p, int32_t bytes);               // 0021abc0
D1_GAME_ABI void* allocator_buffer_alloc(ThreadSafeAllocator* a, int32_t* bytes);                    // 0021aca0
D1_GAME_ABI void allocator_buffer_free(ThreadSafeAllocator* a, void* p, int32_t bytes);              // 0021ad70
D1_GAME_ABI void* allocator_buffer_realloc(ThreadSafeAllocator* a, void* p, int32_t old, int32_t* bytes);  // 0021ae50
D1_GAME_ABI void allocator_block_alloc_batch(ThreadSafeAllocator* a, void** p, int32_t n, int32_t bytes);  // 0021af40
D1_GAME_ABI void allocator_block_free_batch(ThreadSafeAllocator* a, void** p, int32_t n, int32_t bytes);   // 0021b020
D1_GAME_ABI void allocator_statistics(ThreadSafeAllocator* a, void* to);                             // 0021b100
D1_GAME_ABI int32_t allocator_allocated_size(ThreadSafeAllocator* a, const void* p, int32_t bytes);  // 0021b1c0
D1_GAME_ABI void allocator_reset_peak(ThreadSafeAllocator* a);                                       // 0021b2a0
// ... and those of the inner one's extended interface
D1_GAME_ABI void allocator_collect(ThreadSafeAllocator* a);                                          // 0021b390
D1_GAME_ABI void allocator_collect_some(ThreadSafeAllocator* a, int32_t blocks);                     // 0021b470
D1_GAME_ABI int32_t allocator_set_soft_limit(ThreadSafeAllocator* a, uint64_t bytes);                // 0021b550
D1_GAME_ABI uint64_t allocator_soft_limit(ThreadSafeAllocator* a);                                   // 0021b630
D1_GAME_ABI uint8_t allocator_can_alloc(ThreadSafeAllocator* a, int32_t bytes);                      // 0021b710
D1_GAME_ABI int32_t allocator_walk(ThreadSafeAllocator* a, const void* each, void* with);            // 0021b7f0
D1_GAME_ABI void allocator_set_scrub(ThreadSafeAllocator* a, uint32_t allocated, uint32_t freed);    // 0021b930
D1_GAME_ABI int32_t allocator_add_to_snapshot(ThreadSafeAllocator* a, void* snapshot, int32_t provider);  // 0021ba20

// What the allocator's functions are but for the lock. H holds a critical section while it lives.
template <class R, class... A>
R ask(Object* o, uint32_t at, A... a) {  // the function `at` bytes into its table
    using Function = D1_GAME_ABI R (*)(Object*, A...);
    return (*reinterpret_cast<const Function*>(reinterpret_cast<const char*>(o->table) + at))(o, a...);
}
template <class H, class R, class... A>
R ask_held(ThreadSafeAllocator* a, uint32_t at, A... rest) {
    const H held(a->lock);
    return ask<R, A...>(a->inner, at, rest...);
}
template <class H, class R, class... A>
R ask_extended(ThreadSafeAllocator* a, uint32_t at, A... rest) {
    const H held(a->lock);
    return ask<R, A...>(ask<Object*>(a->inner, 0x60), at, rest...);
}

}  // namespace d1::havok
