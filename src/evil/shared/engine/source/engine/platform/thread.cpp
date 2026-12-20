// The engine's platform threading (include/engine/platform/thread.h), as the console build does it: the
// console's libkernel semaphores, event flags and pthreads, through the executable's import stubs.
// B0222: event_wait_ms reports the low bit of the kernel's result, so a timed wait is never a success.
// The file path is a proposal (docs/source-tree.md); the names are made up (records/names.tsv).
#include "engine/platform/thread.h"

namespace d1::engine {
namespace {
template <class F>
F* kernel(uint64_t stub) { return game_function<F>(stub); }
using u64 = uint64_t;
void* engine_new(size_t n) { return kernel<D1_GAME_ABI void*(size_t)>(0x012aacb0)(n); }  // operator new
void engine_delete(void* p) { kernel<D1_GAME_ABI void(void*)>(0x012aaa40)(p); }          // operator delete
int32_t create_sema(u64* out, const char* name, uint32_t attr, int32_t init, int32_t max, void* opt) {
    return kernel<D1_GAME_ABI int32_t(u64*, const char*, uint32_t, int32_t, int32_t, void*)>(0x012ab310)(out, name, attr, init, max, opt);
}
int32_t delete_sema(u64 s) { return kernel<D1_GAME_ABI int32_t(u64)>(0x012ab320)(s); }
int32_t signal_sema(u64 s, int32_t n) { return kernel<D1_GAME_ABI int32_t(u64, int32_t)>(0x012ab330)(s, n); }
int32_t wait_sema(u64 s, int32_t n, uint32_t* timeout) { return kernel<D1_GAME_ABI int32_t(u64, int32_t, uint32_t*)>(0x012ab340)(s, n, timeout); }
int32_t wait_flag(u64 e, u64 pattern, uint32_t mode, u64* result, uint32_t* timeout) {
    return kernel<D1_GAME_ABI int32_t(u64, u64, uint32_t, u64*, uint32_t*)>(0x012ab370)(e, pattern, mode, result, timeout);
}
u64 self() { return kernel<D1_GAME_ABI u64()>(0x012ab3d0)(); }
PlatformThread*& current_slot() {
    return *reinterpret_cast<PlatformThread**>(static_cast<uint8_t*>(guest_thread_pointer()) + image_global<int64_t>(kCurrentThreadTls));
}
}  // namespace

D1_GAME_ABI u64 semaphore_create(int32_t initial, int32_t max) {
    u64 s;  // (B0223: returned uninitialised when the kernel refuses)
    create_sema(&s, &image_global<const char>(kSemaphoreName), 1, initial, max, nullptr);
    return s;
}
D1_FAITHFUL(000f51c0, semaphore_create);
D1_GAME_ABI bool semaphore_destroy(u64 s) { return delete_sema(s) == 0; }
D1_FAITHFUL(000f5210, semaphore_destroy);
D1_GAME_ABI bool semaphore_signal(u64 s) { return signal_sema(s, 1) == 0; }
D1_FAITHFUL(000f5220, semaphore_signal);
D1_GAME_ABI bool semaphore_wait(u64 s) { return wait_sema(s, 1, nullptr) == 0; }
D1_FAITHFUL(000f5240, semaphore_wait);
D1_GAME_ABI bool semaphore_wait_ms(u64 s, int32_t ms) {
    uint32_t timeout = uint32_t(ms) * 1000u;
    return wait_sema(s, 1, &timeout) == 0;
}
D1_FAITHFUL(000f5280, semaphore_wait_ms);

D1_GAME_ABI PlatformEvent* event_create(bool manual, bool initial) {
    auto* e = static_cast<PlatformEvent*>(engine_new(0x10));
    kernel<D1_GAME_ABI int32_t(u64*, const char*, uint32_t, u64, void*)>(0x012ab350)(&e->handle, &image_global<const char>(kEventName), 0x22, uint8_t(initial), nullptr);
    e->manual = manual;
    return e;
}
D1_FAITHFUL(000f5a80, event_create);
D1_GAME_ABI void event_destroy(PlatformEvent* e) {
    kernel<D1_GAME_ABI int32_t(u64)>(0x012ab360)(e->handle);
    if (e) engine_delete(e);
}
D1_FAITHFUL(000f5ad0, event_destroy);
D1_GAME_ABI void event_wait(PlatformEvent* e) {
    u64 result;
    wait_flag(e->handle, 1, e->manual ? 0x01 : 0x21, &result, nullptr);
}
D1_FAITHFUL(000f5b00, event_wait);
D1_GAME_ABI bool event_wait_ms(PlatformEvent* e, int32_t ms) {
    const uint32_t mode = e->manual ? 0x01 : 0x21;
    if (ms == -1) {
        wait_flag(e->handle, 1, mode, nullptr, nullptr);
        return true;
    }
    if (ms <= 0) return false;
    uint32_t timeout = uint32_t(ms) * 1000u;
    return wait_flag(e->handle, 1, mode, nullptr, &timeout) & 1;  // (B0222: the result code's low bit)
}
D1_FAITHFUL(000f5b60, event_wait_ms);
D1_GAME_ABI void event_set(PlatformEvent* e) { kernel<D1_GAME_ABI int32_t(u64, u64)>(0x012ab380)(e->handle, 1); }
D1_FAITHFUL(000f5be0, event_set);
D1_GAME_ABI void event_reset(PlatformEvent* e) { kernel<D1_GAME_ABI int32_t(u64, u64)>(0x012ab390)(e->handle, 0); }
D1_FAITHFUL(000f5c00, event_reset);

D1_GAME_ABI bool thread_yield() {
    kernel<D1_GAME_ABI int32_t()>(0x012ab3a0)();
    return true;
}
D1_FAITHFUL(000f7680, thread_yield);
D1_GAME_ABI void thread_sleep_ms(int32_t ms) { kernel<D1_GAME_ABI int32_t(uint32_t)>(0x012ab3b0)(uint32_t(ms) * 1000u); }
D1_FAITHFUL(000f7690, thread_sleep_ms);
D1_GAME_ABI void thread_set_priority(const u64* handle, uint32_t level) {
    kernel<D1_GAME_ABI int32_t(u64, int32_t)>(0x012ab3c0)(*handle, (&image_global<const int32_t>(kPriorityTable))[level]);
}
D1_FAITHFUL(000f7b90, thread_set_priority);
D1_GAME_ABI PlatformThread* thread_current() {
    if (!current_slot()) {
        current_slot() = &image_global<PlatformThread>(kOutsideThread);
        current_slot()->handle = self();
    }
    return current_slot();
}
D1_FAITHFUL(000f7bd0, thread_current);
D1_GAME_ABI int64_t thread_current_id() { return *reinterpret_cast<const int32_t*>(self()); }  // (struct pthread's tid)
D1_FAITHFUL(000f7c30, thread_current_id);
D1_GAME_ABI void thread_entry(PlatformThread* t) {
    current_slot() = t;
    wait_sema(t->start, 1, nullptr);
    int32_t result = t->entry(t->arg);
    kernel<D1_GAME_ABI void(void*)>(0x012ab3e0)(&result);  // scePthreadExit
}
D1_FAITHFUL(000f7c50, thread_entry);
D1_GAME_ABI PlatformThread* thread_create(ThreadMain entry, void* arg, int32_t suspended, u64, const char* name,
                                          int32_t half_stack, u64* handle_out) {
    auto* t = static_cast<PlatformThread*>(engine_new(0x28));
    t->arg = arg, t->entry = entry;
    if (!name) name = &image_global<const char>(kThreadName);
    create_sema(&t->start, name, 1, 0, 1, nullptr);
    u64 attr;
    kernel<D1_GAME_ABI int32_t(u64*)>(0x012ab3f0)(&attr);
    kernel<D1_GAME_ABI int32_t(u64*, u64)>(0x012ab400)(&attr, half_stack ? u64(int64_t(int32_t(uint32_t(half_stack) * 2u))) : 0x40000);
    kernel<D1_GAME_ABI int32_t(u64*, int32_t)>(0x012ab410)(&attr, 0);
    int32_t priority = 0x2bc;
    kernel<D1_GAME_ABI int32_t(u64*, const int32_t*)>(0x012ab420)(&attr, &priority);
    kernel<D1_GAME_ABI int32_t(u64*, u64*, u64, void*, const char*)>(0x012ab430)(&t->handle, &attr, kImageBase + 0x000f7c50, t, name);
    kernel<D1_GAME_ABI int32_t(u64*)>(0x012ab440)(&attr);
    if (handle_out) *handle_out = t->handle;
    if (suspended == 0) signal_sema(t->start, 1);
    return t;
}
D1_FAITHFUL(000f7c90, thread_create);
D1_GAME_ABI int32_t thread_resume(PlatformThread* t) { return signal_sema(t->start, 1); }
D1_FAITHFUL(000f7db0, thread_resume);
D1_GAME_ABI void thread_destroy(PlatformThread* t) {
    if (!t->joined) kernel<D1_GAME_ABI int32_t(u64, void**)>(0x012ab450)(t->handle, nullptr);
    delete_sema(t->start);
    engine_delete(t);
}
D1_FAITHFUL(000f7dc0, thread_destroy);
D1_GAME_ABI void thread_join(PlatformThread* t) {
    kernel<D1_GAME_ABI int32_t(u64, void**)>(0x012ab450)(t->handle, nullptr);
    t->joined = 1;
}
D1_FAITHFUL(000f7df0, thread_join);
D1_GAME_ABI bool thread_join_checked(PlatformThread* t) {
    kernel<D1_GAME_ABI int32_t(u64, void**)>(0x012ab450)(t->handle, nullptr);
    t->joined = 1;
    return true;
}
D1_FAITHFUL(000f7e10, thread_join_checked);
D1_GAME_ABI void thread_set_name(const char* name) { kernel<D1_GAME_ABI int32_t(u64, const char*)>(0x012ab460)(self(), name); }
D1_FAITHFUL(000f7e40, thread_set_name);
D1_GAME_ABI void thread_set_core(const u64* handle, int32_t core) {
    self();  // (its answer is not used)
    const u64 mask = core == 7 ? 0x30 : core == 8 ? 0x3f : u64(int64_t(int32_t(1u << (uint32_t(core) & 0x1f))));
    kernel<D1_GAME_ABI int32_t(u64, u64)>(0x012ab470)(*handle, mask);
}
D1_FAITHFUL(000f7e70, thread_set_core);

}  // namespace d1::engine
