// P0075: the engine's platform threading on the PC's own threads, semaphores and event flags (host_sync.h). The
// engine's objects hold the host handles: a semaphore handle is a HostSemaphore, an event's handle a
// HostEventFlag, a thread's handle its HostThread and its start semaphore a HostSemaphore. No console attribute
// object, priority call or kernel result code exists at these calls; the console API's remaining callers in
// the executable reach the same objects through native/src/lock_sites.cpp. Kept as on the console: an event's timed wait
// never reports success (B0222); a thread's priority and core mask are recorded for the game, the host
// schedules.
#include "engine/platform/thread.h"

#include "host_heap.h"
#include "host_sync.h"

namespace d1::engine {
namespace {
HostSemaphore* sem(uint64_t h) { return reinterpret_cast<HostSemaphore*>(h); }
HostEventFlag* flag(uint64_t h) { return reinterpret_cast<HostEventFlag*>(h); }
HostThread* thread(uint64_t h) { return reinterpret_cast<HostThread*>(h); }
PlatformThread*& current_slot() {
    return *reinterpret_cast<PlatformThread**>(static_cast<uint8_t*>(guest_thread_pointer()) + image_global<int64_t>(kCurrentThreadTls));
}
uint32_t event_mode(const PlatformEvent* e) { return e->manual ? kEventAll : kEventAll | kEventClearPattern; }
}  // namespace

D1_GAME_ABI uint64_t semaphore_create_enhanced(int32_t initial, int32_t max) {
    return reinterpret_cast<uint64_t>(host_semaphore_create(initial, max, &image_global<const char>(kSemaphoreName)));
}
D1_ENHANCED(000f51c0, semaphore_create_enhanced);
D1_GAME_ABI bool semaphore_destroy_enhanced(uint64_t s) { return host_semaphore_destroy(sem(s)) == 0; }
D1_ENHANCED(000f5210, semaphore_destroy_enhanced);
D1_GAME_ABI bool semaphore_signal_enhanced(uint64_t s) { return host_semaphore_signal(sem(s), 1) == 0; }
D1_ENHANCED(000f5220, semaphore_signal_enhanced);
D1_GAME_ABI bool semaphore_wait_enhanced(uint64_t s) { return host_semaphore_wait(sem(s), 1, nullptr) == 0; }
D1_ENHANCED(000f5240, semaphore_wait_enhanced);
D1_GAME_ABI bool semaphore_wait_ms_enhanced(uint64_t s, int32_t ms) {
    uint32_t timeout = uint32_t(ms) * 1000u;
    return host_semaphore_wait(sem(s), 1, &timeout) == 0;
}
D1_ENHANCED(000f5280, semaphore_wait_ms_enhanced);

D1_GAME_ABI PlatformEvent* event_create_enhanced(bool manual, bool initial) {
    auto* e = static_cast<PlatformEvent*>(native_heap_alloc(0x10));
    e->handle = reinterpret_cast<uint64_t>(host_event_create(uint8_t(initial), &image_global<const char>(kEventName)));
    e->manual = manual;
    return e;
}
D1_ENHANCED(000f5a80, event_create_enhanced);
D1_GAME_ABI void event_destroy_enhanced(PlatformEvent* e) {
    host_event_destroy(flag(e->handle));
    native_heap_free(e);
}
D1_ENHANCED(000f5ad0, event_destroy_enhanced);
D1_GAME_ABI void event_wait_enhanced(PlatformEvent* e) {
    uint64_t result;
    host_event_wait(flag(e->handle), 1, event_mode(e), &result, nullptr);
}
D1_ENHANCED(000f5b00, event_wait_enhanced);
D1_GAME_ABI bool event_wait_ms_enhanced(PlatformEvent* e, int32_t ms) {
    if (ms == -1) {
        host_event_wait(flag(e->handle), 1, event_mode(e), nullptr, nullptr);
        return true;
    }
    if (ms <= 0) return false;
    uint32_t timeout = uint32_t(ms) * 1000u;
    host_event_wait(flag(e->handle), 1, event_mode(e), nullptr, &timeout);
    return false;  // (B0222: on the console the result code's low bit, 0 for a success and for a timeout)
}
D1_ENHANCED(000f5b60, event_wait_ms_enhanced);
D1_GAME_ABI void event_set_enhanced(PlatformEvent* e) { host_event_set(flag(e->handle), 1); }
D1_ENHANCED(000f5be0, event_set_enhanced);
D1_GAME_ABI void event_reset_enhanced(PlatformEvent* e) { host_event_clear(flag(e->handle), 0); }
D1_ENHANCED(000f5c00, event_reset_enhanced);

D1_GAME_ABI bool thread_yield_enhanced() {
    host_thread_yield();
    return true;
}
D1_ENHANCED(000f7680, thread_yield_enhanced);
D1_GAME_ABI void thread_sleep_ms_enhanced(int32_t ms) { os::sleep_us(uint32_t(ms) * 1000u); }
D1_ENHANCED(000f7690, thread_sleep_ms_enhanced);
D1_GAME_ABI void thread_set_priority_enhanced(const uint64_t* handle, uint32_t level) {
    host_thread_set_priority(thread(*handle), (&image_global<const int32_t>(kPriorityTable))[level]);
}
D1_ENHANCED(000f7b90, thread_set_priority_enhanced);
D1_GAME_ABI PlatformThread* thread_current_enhanced() {
    if (!current_slot()) {
        current_slot() = &image_global<PlatformThread>(kOutsideThread);
        current_slot()->handle = reinterpret_cast<uint64_t>(host_thread_self());
    }
    return current_slot();
}
D1_ENHANCED(000f7bd0, thread_current_enhanced);
D1_GAME_ABI int64_t thread_current_id_enhanced() { return int32_t(host_thread_id()); }
D1_ENHANCED(000f7c30, thread_current_id_enhanced);

// where a thread the engine creates starts (in place of 000f7c50): the thread's record in the engine's
// thread-local slot, the start semaphore awaited, then the engine's entry; the thread ends when it returns
D1_GAME_ABI void* thread_start_enhanced(void* p) {
    auto* t = static_cast<PlatformThread*>(p);
    current_slot() = t;
    host_semaphore_wait(sem(t->start), 1, nullptr);
    t->entry(t->arg);
    return nullptr;
}
D1_GAME_ABI void thread_entry_enhanced(PlatformThread* t) {
    thread_start_enhanced(t);
    host_thread_exit(nullptr);
}
D1_ENHANCED(000f7c50, thread_entry_enhanced);
D1_GAME_ABI PlatformThread* thread_create_enhanced(ThreadMain entry, void* arg, int32_t suspended, uint64_t,
                                                   const char* name, int32_t half_stack, uint64_t* handle_out) {
    auto* t = static_cast<PlatformThread*>(native_heap_alloc(0x28));
    t->arg = arg, t->entry = entry;
    if (!name) name = &image_global<const char>(kThreadName);
    t->start = reinterpret_cast<uint64_t>(host_semaphore_create(0, 1, name));
    const uint64_t stack = half_stack ? uint64_t(int64_t(int32_t(uint32_t(half_stack) * 2u))) : 0x40000;
    int error = 0;
    host_thread_create(&thread_start_enhanced, t, stack, false, 0x2bc, 0x7F, name,
                       reinterpret_cast<HostThread**>(&t->handle), &error);
    if (handle_out) *handle_out = t->handle;
    if (suspended == 0) host_semaphore_signal(sem(t->start), 1);
    return t;
}
D1_ENHANCED(000f7c90, thread_create_enhanced);
D1_GAME_ABI int32_t thread_resume_enhanced(PlatformThread* t) { return host_semaphore_signal(sem(t->start), 1); }
D1_ENHANCED(000f7db0, thread_resume_enhanced);
D1_GAME_ABI void thread_destroy_enhanced(PlatformThread* t) {
    if (!t->joined) host_thread_join(thread(t->handle), nullptr);
    host_semaphore_destroy(sem(t->start));
    native_heap_free(t);
}
D1_ENHANCED(000f7dc0, thread_destroy_enhanced);
D1_GAME_ABI void thread_join_enhanced(PlatformThread* t) {
    host_thread_join(thread(t->handle), nullptr);
    t->joined = 1;
}
D1_ENHANCED(000f7df0, thread_join_enhanced);
D1_GAME_ABI bool thread_join_checked_enhanced(PlatformThread* t) {
    host_thread_join(thread(t->handle), nullptr);
    t->joined = 1;
    return true;
}
D1_ENHANCED(000f7e10, thread_join_checked_enhanced);
D1_GAME_ABI void thread_set_name_enhanced(const char* name) { host_thread_rename(host_thread_self(), name); }
D1_ENHANCED(000f7e40, thread_set_name_enhanced);
D1_GAME_ABI void thread_set_core_enhanced(const uint64_t* handle, int32_t core) {
    const uint64_t mask = core == 7 ? 0x30 : core == 8 ? 0x3f : uint64_t(int64_t(int32_t(1u << (uint32_t(core) & 0x1f))));
    host_thread_set_affinity(thread(*handle), mask);
}
D1_ENHANCED(000f7e70, thread_set_core_enhanced);

}  // namespace d1::engine
