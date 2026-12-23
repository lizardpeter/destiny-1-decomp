// The PC's threads, semaphores and event flags (host_sync.h).
#include "host_sync.h"

#include <pthread.h>
#include <sched.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstring>
#include <mutex>
#include <string>

#include "hle.h"
#include "runtime.h"

namespace d1 {

// ------------------------------------------------------------------ semaphores
// waiters / multi: threads blocked in a wait, and how many of them want more than one unit. A signal wakes
// only as many single-unit waiters as units arrived (notify_one each): the game's job system signals its
// workers' semaphores many times a frame, and waking every waiter for each unit (notify_all) made most of the
// CPU time context switches. Wakes happen under the lock, so once a destroy holds it nothing else touches the
// object.
struct HostSemaphore {
    std::mutex m;
    std::condition_variable cv;
    int count, max;
    std::string name;
    int waiters = 0, multi = 0;
};

HostSemaphore* host_semaphore_create(int initial, int max, const char* name) {
    auto* s = new HostSemaphore;
    s->count = initial, s->max = max;
    if (name) s->name = name;
    return s;
}
int host_semaphore_destroy(HostSemaphore* s) {
    if (!s) return kHostInvalid;
    {
        std::lock_guard lk(s->m);
        if (s->waiters) return kHostBusy;
    }
    delete s;
    return 0;
}
// (with its lock held)
static void semaphore_add(HostSemaphore* s, int n) {
    s->count += n;
    if (s->multi > 0) s->cv.notify_all();
    else for (int i = std::min(n, s->waiters); i > 0; --i) s->cv.notify_one();
}
int host_semaphore_signal(HostSemaphore* s, int n) {
    if (!s || n < 1) return kHostInvalid;
    std::lock_guard lk(s->m);
    if (s->count + n > s->max) {
        // (the job system counts pending wakeups by whether its signal succeeded, 0xF4E40: a signal that
        // silently clamped would lose track of sleeping workers)
        static std::atomic<int> logged{0};
        if (logged.fetch_add(1) < 5)
            log("semaphore '%s': signal %d past max %d (count %d) refused", s->name.c_str(), n, s->max, s->count);
        return kHostInvalid;
    }
    semaphore_add(s, n);
    return 0;
}
void host_semaphore_fill(HostSemaphore* s, int n) {
    if (!s) return;
    std::lock_guard lk(s->m);
    if (const int fits = std::min(n, s->max - s->count); fits > 0) semaphore_add(s, fits);
}
int host_semaphore_wait(HostSemaphore* s, int n, uint32_t* timeout_us) {
    if (!s || n < 1 || n > s->max) return kHostInvalid;
    std::unique_lock lk(s->m);
    auto ready = [&] { return s->count >= n; };
    if (ready()) {
        s->count -= n;  // available now (a timed wait used none of its time)
        return 0;
    }
    ++s->waiters;
    if (n > 1) ++s->multi;
    struct Leave {
        HostSemaphore* s;
        int n;
        ~Leave() { --s->waiters, s->multi -= n > 1; }
    } leave{s, n};
    if (timeout_us) {
        const auto start = std::chrono::steady_clock::now();
        if (!s->cv.wait_for(lk, std::chrono::microseconds(*timeout_us), ready)) {
            *timeout_us = 0;
            return kHostTimedOut;
        }
        const auto used = std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - start).count();
        *timeout_us = used >= int64_t(*timeout_us) ? 0 : uint32_t(*timeout_us - used);
    } else {
        s->cv.wait(lk, ready);
    }
    s->count -= n;
    return 0;
}

// ------------------------------------------------------------------ event flags
struct HostEventFlag {
    std::mutex m;
    std::condition_variable cv;
    uint64_t bits;
    std::string name;
    int waiters = 0;
};
static bool event_match(uint64_t have, uint64_t want, uint32_t mode) {
    return (mode & kEventAll) ? (have & want) == want : (have & want) != 0;
}
static void event_after_wait(HostEventFlag* e, uint64_t want, uint32_t mode) {
    if (mode & kEventClearAll) e->bits = 0;
    else if (mode & kEventClearPattern) e->bits &= ~want;
}

