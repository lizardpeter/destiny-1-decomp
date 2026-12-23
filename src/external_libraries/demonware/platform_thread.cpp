// DemonWare's threads, mutexes, semaphores and time on the console's (include/external_libraries/demonware/platform_thread.h).
// Verified by tests/replay/verify_demonware_thread.py. Names: records/names.tsv.
// B0242: elapsed times are differences of the wall clock. B0243: a mutex's attributes are never freed. B0244: a thread that
// did not start is joined through whatever its object held.
#include "external_libraries/demonware/platform_thread.h"

namespace d1::demonware {
namespace {
template <uint64_t kVa, class... A>
int32_t console(A... a) { return game_function<D1_GAME_ABI int32_t(A...)>(kVa)(a...); }
const char* text(uint64_t va) { return &image_global<const char>(va); }

void complain(uint64_t function, uint32_t line, uint64_t message, int32_t error) {
    game_function<D1_GAME_ABI void(int32_t, const char*, const char*, const char*, const char*, uint32_t, const char*, ...)>(0x0123f1b0)(
        3, text(0x016bc392), text(0x016bc397), text(0x016bc3c3), text(function), line, text(message), error);
}
struct ConsoleTime {  // SceKernelTimeval
    int64_t seconds, us;
};
ConsoleTime console_time() {
    ConsoleTime t;
    console<0x012aaca0>(&t);  // sceKernelGettimeofday
    return t;
}
}  // namespace

D1_GAME_ABI bool thread_create(ThreadStart start, void* run, uint64_t* handle, int32_t, uint32_t, uint32_t, uint32_t) {
    return console<0x012ab430, uint64_t*, void*, ThreadStart, void*, const char*>(handle, nullptr, start, run, nullptr) == 0;  // scePthreadCreate
}
D1_FAITHFUL(0123f440, thread_create);
D1_GAME_ABI void thread_join(const uint64_t* handle) { console<0x012ab450, uint64_t, void**>(*handle, nullptr); }  // scePthreadJoin
D1_FAITHFUL(0123f480, thread_join);
D1_GAME_ABI void* thread_main(ThreadRun* run) {
    int32_t result = run->runnable->table->run(run->runnable, run->args);
    run->thread->running = 0;
    console<0x012ab3e0>(&result);  // scePthreadExit
    __builtin_unreachable();
}
D1_FAITHFUL(01228e30, thread_main);

D1_GAME_ABI uint64_t mutex_create() {
    uint64_t attributes, m;
    const auto fail = [](uint32_t line, uint64_t message, int32_t error) {
        complain(0x016bc421, line, message, error);
        return uint64_t(0);
    };
    if (const int32_t e = console<0x012ab2c0>(&attributes)) return fail(0x16, 0x016bc42d, e);     // scePthreadMutexattrInit
    if (const int32_t e = console<0x012ab2d0>(&attributes, 2)) return fail(0x1e, 0x016bc454, e);  // Settype: recursive
    if (const int32_t e = console<0x012ab130, uint64_t*, uint64_t*, const char*>(&m, &attributes, nullptr)) return fail(0x26, 0x016bc47e, e);
    return m;  // (B0243)
}
D1_FAITHFUL(0123ea60, mutex_create);
D1_GAME_ABI bool mutex_lock(uint64_t* m) {
    const int32_t e = console<0x012ab110>(m);
    if (e) complain(0x016bc4a1, 0x33, 0x016bc4a6, e);
    return e == 0;
}
D1_FAITHFUL(0123eb90, mutex_lock);
D1_GAME_ABI bool mutex_unlock(uint64_t* m) {
    const int32_t e = console<0x012ab120>(m);
    if (e) complain(0x016bc4c9, 0x3d, 0x016bc4d0, e);
    return e == 0;
}
D1_FAITHFUL(0123ebf0, mutex_unlock);
D1_GAME_ABI bool mutex_destroy(uint64_t* m) {
    const int32_t e = console<0x012ab2f0>(m);
    if (e) complain(0x016bc4f5, 0x47, 0x016bc4fd, e);
    return e == 0;
}
D1_FAITHFUL(0123ec50, mutex_destroy);

D1_GAME_ABI uint64_t semaphore_create(int32_t initial, int32_t most) {
    uint64_t s;
    const int32_t e = console<0x012ab310, uint64_t*, const char*, uint32_t, int32_t, int32_t, void*>(&s, text(0x016cd0ba), 1, initial, most, nullptr);
    if (!e) return s;
    game_function<D1_GAME_ABI int32_t(void*, const char*, ...)>(0x01019e90)(image_global<void*>(0x01a1f1b8), text(0x016cd0bb), e);  // fprintf(stderr)
    return 0;
}
D1_FAITHFUL(012aa440, semaphore_create);
D1_GAME_ABI void semaphore_destroy(const uint64_t* s) { console<0x012ab320>(*s); }
D1_FAITHFUL(012aa4c0, semaphore_destroy);
D1_GAME_ABI void semaphore_signal(const uint64_t* s) { console<0x012ab330>(*s, 1); }
D1_FAITHFUL(012aa4d0, semaphore_signal);
D1_GAME_ABI bool semaphore_wait(const uint64_t* s) { return console<0x012ab340, uint64_t, int32_t, uint32_t*>(*s, 1, nullptr) == 0; }
D1_FAITHFUL(012aa4e0, semaphore_wait);

D1_GAME_ABI uint64_t time_us() {
    const ConsoleTime t = console_time();
    return uint64_t(t.seconds) * 1000000 + uint64_t(t.us);  // (B0242)
}
D1_FAITHFUL(0123f750, time_us);
D1_GAME_ABI uint32_t time_ms() {
    const ConsoleTime t = console_time();
    return uint32_t(t.seconds) * 1000 + uint32_t(t.us / 1000);
}
D1_FAITHFUL(0123f7f0, time_ms);
D1_GAME_ABI void sleep_ms(uint32_t ms) { console<0x012ab3b0>(ms * 1000); }  // sceKernelUsleep
D1_FAITHFUL(0123f7e0, sleep_ms);

}  // namespace d1::demonware
