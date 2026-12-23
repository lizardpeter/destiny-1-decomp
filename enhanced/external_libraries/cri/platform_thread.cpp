// P0118: CRIWARE's critical section, event and thread are the PC's (host_sync.h), which its objects hold. A thread's priority
// is kept for CRI to read back and its cores are not used: the console's first six are not a PC's, whose system places the
// movie decoder's threads better.
#include "external_libraries/cri/platform_thread.h"

#include <cstring>

#include "host_sync.h"

namespace d1::cri {
namespace {
constexpr uint32_t kTaken = kEventAny | kEventClearPattern;  // the thread that waited clears it
template <class T>
T* aligned(void* room, int32_t bytes) {
    std::memset(room, 0, size_t(int64_t(bytes)));
    return reinterpret_cast<T*>((reinterpret_cast<uint64_t>(room) + 7) & ~7ull);
}
HostMutex* mutex(Mutex* m) { return host_mutex_at(reinterpret_cast<HostMutex**>(&m->handle)); }
HostEventFlag* event(Event* e) { return reinterpret_cast<HostEventFlag*>(e->condition); }
HostThread* thread(Thread* t) { return reinterpret_cast<HostThread*>(t->handle); }
}  // namespace

D1_GAME_ABI Mutex* mutex_create_enhanced(void* room, int32_t bytes) {
    auto* const m = aligned<Mutex>(room, bytes);
    m->handle = reinterpret_cast<uint64_t>(host_mutex_create(kMutexRecursive, "CRI"));
    return m;
}
D1_ENHANCED(00e59150, mutex_create_enhanced);
D1_GAME_ABI void mutex_destroy_enhanced(Mutex* m) { host_mutex_destroy(reinterpret_cast<HostMutex**>(&m->handle)); }
D1_ENHANCED(00e59260, mutex_destroy_enhanced);
D1_GAME_ABI void mutex_lock_enhanced(Mutex* m) { host_mutex_lock(mutex(m)); }
D1_ENHANCED(00e592a0, mutex_lock_enhanced);
D1_GAME_ABI void mutex_unlock_enhanced(Mutex* m) { host_mutex_unlock(mutex(m)); }
D1_ENHANCED(00e592d0, mutex_unlock_enhanced);

D1_GAME_ABI Event* event_create_enhanced(void* room, int32_t bytes) {
    auto* const e = aligned<Event>(room, bytes);
    e->condition = reinterpret_cast<uint64_t>(host_event_create(0, "CRI"));
    return e;
}
D1_ENHANCED(00ffe380, event_create_enhanced);
D1_GAME_ABI void event_destroy_enhanced(Event* e) {
    host_event_destroy(event(e));
    *e = {};
}
D1_ENHANCED(00ffe420, event_destroy_enhanced);
D1_GAME_ABI void event_wait_enhanced(Event* e) { host_event_wait(event(e), 1, kTaken, nullptr, nullptr); }
D1_ENHANCED(00ffe480, event_wait_enhanced);
D1_GAME_ABI void event_set_enhanced(Event* e) { host_event_set(event(e), 1); }
D1_ENHANCED(00ffe500, event_set_enhanced);

D1_GAME_ABI Thread* thread_create_enhanced(void* room, int32_t bytes, int32_t stack, ThreadMain main, void* argument, const char* name, const ThreadConfig* config) {
    const int32_t priority = config ? config->priority : 0;
    if (priority && !good_priority(priority)) return nullptr;
    auto* const t = aligned<Thread>(room, bytes);
    t->main = main, t->argument = argument;
    int error = 0;
    HostThread* const made = host_thread_create(
        game_function<D1_GAME_ABI void*(void*)>(kThreadStart), t, uint64_t(stack > 0 ? stack : 0), false,
        priority ? priority : host_thread_priority(host_thread_self()), 0, name ? name : "CriThread",
        reinterpret_cast<HostThread**>(&t->handle), &error);
    return made ? t : nullptr;
}
D1_ENHANCED(00ffe590, thread_create_enhanced);
D1_GAME_ABI void thread_destroy_enhanced(Thread* t) {
    host_thread_join(thread(t), nullptr);
    *t = {};
}
D1_ENHANCED(00ffe7b0, thread_destroy_enhanced);
D1_GAME_ABI void thread_set_priority_enhanced(Thread* t, int32_t priority) {
    if (good_priority(priority)) host_thread_set_priority(thread(t), priority);
}
D1_ENHANCED(00ffe820, thread_set_priority_enhanced);
D1_GAME_ABI int32_t thread_priority_enhanced(Thread* t) { return host_thread_priority(thread(t)); }
D1_ENHANCED(00ffe860, thread_priority_enhanced);
D1_GAME_ABI bool thread_set_cores_enhanced(Thread*, uint64_t) { return true; }
D1_ENHANCED(00ffe8c0, thread_set_cores_enhanced);

}  // namespace d1::cri