HostEventFlag* host_event_create(uint64_t bits, const char* name) {
    auto* e = new HostEventFlag;
    e->bits = bits;
    if (name) e->name = name;
    return e;
}
int host_event_destroy(HostEventFlag* e) {
    if (!e) return kHostInvalid;
    {
        std::lock_guard lk(e->m);
        if (e->waiters) return kHostBusy;
    }
    delete e;
    return 0;
}
void host_event_set(HostEventFlag* e, uint64_t bits) {
    std::lock_guard lk(e->m);
    e->bits |= bits;
    e->cv.notify_all();
}
void host_event_clear(HostEventFlag* e, uint64_t keep) {
    std::lock_guard lk(e->m);
    e->bits &= keep;
}
int host_event_wait(HostEventFlag* e, uint64_t want, uint32_t mode, uint64_t* result, uint32_t* timeout_us) {
    std::unique_lock lk(e->m);
    auto ready = [&] { return event_match(e->bits, want, mode); };
    if (!ready()) {
        ++e->waiters;
        struct Leave {
            HostEventFlag* e;
            ~Leave() { --e->waiters; }
        } leave{e};
        if (timeout_us) {
            if (!e->cv.wait_for(lk, std::chrono::microseconds(*timeout_us), ready)) {
                if (result) *result = e->bits;
                *timeout_us = 0;
                return kHostTimedOut;
            }
        } else {
            e->cv.wait(lk, ready);
        }
    }
    if (result) *result = e->bits;
    event_after_wait(e, want, mode);
    return 0;
}
int host_event_poll(HostEventFlag* e, uint64_t want, uint32_t mode, uint64_t* result) {
    std::lock_guard lk(e->m);
    if (result) *result = e->bits;
    if (!event_match(e->bits, want, mode)) return kHostBusy;
    event_after_wait(e, want, mode);
    return 0;
}

// ------------------------------------------------------------------ mutexes
struct HostMutex {
    pthread_mutex_t m;
    std::string name;
};
static std::mutex g_mutex_lazy;
HostMutex* host_mutex_create(HostMutexKind kind, const char* name) {
    auto* m = new HostMutex;
    pthread_mutexattr_t a;
    pthread_mutexattr_init(&a);
    pthread_mutexattr_settype(&a, kind == kMutexRecursive ? PTHREAD_MUTEX_RECURSIVE
                                  : kind == kMutexPlain   ? PTHREAD_MUTEX_NORMAL
                                                          : PTHREAD_MUTEX_ERRORCHECK);
    pthread_mutex_init(&m->m, &a);
    pthread_mutexattr_destroy(&a);
    if (name) m->name = name;
    return m;
}
HostMutex* host_mutex_at(HostMutex** slot) {
    if (reinterpret_cast<uintptr_t>(*slot) <= 3) {
        std::lock_guard lk(g_mutex_lazy);
        const uintptr_t v = reinterpret_cast<uintptr_t>(*slot);
        // (FreeBSD's static initializers: 0 the default, error-checking; 1 adaptive, a plain one; 2 and 3
        // recursive)
        if (v <= 3) *slot = host_mutex_create(v == 0 ? kMutexChecked : v == 1 ? kMutexPlain : kMutexRecursive, nullptr);
    }
    return *slot;
}
void host_mutex_destroy(HostMutex** slot) {
    if (reinterpret_cast<uintptr_t>(*slot) > 3) {
        pthread_mutex_destroy(&(*slot)->m);
        delete *slot;
    }
    *slot = nullptr;
}
int host_mutex_lock(HostMutex* m) { return pthread_mutex_lock(&m->m); }
int host_mutex_trylock(HostMutex* m) { return pthread_mutex_trylock(&m->m); }
int host_mutex_unlock(HostMutex* m) { return pthread_mutex_unlock(&m->m); }
void* host_mutex_native(HostMutex* m) { return &m->m; }

