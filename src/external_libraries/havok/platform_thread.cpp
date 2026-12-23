// Havok's locks and the engine's thread-safe Havok allocator on the console's pthreads
// (include/external_libraries/havok/platform_thread.h). Verified by tests/replay/verify_havok_thread.py. Names:
// records/names.tsv. A failure is printed and stops in the debugger (int3), then goes on.
#include "external_libraries/havok/platform_thread.h"

namespace d1::havok {
namespace {
template <uint64_t kVa, class... A>
int32_t console(A... a) { return game_function<D1_GAME_ABI int32_t(A...)>(kVa)(a...); }
const char* text(uint64_t va) { return &image_global<const char>(va); }

constexpr uint64_t kCriticalSectionFile = 0x0161d98a, kSemaphoreFile = 0x0169b9ef;
void complain(uint64_t file, uint32_t line, uint64_t function, uint64_t call) {
    game_function<D1_GAME_ABI int32_t(const char*, ...)>(0x012aab90)(text(0x0161d980), text(file), line, text(function));  // printf
    console<0x012ab4e0>(text(call));  // perror
    asm volatile("int3");
}
struct Attributes {
    uint64_t handle;
};
int32_t mutex_make(uint64_t* m, const Attributes* a) { return console<0x012aaa60>(m, a); }
int32_t mutex_end(uint64_t* m) { return console<0x012aaa70>(m); }
int32_t mutex_try(uint64_t* m) { return console<0x012ab4f0>(m); }
int32_t mutex_lock(uint64_t* m) { return console<0x012ab500>(m); }
int32_t mutex_unlock(uint64_t* m) { return console<0x012ab510>(m); }

void enter(CriticalSection& c) {
    for (uint32_t left = c.spins; left; --left) {
        if (mutex_try(&c.mutex) == 0) return;
        __builtin_ia32_pause();
    }
    if (mutex_lock(&c.mutex)) complain(kCriticalSectionFile, 0x38, 0x0161dfb3, 0x0161dfb9);
}
void leave(CriticalSection& c) {
    if (mutex_unlock(&c.mutex)) complain(kCriticalSectionFile, 0x3e, 0x0161df8e, 0x0161df94);
}
struct Held {
    CriticalSection& c;
    explicit Held(CriticalSection& l) : c(l) { enter(c); }
    ~Held() { leave(c); }
};
}  // namespace

D1_GAME_ABI void critical_section_create(CriticalSection* c, uint32_t spins) {
    c->spins = spins;
    Attributes a;
    if (console<0x012ab520>(&a)) complain(kCriticalSectionFile, 0xf, 0x0161dfd6, 0x0161dfe8);
    console<0x012ab530>(&a, 2);  // recursive
    if (mutex_make(&c->mutex, &a)) complain(kCriticalSectionFile, 0x11, 0x0161dfd6, 0x0161e006);
}
D1_FAITHFUL(010137b0, critical_section_create);

D1_GAME_ABI void semaphore_create(Semaphore* s, int32_t initial, int32_t most) {
    if (most <= 0 || initial > most) {
        asm volatile("int3");
        return;
    }
    if (mutex_make(&s->mutex, nullptr)) complain(kSemaphoreFile, 0x23, 0x0169ba48, 0x0169ba54);
    Attributes a;
    if (console<0x012abe70>(&a)) complain(kSemaphoreFile, 0x2b, 0x0169ba48, 0x0169ba84);
    if (console<0x012abe80>(&s->condition, &a)) complain(kSemaphoreFile, 0x2c, 0x0169ba48, 0x0169baa6);
    s->count = initial;
    s->most = most;
}
D1_FAITHFUL(00c40900, semaphore_create);
D1_GAME_ABI void semaphore_destroy(Semaphore* s) {
    if (console<0x012abe90>(&s->condition)) complain(kSemaphoreFile, 0x35, 0x0169bad7, 0x0169bae4);
    if (mutex_end(&s->mutex)) complain(kSemaphoreFile, 0x36, 0x0169bad7, 0x0169bb0c);
}
D1_FAITHFUL(00c40a20, semaphore_destroy);
D1_GAME_ABI void semaphore_acquire(Semaphore* s) {
    const auto unlock = [&](uint32_t line) {
        if (mutex_unlock(&s->mutex)) complain(kSemaphoreFile, line, 0x0169bb36, 0x0169bb7e);
    };
    if (mutex_lock(&s->mutex)) complain(kSemaphoreFile, 0x3b, 0x0169bb36, 0x0169bb3e);
    while (s->count <= 0)
        if (console<0x012abea0>(&s->condition, &s->mutex)) {
            console<0x012ab4e0>(text(0x0169bb65));  // perror
            return unlock(0x45);
        }
    --s->count;
    unlock(0x4e);
}
D1_FAITHFUL(00c40ab0, semaphore_acquire);
D1_GAME_ABI void semaphore_release(Semaphore* s, int32_t n) {
    const auto unlock = [&](uint32_t line) {
        if (mutex_unlock(&s->mutex)) complain(kSemaphoreFile, line, 0x0160f740, 0x0169bb7e);
    };
    if (mutex_lock(&s->mutex)) complain(kSemaphoreFile, 0x53, 0x0160f740, 0x0169bb3e);
    if (s->count >= s->most) return unlock(0x60);
    const int32_t sum = int32_t(uint32_t(s->count) + uint32_t(n));
    s->count = sum > s->most ? s->most : sum;
    for (int32_t i = n; i > 0; --i)
        if (console<0x012abeb0>(&s->condition)) unlock(0x6b);  // (B0245: and goes on, without the lock)
    unlock(0x6e);
}
D1_FAITHFUL(00c40bb0, semaphore_release);

D1_GAME_ABI void allocator_destroy(ThreadSafeAllocator* a) {
    a->table = &image_global<const uint64_t>(0x01908c80);
    a->extended = &image_global<const uint64_t>(0x01908d40);
    if (mutex_end(&a->lock.mutex)) complain(kCriticalSectionFile, 0x1a, 0x0161da03, 0x0161da16);
    game_function<D1_GAME_ABI void(ThreadSafeAllocator*)>(0x00c2ef00)(a);  // hkMemoryAllocator's own end: nothing
}
D1_FAITHFUL(010136d0, allocator_destroy);
D1_GAME_ABI void allocator_destroy_extended(const uint64_t** extended) {
    allocator_destroy(reinterpret_cast<ThreadSafeAllocator*>(extended - 1));
}
D1_FAITHFUL(01013740, allocator_destroy_extended);
D1_GAME_ABI void allocator_lock(ThreadSafeAllocator* a) { enter(a->lock); }
D1_FAITHFUL(0021aa20, allocator_lock);
D1_GAME_ABI void allocator_unlock(ThreadSafeAllocator* a) { leave(a->lock); }
D1_FAITHFUL(0021aaa0, allocator_unlock);
D1_GAME_ABI void* allocator_block_alloc(ThreadSafeAllocator* a, int32_t bytes) { return ask_held<Held, void*>(a, 0x10, bytes); }
D1_FAITHFUL(0021aaf0, allocator_block_alloc);
D1_GAME_ABI void allocator_block_free(ThreadSafeAllocator* a, void* p, int32_t bytes) { ask_held<Held, void>(a, 0x18, p, bytes); }
D1_FAITHFUL(0021abc0, allocator_block_free);
D1_GAME_ABI void* allocator_buffer_alloc(ThreadSafeAllocator* a, int32_t* bytes) { return ask_held<Held, void*>(a, 0x20, bytes); }
D1_FAITHFUL(0021aca0, allocator_buffer_alloc);
D1_GAME_ABI void allocator_buffer_free(ThreadSafeAllocator* a, void* p, int32_t bytes) { ask_held<Held, void>(a, 0x28, p, bytes); }
D1_FAITHFUL(0021ad70, allocator_buffer_free);
D1_GAME_ABI void* allocator_buffer_realloc(ThreadSafeAllocator* a, void* p, int32_t old, int32_t* bytes) { return ask_held<Held, void*>(a, 0x30, p, old, bytes); }
D1_FAITHFUL(0021ae50, allocator_buffer_realloc);
D1_GAME_ABI void allocator_block_alloc_batch(ThreadSafeAllocator* a, void** p, int32_t n, int32_t bytes) { ask_held<Held, void>(a, 0x38, p, n, bytes); }
D1_FAITHFUL(0021af40, allocator_block_alloc_batch);
D1_GAME_ABI void allocator_block_free_batch(ThreadSafeAllocator* a, void** p, int32_t n, int32_t bytes) { ask_held<Held, void>(a, 0x40, p, n, bytes); }
D1_FAITHFUL(0021b020, allocator_block_free_batch);
D1_GAME_ABI void allocator_statistics(ThreadSafeAllocator* a, void* to) { ask_held<Held, void>(a, 0x48, to); }
D1_FAITHFUL(0021b100, allocator_statistics);
D1_GAME_ABI int32_t allocator_allocated_size(ThreadSafeAllocator* a, const void* p, int32_t bytes) { return ask_held<Held, int32_t>(a, 0x50, p, bytes); }
D1_FAITHFUL(0021b1c0, allocator_allocated_size);
D1_GAME_ABI void allocator_reset_peak(ThreadSafeAllocator* a) { ask_held<Held, void>(a, 0x58); }
D1_FAITHFUL(0021b2a0, allocator_reset_peak);
D1_GAME_ABI void allocator_collect(ThreadSafeAllocator* a) { ask_extended<Held, void>(a, 0x10); }
D1_FAITHFUL(0021b390, allocator_collect);
D1_GAME_ABI void allocator_collect_some(ThreadSafeAllocator* a, int32_t blocks) { ask_extended<Held, void>(a, 0x18, blocks); }
D1_FAITHFUL(0021b470, allocator_collect_some);
D1_GAME_ABI int32_t allocator_set_soft_limit(ThreadSafeAllocator* a, uint64_t bytes) { return ask_extended<Held, int32_t>(a, 0x20, bytes); }
D1_FAITHFUL(0021b550, allocator_set_soft_limit);
D1_GAME_ABI uint64_t allocator_soft_limit(ThreadSafeAllocator* a) { return ask_extended<Held, uint64_t>(a, 0x28); }
D1_FAITHFUL(0021b630, allocator_soft_limit);
D1_GAME_ABI uint8_t allocator_can_alloc(ThreadSafeAllocator* a, int32_t bytes) { return ask_extended<Held, uint8_t>(a, 0x30, bytes); }
D1_FAITHFUL(0021b710, allocator_can_alloc);
D1_GAME_ABI int32_t allocator_walk(ThreadSafeAllocator* a, const void* each, void* with) { return ask_extended<Held, int32_t>(a, 0x38, each, with); }
D1_FAITHFUL(0021b7f0, allocator_walk);
D1_GAME_ABI void allocator_set_scrub(ThreadSafeAllocator* a, uint32_t allocated, uint32_t freed) { ask_extended<Held, void>(a, 0x48, allocated, freed); }
D1_FAITHFUL(0021b930, allocator_set_scrub);
D1_GAME_ABI int32_t allocator_add_to_snapshot(ThreadSafeAllocator* a, void* snapshot, int32_t provider) { return ask_extended<Held, int32_t>(a, 0x50, snapshot, provider); }
D1_FAITHFUL(0021ba20, allocator_add_to_snapshot);

}  // namespace d1::havok
