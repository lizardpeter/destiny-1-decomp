// Oodle's threads, locks, events and clocks on the console's kernel (include/external_libraries/oodle/platform_threads.h).
// Verified by tests/replay/verify_oodle_threads.py. Names: records/names.tsv.
#include "external_libraries/oodle/platform_threads.h"

namespace d1::oodle {
namespace {
template <uint64_t kVa, class R = int32_t, class... A>
R console(A... a) { return game_function<D1_GAME_ABI R(A...)>(kVa)(a...); }
const char* text(uint64_t va) { return &image_global<const char>(va); }
int32_t signal(uint64_t semaphore) { return console<0x012ab330>(semaphore, int32_t(1)); }      // sceKernelSignalSema
int32_t delete_semaphore(uint64_t semaphore) { return console<0x012ab320>(semaphore); }        // sceKernelDeleteSema
uint64_t self() { return console<0x012ab3d0, uint64_t>(); }                                    // scePthreadSelf
int32_t get_schedule(uint64_t thread, int32_t* policy, int32_t* priority) {                    // scePthreadGetschedparam
    return console<0x012ac4e0>(thread, policy, priority);
}
int32_t set_self(void* thread) { return console<0x012ac500>(image_global<uint32_t>(kSelfKey), thread); }  // scePthreadSetspecific
constexpr int32_t kNotSet = int32_t(0x80020010);  // SCE_KERNEL_ERROR_EBUSY
constexpr uint32_t kAllAndClear = 0x21;           // wait for the whole pattern, then clear it
constexpr int32_t kRecursive = 2;
}  // namespace

D1_GAME_ABI uint32_t broadcast_lock_init(BroadcastLock* l) {
    LockHandles* h = l->handles = aligned<LockHandles>(l);
    if (console<0x012aaa60>(&h->mutex, static_cast<void*>(nullptr)) != 0) return 0;           // pthread_mutex_init
    if (console<0x012abe80>(&h->condition, static_cast<void*>(nullptr)) == 0) return 1;       // pthread_cond_init
    console<0x012aaa70>(&h->mutex);                                                           // pthread_mutex_destroy
    return 0;
}
D1_FAITHFUL(01275730, broadcast_lock_init);
D1_GAME_ABI int32_t broadcast_lock_take(BroadcastLock* l) { return console<0x012ab500>(&l->handles->mutex); }  // pthread_mutex_lock
D1_FAITHFUL(01275780, broadcast_lock_take);
D1_GAME_ABI int32_t broadcast_lock_leave(BroadcastLock* l) { return console<0x012ab510>(&l->handles->mutex); }  // pthread_mutex_unlock
D1_FAITHFUL(01275790, broadcast_lock_leave);
D1_GAME_ABI int32_t broadcast_lock_wake(BroadcastLock* l) {
    LockHandles* h = l->handles;
    console<0x012ac4a0>(&h->condition);  // pthread_cond_broadcast
    return console<0x012ab510>(&h->mutex);
}
D1_FAITHFUL(012757a0, broadcast_lock_wake);

D1_GAME_ABI void ticks_init() {
    image_global<double>(kSecondsPerTick) = 1.0 / double(console<0x012aac80, uint64_t>());  // sceKernelGetTscFrequency
}
D1_FAITHFUL(01275930, ticks_init);
D1_GAME_ABI uint64_t process_time() { return console<0x012ac4b0, uint64_t>(); }  // sceKernelGetProcessTime
D1_FAITHFUL(01275970, process_time);

D1_GAME_ABI void thread_self_init() {
    uint32_t key;
    const int32_t r = console<0x012ac4c0>(&key, static_cast<void*>(nullptr));  // scePthreadKeyCreate
    image_global<uint32_t>(kSelfKey) = r == 0 ? key : ~0u;
}
D1_FAITHFUL(01275aa0, thread_self_init);
D1_GAME_ABI Thread* thread_self() { return console<0x012ac4d0, Thread*>(image_global<uint32_t>(kSelfKey)); }  // scePthreadGetspecific
D1_FAITHFUL(01275ad0, thread_self);

D1_GAME_ABI uint32_t thread_create(Thread* t, ThreadMain entry, uint32_t stack, void* argument, uint32_t flags, const char* name) {
    auto* r = aligned<ThreadRecord>(t);
    r->number = __atomic_fetch_add(&image_global<int64_t>(kThreadCount), 1, __ATOMIC_SEQ_CST);
    r->entry = entry, r->argument = argument, r->name = name;
    if (console<0x012ab310>(&r->start, text(kThreadStartName), uint32_t(1), int32_t(0), int32_t(0x20000000),
                            static_cast<void*>(nullptr)) != 0)  // sceKernelCreateSema
        assertion_failed(0x9f, kThreadCreateName, kSemaphoreFailed);
    char called[32];
    called[0] = 0;
    if (name) {
        const int32_t length = int32_t(console<0x012aa810, uint64_t>(name)) + 1;  // strlen
        console<0x012aa7c0, void*>(static_cast<void*>(called), static_cast<const void*>(name), uint64_t(length <= 0x1f ? length : 0x1f));  // memcpy
        called[31] = 0;
    }
    __atomic_store_n(&t->record, r, __ATOMIC_RELEASE);
    uint64_t attributes;
    console<0x012ab3f0>(&attributes);                   // scePthreadAttrInit
    console<0x012ab400>(&attributes, uint64_t(stack));  // scePthreadAttrSetstacksize
    console<0x012abf70>(&attributes, int32_t(0));       // scePthreadAttrSetdetachstate
    const int32_t made = console<0x012ab430>(&r->thread, &attributes, kImageBase + 0x01275d20, static_cast<void*>(t),
                                             called[0] ? static_cast<const char*>(called) : nullptr);  // scePthreadCreate
    console<0x012ab440>(&attributes);                                                                  // scePthreadAttrDestroy
    if (made != 0) {
        assertion_failed(0xbe, kThreadCreateName, kCreateFailed);
        delete_semaphore(r->start);
        return 0;
    }
    int32_t policy = 0, priority = 0;
    if (get_schedule(self(), &policy, &priority) != 0) stop();
    if (console<0x012ac4f0>(r->thread, policy, &priority) != 0) stop();  // scePthreadSetschedparam
    __atomic_store_n(&t->record, r, __ATOMIC_RELEASE);
    if (!(flags & 1)) signal(r->start);
    return 1;
}
D1_FAITHFUL(01275b00, thread_create);
D1_GAME_ABI uint32_t thread_entry(Thread* t) {
    ThreadRecord* r = __atomic_load_n(&t->record, __ATOMIC_ACQUIRE);
    set_self(t);
    console<0x012ab340>(r->start, int32_t(1), static_cast<uint32_t*>(nullptr));  // sceKernelWaitSema
    const uint32_t result = r->entry(r->argument);
    set_self(nullptr);
    return result;
}
D1_FAITHFUL(01275d20, thread_entry);
D1_GAME_ABI int32_t thread_start(Thread* t) { return signal(__atomic_load_n(&t->record, __ATOMIC_ACQUIRE)->start); }
D1_FAITHFUL(01275d80, thread_start);
D1_GAME_ABI void thread_set_priority(Thread* t, uint32_t level) {
    const ThreadRecord* r = __atomic_load_n(&t->record, __ATOMIC_ACQUIRE);
    int32_t policy = 0, priority = 0;
    if (get_schedule(r->thread, &policy, &priority) != 0) stop();
    if (!priority_level(level)) return;
    if (level >= 0x12 && level <= 0x14) get_schedule(self(), &policy, &priority);
    // (each level works out a priority of its own, and then all of them get this one, B0237)
    priority = kLowestPriority;
    if (console<0x012ac510>(r->thread, policy, &priority) != 0) stop();  // pthread_setschedparam
}
D1_FAITHFUL(01275da0, thread_set_priority);
D1_GAME_ABI uint64_t thread_id() { return self(); }
D1_FAITHFUL(01275ef0, thread_id);
D1_GAME_ABI int32_t yield() { return console<0x012ab3a0>(); }  // scePthreadYield
D1_FAITHFUL(01275fa0, yield);

D1_GAME_ABI uint32_t mutex_init(Mutex* m) {
    m->handle = aligned<uint64_t>(m);
    uint64_t attributes;
    console<0x012ab2c0>(&attributes);              // scePthreadMutexattrInit
    console<0x012ab2d0>(&attributes, kRecursive);  // scePthreadMutexattrSettype
    if (console<0x012ab130>(m->handle, &attributes, text(kMutexName)) == 0) return 1;  // scePthreadMutexInit
    stop();
    return 0;
}
D1_FAITHFUL(01275f00, mutex_init);
D1_GAME_ABI void mutex_lock(Mutex* m) {
    if (console<0x012ab110>(m->handle) != 0) stop();  // scePthreadMutexLock
}
D1_FAITHFUL(01275f60, mutex_lock);
D1_GAME_ABI void mutex_unlock(Mutex* m) {
    if (console<0x012ab120>(m->handle) != 0) stop();  // scePthreadMutexUnlock
}
D1_FAITHFUL(01275f80, mutex_unlock);

D1_GAME_ABI uint32_t event_init(Event* e) {
    e->self = e;
    return console<0x012ab350>(&e->handle, text(kEventName), uint32_t(0x22), uint64_t(0), static_cast<void*>(nullptr)) == 0;  // sceKernelCreateEventFlag
}
D1_FAITHFUL(01275fc0, event_init);
D1_GAME_ABI uint32_t event_wait(Event* e, int32_t ms) {
    const uint64_t handle = e->self->handle;
    uint64_t* const nothing = nullptr;
    if (ms != 0) {
        uint32_t timeout = uint32_t(ms) * 1000u;
        return console<0x012ab370>(handle, uint64_t(1), kAllAndClear, nothing, ms == -1 ? nullptr : &timeout) == 0;  // sceKernelWaitEventFlag
    }
    const int32_t r = console<0x012ac520>(handle, uint64_t(1), kAllAndClear, nothing);  // sceKernelPollEventFlag
    if (r == 0) return 1;
    if (r != kNotSet) assertion_failed(0x2e8, kEventWaitName, kPollFailed);
    return 0;
}
D1_FAITHFUL(01275ff0, event_wait);
D1_GAME_ABI int32_t event_clear(Event* e) { return console<0x012ab390>(e->self->handle, uint64_t(0)); }  // sceKernelClearEventFlag
D1_FAITHFUL(012760a0, event_clear);
D1_GAME_ABI void event_set(Event* e) {
    if (console<0x012ab380>(e->self->handle, uint64_t(1)) != 0) stop();  // sceKernelSetEventFlag
}
D1_FAITHFUL(012760b0, event_set);

}  // namespace d1::oodle