// ------------------------------------------------------------------ threads
struct HostThread {
    pthread_t host{};
    std::string name;
    ThreadEntry entry = nullptr;
    void* arg = nullptr;
    void* tcb = nullptr;
    int priority = 700;
    uint64_t affinity = 0x7F;
    void* ret = nullptr;
};
static thread_local HostThread* t_self = nullptr;
// host_thread_exit returns to the thread's start without unwinding the game's frames (they have no host
// unwind information; Windows would crash walking them).
static thread_local uint64_t t_exit_sp = 0;

void register_guest_thread(const char* name);  // runtime.cpp

static void* thread_start(void* p) {
    auto* t = static_cast<HostThread*>(p);
    t_self = t;
    register_guest_thread(t->name.c_str());
    t->tcb = tls_create_thread_block();
    tls_set_current(t->tcb);
    if (!t->name.empty()) os::set_thread_name(t->name.c_str());
    t->ret = reinterpret_cast<void*>(d1_call_guest_exitable(reinterpret_cast<const void*>(t->entry),
                                                            reinterpret_cast<uint64_t>(t->arg), &t_exit_sp));
    t_exit_sp = 0;
    return t->ret;
}

HostThread* host_thread_create(ThreadEntry entry, void* arg, uint64_t stack, bool detached, int priority,
                               uint64_t affinity, const char* name, HostThread** publish, int* error) {
    auto* t = new HostThread;
    t->entry = entry, t->arg = arg, t->priority = priority, t->affinity = affinity;
    if (name) t->name = name;
    pthread_attr_t ha;
    pthread_attr_init(&ha);
    pthread_attr_setstacksize(&ha, std::max<uint64_t>(stack, 256 * 1024) + 64 * 1024);
    if (detached) pthread_attr_setdetachstate(&ha, PTHREAD_CREATE_DETACHED);
    if (publish) *publish = t;
    const int r = pthread_create(&t->host, &ha, thread_start, t);
    pthread_attr_destroy(&ha);
    if (r) {
        if (publish) *publish = nullptr;
        if (error) *error = r;
        delete t;
        return nullptr;
    }
    log("thread created: %s (entry %s)", name ? name : "?", describe_addr(reinterpret_cast<uint64_t>(entry)).c_str());
    return t;
}
// the calling thread's record, made for a thread the game did not start (the main thread, host callbacks)
HostThread* host_thread_self_named(const char* name) {
    if (!t_self) {
        t_self = new HostThread;
        t_self->host = pthread_self();
        if (name) t_self->name = name;
    }
    return t_self;
}
HostThread* host_thread_self() { return host_thread_self_named(nullptr); }
int host_thread_join(HostThread* t, void** result) { return pthread_join(t->host, result) ? kHostInvalid : 0; }
int host_thread_detach(HostThread* t) { return pthread_detach(t->host) ? kHostInvalid : 0; }
int host_thread_cancel(HostThread* t) { return pthread_cancel(t->host) ? kHostInvalid : 0; }
void host_thread_exit(void* result) {
    if (t_exit_sp) d1_guest_exit(t_exit_sp, reinterpret_cast<uint64_t>(result));
    pthread_exit(result);
    __builtin_unreachable();  // (winpthreads does not declare pthread_exit noreturn)
}
void host_thread_rename(HostThread* t, const char* name) {
    if (!name) return;
    t->name = name;
    if (t == t_self) os::set_thread_name(name);  // (the OS's own name, where it is the calling thread)
}
int host_thread_priority(HostThread* t) { return t->priority; }
void host_thread_set_priority(HostThread* t, int priority) { t->priority = priority; }
uint64_t host_thread_affinity(HostThread* t) { return t->affinity; }
void host_thread_set_affinity(HostThread* t, uint64_t mask) { t->affinity = mask; }
uint32_t host_thread_id() { return os::thread_id(); }
void host_thread_yield() { sched_yield(); }

}  // namespace d1
