// The PC's condition variables (host_condition.h).
#include "host_condition.h"

#include <pthread.h>
#include <time.h>

#include <atomic>
#include <mutex>

#include "port.h"

namespace d1 {

struct HostCondition {
    pthread_cond_t c;
};
static pthread_mutex_t* native(HostMutex* m) { return static_cast<pthread_mutex_t*>(host_mutex_native(m)); }
// Timed waits run against the steady clock (winpthreads knows the real-time one only).
#if D1_WINDOWS
static constexpr clockid_t kClock = CLOCK_REALTIME;
#else
static constexpr clockid_t kClock = CLOCK_MONOTONIC;
#endif

HostCondition* host_condition_create() {
    auto* c = new HostCondition;
    pthread_condattr_t a;
    pthread_condattr_init(&a);
#if !D1_WINDOWS
    pthread_condattr_setclock(&a, kClock);
#endif
    pthread_cond_init(&c->c, &a);
    pthread_condattr_destroy(&a);
    return c;
}
HostCondition* host_condition_at(HostCondition** slot) {
    static std::mutex lazy;
    if (!*slot) {
        std::lock_guard lk(lazy);
        if (!*slot) *slot = host_condition_create();
    }
    return *slot;
}
// Destroyed condition variables are never freed: another thread may still be inside a wait or broadcast on them (the
// PS4 refuses such a destroy with EBUSY), and glibc operating on freed memory hangs in pthread_cond_broadcast. They
// are small; the count is logged occasionally.
void host_condition_destroy(HostCondition** slot) {
    static std::atomic<uint64_t> kept{0};
    if (*slot) {
        const uint64_t n = ++kept;
        if ((n & (n - 1)) == 0 && n >= 64) log("sync: %llu destroyed cond objects kept alive", (unsigned long long)n);
    }
    *slot = nullptr;
}
int host_condition_wait(HostCondition* c, HostMutex* m) { return pthread_cond_wait(&c->c, native(m)); }
int host_condition_wait_us(HostCondition* c, HostMutex* m, uint32_t us) {
    timespec ts;
    clock_gettime(kClock, &ts);
    const uint64_t ns = uint64_t(ts.tv_nsec) + uint64_t(us) * 1000;
    ts.tv_sec += time_t(ns / 1000000000);
    ts.tv_nsec = long(ns % 1000000000);
    return pthread_cond_timedwait(&c->c, native(m), &ts);
}
int host_condition_signal(HostCondition* c) { return pthread_cond_signal(&c->c); }
int host_condition_broadcast(HostCondition* c) { return pthread_cond_broadcast(&c->c); }

}  // namespace d1
