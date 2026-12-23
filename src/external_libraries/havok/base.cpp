// Havok's clock and the end of its objects that hold a critical section, as the console build has them
// (external_libraries/havok/platform.h): a clock that takes the console's counter for 1.596 GHz, a pthread mutex destroyed
// through the executable's import stub, with a message and a breakpoint when that fails.
#include "external_libraries/havok/platform.h"

namespace d1::havok {
namespace {
template <class F>
F* stub(uint64_t va) { return game_function<F>(va); }
void destroy_mutex(void* m) {  // ~hkCriticalSection
    if (!stub<D1_GAME_ABI int32_t(void*)>(0x012aaa70)(m)) return;
    // "%s:%d:%s\n": hkPosixCriticalSection.inl:26, ~hkCriticalSection; perror("pthread_mutex_destroy(&m_mutex)")
    stub<D1_GAME_ABI int32_t(const char*, ...)>(0x012aab90)(&image_global<const char>(0x0161d980), &image_global<const char>(0x0169a5ac),
                                                            0x1a, &image_global<const char>(0x0161da03));
    stub<D1_GAME_ABI void(const char*)>(0x012ab4e0)(&image_global<const char>(0x0161da16));
    __asm__ volatile("int3");
}
void object_end(void* o) { game_function<D1_GAME_ABI void(void*)>(0x00c2ef00)(o); }  // hkBaseObject's, empty
void list_free(void* p, int32_t size) {
    void* a = &image_global<uint8_t>(0x0291f0a0);
    method<D1_GAME_ABI void(void*, void*, int32_t)>(a, 0x28)(a, p, size);
}
template <class T>
T& at(uint8_t* o, size_t offset) { return *reinterpret_cast<T*>(o + offset); }
}  // namespace

// hkFreeListAllocator (0x1558 bytes): its lists' pools (each once, however often it is named in the table of sizes), the
// pools of its own, its critical section.
D1_GAME_ABI void free_list_allocator_destroy(uint8_t* a) {
    const auto pool_end = [](void* p) { game_function<D1_GAME_ABI void(void*)>(0x00c3f030)(p); };
    at<void*>(a, 0) = &image_global<uint8_t>(0x019ee9f0);
    at<void*>(a, 8) = &image_global<uint8_t>(0x019eeab8);
    auto* pools = &at<uint8_t*>(a, 0x200);
    for (int32_t i = 0; i < at<int32_t>(a, 0x348); ++i) {
        uint8_t* p = pools[i];
        if (!p) continue;
        pool_end(p);
        if (p + 0x70 == at<uint8_t*>(a, 0x350)) at<uint8_t*>(a, 0x350) = p;  // the next free one
        for (int32_t j = i + 1; j < at<int32_t>(a, 0x348); ++j)
            if (pools[j] == p) pools[j] = nullptr;
    }
    pool_end(a + 0x48);
    for (size_t p = 0x14e0; p != 0x2f0; p -= 0x70) pool_end(a + p);
    at<void*>(a, 0x40) = &image_global<uint8_t>(0x019efc50);
    pool_end(a + 0x48);
    object_end(a + 0x40);
    destroy_mutex(a + 0x10);
    object_end(a);
}
D1_FAITHFUL(00c35430, free_list_allocator_destroy);

D1_GAME_ABI void solver_allocator_destroy(uint8_t* a) {
    at<void*>(a, 0) = &image_global<uint8_t>(0x019eef70);
    destroy_mutex(a + 0x440);
    object_end(a);
}
D1_FAITHFUL(00c388e0, solver_allocator_destroy);
D1_GAME_ABI void solver_allocator_destroy_2(uint8_t* a) { solver_allocator_destroy(a); }
D1_FAITHFUL(00c38950, solver_allocator_destroy_2);

// hkJobQueue (0x460 bytes): its 28 queues of jobs, its semaphores, its lists, its critical section.
D1_GAME_ABI void job_queue_destroy(uint8_t* q) {
    if (uint8_t* d = at<uint8_t*>(q, 0x10)) {
        for (size_t o = 0x2d8; o != 0x38; o -= 0x18)
            if (const int32_t n = at<int32_t>(d, o)) heap_give(at<void*>(d, o - 8), int32_t(uint32_t(n) << 8));
        heap_give(d, 0x2f0);
    }
    if (q[0x80])
        for (int i = 0; i < 5; ++i)
            if (void* s = at<void*>(q, 0x88 + 8 * i)) {
                game_function<D1_GAME_ABI void(void*)>(0x00c40a20)(s);
                heap_give(s, 0x18);
            }
    at<int32_t>(q, 0x448) = 0;
    if (const auto n = at<int32_t>(q, 0x44c); n >= 0) list_free(at<void*>(q, 0x440), int32_t((uint32_t(n) & 0x3fffffff) * 12));
    at<void*>(q, 0x440) = nullptr;
    at<uint32_t>(q, 0x44c) = 0x80000000;
    struct List { void* items; int32_t count; int32_t capacity; };
    for (int32_t i = at<int32_t>(q, 0x78) - 1; i >= 0; --i) {
        List& l = at<List*>(q, 0x70)[i];
        l.count = 0;
        if (l.capacity >= 0) list_free(l.items, int32_t(uint32_t(l.capacity) << 2));
        l.items = nullptr;
        l.capacity = INT32_MIN;
    }
    at<int32_t>(q, 0x78) = 0;
    if (const auto n = at<int32_t>(q, 0x7c); n >= 0) list_free(at<void*>(q, 0x70), int32_t(uint32_t(n) << 4));
    at<void*>(q, 0x70) = nullptr;
    at<uint32_t>(q, 0x7c) = 0x80000000;
    destroy_mutex(q);
}
D1_FAITHFUL(00c3bd20, job_queue_destroy);

D1_GAME_ABI uint64_t clock_ticks() {
    uint32_t low, high, processor;
    __asm__ volatile("rdtscp" : "=a"(low), "=d"(high), "=c"(processor));
    return uint64_t(high) << 32 | low;
}
D1_FAITHFUL(00c390c0, clock_ticks);
D1_GAME_ABI uint64_t clock_frequency() { return 0x5f2642d8; }
D1_FAITHFUL(00c390d0, clock_frequency);

}  // namespace d1::havok
