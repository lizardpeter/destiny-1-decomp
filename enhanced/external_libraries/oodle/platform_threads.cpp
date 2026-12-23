// P0113: Oodle's threads, locks and events are the PC's (native/src/host_sync.h), made and used at the library's own calls:
// its objects hold the PC's handles, and its clock is the CPU's counter, which it also reads itself (012899b0). The calling
// thread's record is a thread-local variable, not a key. The work manager's lock has no condition: nothing waits on one.
#include "external_libraries/oodle/platform_threads.h"

#include "host_sync.h"
#include "os.h"

namespace d1::oodle {
D1_GAME_ABI uint32_t thread_entry_enhanced(Thread* t);
namespace {
HostMutex* mutex(uint64_t h) { return reinterpret_cast<HostMutex*>(h); }
HostEventFlag* flag(const Event* e) { return reinterpret_cast<HostEventFlag*>(e->self->handle); }
HostSemaphore* semaphore(uint64_t h) { return reinterpret_cast<HostSemaphore*>(h); }
HostThread* thread(uint64_t h) { return reinterpret_cast<HostThread*>(h); }
template <class T>
uint64_t handle(T* p) { return reinterpret_cast<uint64_t>(p); }
const char* text(uint64_t va) { return &image_global<const char>(va); }
ThreadRecord* record(Thread* t) { return __atomic_load_n(&t->record, __ATOMIC_ACQUIRE); }
thread_local Thread* t_self = nullptr;

// where a thread of the library's starts
D1_GAME_ABI void* run(void* p) { return reinterpret_cast<void*>(uint64_t(thread_entry_enhanced(static_cast<Thread*>(p)))); }
}  // namespace

D1_GAME_ABI uint32_t broadcast_lock_init_enhanced(BroadcastLock* l) {
    l->handles = aligned<LockHandles>(l);
    l->handles->mutex = handle(host_mutex_create(kMutexChecked, nullptr));
    l->handles->condition = 0;
    return 1;
}
D1_ENHANCED(01275730, broadcast_lock_init_enhanced);
D1_GAME_ABI int32_t broadcast_lock_take_enhanced(BroadcastLock* l) { return host_mutex_lock(mutex(l->handles->mutex)); }
D1_ENHANCED(01275780, broadcast_lock_take_enhanced);
D1_GAME_ABI int32_t broadcast_lock_leave_enhanced(BroadcastLock* l) { return host_mutex_unlock(mutex(l->handles->mutex)); }
D1_ENHANCED(01275790, broadcast_lock_leave_enhanced);
D1_ENHANCED(012757a0, broadcast_lock_leave_enhanced);  // (nobody to wake)

D1_GAME_ABI void ticks_init_enhanced() { image_global<double>(kSecondsPerTick) = 1.0 / double(os::clock_frequency()); }
D1_ENHANCED(01275930, ticks_init_enhanced);
D1_GAME_ABI uint64_t process_time_enhanced() {
    static const uint64_t start = os::clock_ticks();  // (the library asks as it starts)
    const uint64_t ticks = os::clock_ticks() - start, second = os::clock_frequency();
    return ticks / second * 1000000 + ticks % second * 1000000 / second;
}
D1_ENHANCED(01275970, process_time_enhanced);

D1_GAME_ABI void thread_self_init_enhanced() {}
D1_ENHANCED(01275aa0, thread_self_init_enhanced);
D1_GAME_ABI Thread* thread_self_enhanced() { return t_self; }
D1_ENHANCED(01275ad0, thread_self_enhanced);

D1_GAME_ABI uint32_t thread_create_enhanced(Thread* t, ThreadMain entry, uint32_t stack, void* argument, uint32_t flags,
                                            const char* name) {
    auto* r = aligned<ThreadRecord>(t);
    r->number = __atomic_fetch_add(&image_global<int64_t>(kThreadCount), 1, __ATOMIC_SEQ_CST);
    r->entry = entry, r->argument = argument, r->name = name;
    r->start = handle(host_semaphore_create(0, 0x20000000, text(kThreadStartName)));
    __atomic_store_n(&t->record, r, __ATOMIC_RELEASE);
    int error = 0;
    if (!host_thread_create(&run, t, stack, false, host_thread_priority(host_thread_self()), 0x7f, name && *name ? name : nullptr,
                            reinterpret_cast<HostThread**>(&r->thread), &error)) {
        assertion_failed(0xbe, kThreadCreateName, kCreateFailed);
        host_semaphore_destroy(semaphore(r->start));
        return 0;
    }
    if (!(flags & 1)) host_semaphore_signal(semaphore(r->start), 1);
    return 1;
}
D1_ENHANCED(01275b00, thread_create_enhanced);
D1_GAME_ABI uint32_t thread_entry_enhanced(Thread* t) {
    const ThreadRecord* r = record(t);
    t_self = t;
    host_semaphore_wait(semaphore(r->start), 1, nullptr);
    const uint32_t result = r->entry(r->argument);
    t_self = nullptr;
    return result;
}
D1_ENHANCED(01275d20, thread_entry_enhanced);
D1_GAME_ABI int32_t thread_start_enhanced(Thread* t) { return host_semaphore_signal(semaphore(record(t)->start), 1); }
D1_ENHANCED(01275d80, thread_start_enhanced);
D1_GAME_ABI void thread_set_priority_enhanced(Thread* t, uint32_t level) {
    if (priority_level(level)) host_thread_set_priority(thread(record(t)->thread), kLowestPriority);
}
D1_ENHANCED(01275da0, thread_set_priority_enhanced);
D1_GAME_ABI uint64_t thread_id_enhanced() { return handle(host_thread_self()); }
D1_ENHANCED(01275ef0, thread_id_enhanced);
D1_GAME_ABI int32_t yield_enhanced() {
    host_thread_yield();
    return 0;
}
D1_ENHANCED(01275fa0, yield_enhanced);

D1_GAME_ABI uint32_t mutex_init_enhanced(Mutex* m) {
    m->handle = aligned<uint64_t>(m);
    *m->handle = handle(host_mutex_create(kMutexRecursive, text(kMutexName)));
    return 1;
}
D1_ENHANCED(01275f00, mutex_init_enhanced);
D1_GAME_ABI void mutex_lock_enhanced(Mutex* m) {
    if (host_mutex_lock(mutex(*m->handle)) != 0) stop();
}
D1_ENHANCED(01275f60, mutex_lock_enhanced);
D1_GAME_ABI void mutex_unlock_enhanced(Mutex* m) {
    if (host_mutex_unlock(mutex(*m->handle)) != 0) stop();
}
D1_ENHANCED(01275f80, mutex_unlock_enhanced);

D1_GAME_ABI uint32_t event_init_enhanced(Event* e) {
    e->self = e;
    e->handle = handle(host_event_create(0, text(kEventName)));
    return 1;
}
D1_ENHANCED(01275fc0, event_init_enhanced);
D1_GAME_ABI uint32_t event_wait_enhanced(Event* e, int32_t ms) {
    constexpr uint32_t kMode = kEventAll | kEventClearPattern;
    if (ms == 0) return host_event_poll(flag(e), 1, kMode, nullptr) == 0;
    uint32_t timeout = uint32_t(ms) * 1000u;
    return host_event_wait(flag(e), 1, kMode, nullptr, ms == -1 ? nullptr : &timeout) == 0;
}
D1_ENHANCED(01275ff0, event_wait_enhanced);
D1_GAME_ABI int32_t event_clear_enhanced(Event* e) {
    host_event_clear(flag(e), 0);
    return 0;
}
D1_ENHANCED(012760a0, event_clear_enhanced);
D1_GAME_ABI void event_set_enhanced(Event* e) { host_event_set(flag(e), 1); }
D1_ENHANCED(012760b0, event_set_enhanced);

}  // namespace d1::oodle
