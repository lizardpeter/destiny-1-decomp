// libkernel threading: scePthread*, POSIX pthread_* (libScePosix), semaphores, event flags.
//
// PS4 pthread objects are pointers to opaque structures (FreeBSD libthr). A zero
// pointer is the static initializer, so every lock/wait lazily creates the host object.
#include <pthread.h>
#include <sched.h>
#include <time.h>
#include <unistd.h>

#include <array>
#include <atomic>
#include <condition_variable>
#include <cstring>
#include <mutex>
#include <string>
#include <utility>

#include "hle.h"
#include "runtime.h"
#include "pc_thread_keys.h"
#include "host_sync.h"
#include <cstdlib>
#include <new>

namespace d1 {

static int32_t sce(int r) { return r ? sce_err(to_ps4_errno(r)) : SCE_OK; }
static std::mutex g_lazy;

// ------------------------------------------------------------------ mutex
struct MutexAttr { int type = 1; int protocol = 0; };
struct Mutex { pthread_mutex_t m; std::string name; };

static int host_mutex_type(int t) {
    switch (t) {
    case 2: return PTHREAD_MUTEX_RECURSIVE;
    case 3: case 4: return PTHREAD_MUTEX_NORMAL;
    default: return PTHREAD_MUTEX_ERRORCHECK;
    }
}

static Mutex* make_mutex(int type, const char* name) {
    auto* m = new Mutex;
    pthread_mutexattr_t a;
    pthread_mutexattr_init(&a);
    pthread_mutexattr_settype(&a, host_mutex_type(type));
    pthread_mutex_init(&m->m, &a);
    pthread_mutexattr_destroy(&a);
    if (name) m->name = name;
    return m;
}
static Mutex* get_mutex(Mutex** p) {
    // FreeBSD static initializers: NULL (default), 1 (adaptive), 2 (recursive? errorcheck)
    if (reinterpret_cast<uintptr_t>(*p) <= 3) {
        std::lock_guard lk(g_lazy);
        uintptr_t v = reinterpret_cast<uintptr_t>(*p);
        if (v <= 3) *p = make_mutex(v == 0 ? 1 : (v == 1 ? 4 : 2), nullptr);
    }
    return *p;
}

static int32_t scePthreadMutexattrInit(MutexAttr** a) { *a = new MutexAttr; return SCE_OK; }
HLE("scePthreadMutexattrInit", scePthreadMutexattrInit)
static int32_t scePthreadMutexattrDestroy(MutexAttr** a) { delete *a; *a = nullptr; return SCE_OK; }
HLE("scePthreadMutexattrDestroy", scePthreadMutexattrDestroy)
static int32_t scePthreadMutexattrSettype(MutexAttr** a, int t) { (*a)->type = t; return SCE_OK; }
HLE("scePthreadMutexattrSettype", scePthreadMutexattrSettype)
static int32_t scePthreadMutexattrSetprotocol(MutexAttr** a, int p) { (*a)->protocol = p; return SCE_OK; }
HLE("scePthreadMutexattrSetprotocol", scePthreadMutexattrSetprotocol)

static int32_t scePthreadMutexInit(Mutex** m, MutexAttr** a, const char* name) {
    *m = make_mutex(a && *a ? (*a)->type : 1, name);
    return SCE_OK;
}
HLE("scePthreadMutexInit", scePthreadMutexInit)
static int32_t scePthreadMutexDestroy(Mutex** m) {
    if (reinterpret_cast<uintptr_t>(*m) > 3) { pthread_mutex_destroy(&(*m)->m); delete *m; }
    *m = nullptr;
    return SCE_OK;
}
HLE("scePthreadMutexDestroy", scePthreadMutexDestroy)
static int32_t scePthreadMutexLock(Mutex** m) { return sce(pthread_mutex_lock(&get_mutex(m)->m)); }
HLE("scePthreadMutexLock", scePthreadMutexLock)
static int32_t scePthreadMutexTrylock(Mutex** m) { return sce(pthread_mutex_trylock(&get_mutex(m)->m)); }
HLE("scePthreadMutexTrylock", scePthreadMutexTrylock)
static int32_t scePthreadMutexUnlock(Mutex** m) { return sce(pthread_mutex_unlock(&get_mutex(m)->m)); }
HLE("scePthreadMutexUnlock", scePthreadMutexUnlock)

// POSIX flavours return errno values
static int px(int r) { return r ? to_ps4_errno(r) : 0; }
static int p_mutexattr_init(MutexAttr** a) { *a = new MutexAttr; return 0; }
HLE("pthread_mutexattr_init", p_mutexattr_init)
static int p_mutexattr_settype(MutexAttr** a, int t) { (*a)->type = t; return 0; }
HLE("pthread_mutexattr_settype", p_mutexattr_settype)
static int p_mutex_init(Mutex** m, MutexAttr** a) { *m = make_mutex(a && *a ? (*a)->type : 1, nullptr); return 0; }
HLE("pthread_mutex_init", p_mutex_init)
static int p_mutex_destroy(Mutex** m) { scePthreadMutexDestroy(m); return 0; }
HLE("pthread_mutex_destroy", p_mutex_destroy)
static int p_mutex_lock(Mutex** m) { return px(pthread_mutex_lock(&get_mutex(m)->m)); }
HLE("pthread_mutex_lock", p_mutex_lock)
static int p_mutex_trylock(Mutex** m) { return px(pthread_mutex_trylock(&get_mutex(m)->m)); }
HLE("pthread_mutex_trylock", p_mutex_trylock)
static int p_mutex_unlock(Mutex** m) { return px(pthread_mutex_unlock(&get_mutex(m)->m)); }
HLE("pthread_mutex_unlock", p_mutex_unlock)

// ------------------------------------------------------------------ condition variables
struct Cond { pthread_cond_t c; };
static Cond* get_cond(Cond** p) {
    if (!*p) {
        std::lock_guard lk(g_lazy);
        if (!*p) {
            auto* c = new Cond;
            pthread_condattr_t a;
            pthread_condattr_init(&a);
#if !D1_WINDOWS
            pthread_condattr_setclock(&a, CLOCK_MONOTONIC);
#endif
            pthread_cond_init(&c->c, &a);
            *p = c;
        }
    }
    return *p;
}
static int32_t scePthreadCondattrInit(void** a) { *a = nullptr; return SCE_OK; }
HLE("scePthreadCondattrInit", scePthreadCondattrInit)
static int32_t scePthreadCondattrDestroy(void** a) { return SCE_OK; }
HLE("scePthreadCondattrDestroy", scePthreadCondattrDestroy)
static int32_t scePthreadCondInit(Cond** c, void**, const char*) { *c = nullptr; get_cond(c); return SCE_OK; }
HLE("scePthreadCondInit", scePthreadCondInit)
// Destroyed condition variables and semaphores are never freed: another thread may still be
// inside a wait or broadcast on them (the PS4 refuses such a destroy with EBUSY), and glibc
// operating on freed memory hangs in pthread_cond_broadcast. They are small; the count is
// logged occasionally.
static std::atomic<uint64_t> g_leaked_sync{0};
static void note_leak(const char* what) {
    const uint64_t n = ++g_leaked_sync;
    if ((n & (n - 1)) == 0 && n >= 64) log("sync: %llu destroyed %s objects kept alive", (unsigned long long)n, what);
}
static int32_t scePthreadCondDestroy(Cond** c) { if (*c) note_leak("cond"); *c = nullptr; return SCE_OK; }
HLE("scePthreadCondDestroy", scePthreadCondDestroy)
static int32_t scePthreadCondWait(Cond** c, Mutex** m) { return sce(pthread_cond_wait(&get_cond(c)->c, &get_mutex(m)->m)); }
HLE("scePthreadCondWait", scePthreadCondWait)
static int32_t scePthreadCondTimedwait(Cond** c, Mutex** m, uint32_t usec) {
    timespec ts;
#if D1_WINDOWS
    clock_gettime(CLOCK_REALTIME, &ts);  // winpthreads waits against the real-time clock
#else
    clock_gettime(CLOCK_MONOTONIC, &ts);
#endif
    uint64_t ns = uint64_t(ts.tv_nsec) + uint64_t(usec) * 1000;
    ts.tv_sec += ns / 1000000000;
    ts.tv_nsec = ns % 1000000000;
    return sce(pthread_cond_timedwait(&get_cond(c)->c, &get_mutex(m)->m, &ts));
}
HLE("scePthreadCondTimedwait", scePthreadCondTimedwait)
static int32_t scePthreadCondSignal(Cond** c) { return sce(pthread_cond_signal(&get_cond(c)->c)); }
HLE("scePthreadCondSignal", scePthreadCondSignal)
static int32_t scePthreadCondBroadcast(Cond** c) { return sce(pthread_cond_broadcast(&get_cond(c)->c)); }
HLE("scePthreadCondBroadcast", scePthreadCondBroadcast)

static int p_condattr_init(void** a) { *a = nullptr; return 0; }
HLE("pthread_condattr_init", p_condattr_init)
static int p_cond_init(Cond** c, void**) { *c = nullptr; get_cond(c); return 0; }
HLE("pthread_cond_init", p_cond_init)
static int p_cond_destroy(Cond** c) { scePthreadCondDestroy(c); return 0; }
HLE("pthread_cond_destroy", p_cond_destroy)
static int p_cond_wait(Cond** c, Mutex** m) { return px(pthread_cond_wait(&get_cond(c)->c, &get_mutex(m)->m)); }
HLE("pthread_cond_wait", p_cond_wait)
static int p_cond_signal(Cond** c) { return px(pthread_cond_signal(&get_cond(c)->c)); }
HLE("pthread_cond_signal", p_cond_signal)
static int p_cond_broadcast(Cond** c) { return px(pthread_cond_broadcast(&get_cond(c)->c)); }
HLE("pthread_cond_broadcast", p_cond_broadcast)

// ------------------------------------------------------------------ rwlock
struct RwLock { pthread_rwlock_t l; };
static RwLock* get_rw(RwLock** p) {
    if (!*p) {
        std::lock_guard lk(g_lazy);
        if (!*p) { auto* r = new RwLock; pthread_rwlock_init(&r->l, nullptr); *p = r; }
    }
    return *p;
}
static int32_t scePthreadRwlockInit(RwLock** r, void**, const char*) { *r = nullptr; get_rw(r); return SCE_OK; }
HLE("scePthreadRwlockInit", scePthreadRwlockInit)
static int32_t scePthreadRwlockDestroy(RwLock** r) { if (*r) { pthread_rwlock_destroy(&(*r)->l); delete *r; } *r = nullptr; return SCE_OK; }
HLE("scePthreadRwlockDestroy", scePthreadRwlockDestroy)
static int32_t scePthreadRwlockRdlock(RwLock** r) { return sce(pthread_rwlock_rdlock(&get_rw(r)->l)); }
HLE("scePthreadRwlockRdlock", scePthreadRwlockRdlock)
static int32_t scePthreadRwlockWrlock(RwLock** r) { return sce(pthread_rwlock_wrlock(&get_rw(r)->l)); }
HLE("scePthreadRwlockWrlock", scePthreadRwlockWrlock)
static int32_t scePthreadRwlockTryrdlock(RwLock** r) { return sce(pthread_rwlock_tryrdlock(&get_rw(r)->l)); }
HLE("scePthreadRwlockTryrdlock", scePthreadRwlockTryrdlock)
static int32_t scePthreadRwlockTrywrlock(RwLock** r) { return sce(pthread_rwlock_trywrlock(&get_rw(r)->l)); }
HLE("scePthreadRwlockTrywrlock", scePthreadRwlockTrywrlock)
static int32_t scePthreadRwlockUnlock(RwLock** r) { return sce(pthread_rwlock_unlock(&get_rw(r)->l)); }
HLE("scePthreadRwlockUnlock", scePthreadRwlockUnlock)

// ------------------------------------------------------------------ threads
// The console API over the PC's threads (host_sync.h), for the executable's callers not yet at the engine's
// own thread functions (enhanced/.../engine/platform/thread.cpp calls host_sync.h directly). A ScePthread is a
// HostThread.
struct ThreadAttr { uint64_t stack = 1 << 20; int detach = 0; int prio = 700; int policy = 1; uint64_t affinity = 0x7F; };
static int32_t host_result(int r) {
    switch (r) {
    case 0: return SCE_OK;
    case kHostTimedOut: return sce_err(60);
    case kHostBusy: return sce_err(16);
    default: return sce_err(22);
    }
}

static int32_t scePthreadAttrInit(ThreadAttr** a) { *a = new ThreadAttr; return SCE_OK; }
HLE("scePthreadAttrInit", scePthreadAttrInit)
static int32_t scePthreadAttrDestroy(ThreadAttr** a) { delete *a; *a = nullptr; return SCE_OK; }
HLE("scePthreadAttrDestroy", scePthreadAttrDestroy)
static int32_t scePthreadAttrSetstacksize(ThreadAttr** a, uint64_t s) { (*a)->stack = s; return SCE_OK; }
HLE("scePthreadAttrSetstacksize", scePthreadAttrSetstacksize)
static int32_t scePthreadAttrSetdetachstate(ThreadAttr** a, int d) { (*a)->detach = d; return SCE_OK; }
HLE("scePthreadAttrSetdetachstate", scePthreadAttrSetdetachstate)
static int32_t scePthreadAttrSetinheritsched(ThreadAttr**, int) { return SCE_OK; }
HLE("scePthreadAttrSetinheritsched", scePthreadAttrSetinheritsched)
static int32_t scePthreadAttrSetschedpolicy(ThreadAttr** a, int p) { (*a)->policy = p; return SCE_OK; }
HLE("scePthreadAttrSetschedpolicy", scePthreadAttrSetschedpolicy)
static int32_t scePthreadAttrSetschedparam(ThreadAttr** a, const int* prio) { (*a)->prio = *prio; return SCE_OK; }
HLE("scePthreadAttrSetschedparam", scePthreadAttrSetschedparam)
static int32_t scePthreadAttrGetschedparam(ThreadAttr** a, int* prio) { *prio = (*a)->prio; return SCE_OK; }
HLE("scePthreadAttrGetschedparam", scePthreadAttrGetschedparam)
static int32_t scePthreadAttrSetaffinity(ThreadAttr** a, uint64_t m) { (*a)->affinity = m; return SCE_OK; }
HLE("scePthreadAttrSetaffinity", scePthreadAttrSetaffinity)

static int32_t scePthreadCreate(HostThread** out, ThreadAttr** attr, ThreadEntry entry, void* arg, const char* name) {
    ThreadAttr def;
    const ThreadAttr& a = (attr && *attr) ? **attr : def;
    HostThread* slot = nullptr;
    int error = 0;
    HostThread* t = host_thread_create(entry, arg, a.stack, a.detach != 0, a.prio, a.affinity, name, out ? out : &slot, &error);
    return t ? SCE_OK : sce(error);
}
HLE("scePthreadCreate", scePthreadCreate)

static HostThread* scePthreadSelf() { return host_thread_self(); }
HLE("scePthreadSelf", scePthreadSelf)
static HostThread* p_self() { return host_thread_self(); }
HLE("pthread_self", p_self)
static int32_t scePthreadJoin(HostThread* t, void** ret) { return host_result(host_thread_join(t, ret)); }
HLE("scePthreadJoin", scePthreadJoin)
static int32_t scePthreadDetach(HostThread* t) { return host_result(host_thread_detach(t)); }
HLE("scePthreadDetach", scePthreadDetach)
[[noreturn]] static void scePthreadExit(void* v) { host_thread_exit(v); }
HLE("scePthreadExit", scePthreadExit)
static int scePthreadEqual(HostThread* a, HostThread* b) { return a == b; }
HLE("scePthreadEqual", scePthreadEqual)
static int32_t scePthreadYield() { host_thread_yield(); return SCE_OK; }
HLE("scePthreadYield", scePthreadYield)
static int ps4_sched_yield() { host_thread_yield(); return 0; }
HLE("sched_yield", ps4_sched_yield)
static HostThread* or_self(HostThread* t) { return t ? t : host_thread_self(); }
static int32_t scePthreadGetprio(HostThread* t, int* p) { if (p) *p = host_thread_priority(or_self(t)); return SCE_OK; }
HLE("scePthreadGetprio", scePthreadGetprio)
static int32_t scePthreadSetprio(HostThread* t, int p) { host_thread_set_priority(or_self(t), p); return SCE_OK; }
HLE("scePthreadSetprio", scePthreadSetprio)
static int32_t scePthreadGetschedparam(HostThread* t, int* pol, int* prio) {
    if (pol) *pol = 1;
    if (prio) *prio = host_thread_priority(or_self(t));
    return SCE_OK;
}
HLE("scePthreadGetschedparam", scePthreadGetschedparam)
static int32_t scePthreadSetschedparam(HostThread* t, int, const int* prio) {
    if (prio) host_thread_set_priority(or_self(t), *prio);
    return SCE_OK;
}
HLE("scePthreadSetschedparam", scePthreadSetschedparam)
static int p_setschedparam(HostThread*, int, const int*) { return 0; }
HLE("pthread_setschedparam", p_setschedparam)
static int32_t scePthreadGetaffinity(HostThread* t, uint64_t* m) { if (m) *m = host_thread_affinity(or_self(t)); return SCE_OK; }
HLE("scePthreadGetaffinity", scePthreadGetaffinity)
static int32_t scePthreadSetaffinity(HostThread* t, uint64_t m) { host_thread_set_affinity(or_self(t), m); return SCE_OK; }
HLE("scePthreadSetaffinity", scePthreadSetaffinity)
static int32_t scePthreadRename(HostThread* t, const char* n) { host_thread_rename(or_self(t), n); return SCE_OK; }
HLE("scePthreadRename", scePthreadRename)
static int32_t scePthreadCancel(HostThread* t) { return host_result(host_thread_cancel(t)); }
HLE("scePthreadCancel", scePthreadCancel)

// ------------------------------------------------------------------ keys / once
// Destructors are game functions (System V); the host calls them through one small host
// function per key that knows which game function to call.
using GuestDtor = D1_SYSV void (*)(void*);
static constexpr size_t kMaxKeys = 512;

// Experimental coherent key cohort. One host key provides the thread-exit
// notification; all individual guest key identities and values are native.
using NativeKeys = pc_threads::Keys<GuestDtor, kMaxKeys>;
static NativeKeys& native_keys() {
    static auto* keys = new NativeKeys; // outlives guest thread teardown
    return *keys;
}
static pthread_once_t g_native_key_once = PTHREAD_ONCE_INIT;
static pthread_key_t g_native_key;
static int g_native_key_error = 0;
static bool native_keys_enabled() {
    static const bool enabled = [] {
        const char* env = std::getenv("D1_PC_PTHREAD_KEYS");
        return env && std::atoi(env) != 0;
    }();
    return enabled;
}
static void native_key_exit(void* opaque) {
    auto* values = static_cast<NativeKeys::Values*>(opaque);
    // POSIX clears the host key before invoking this callback. Re-publish
    // the same state so a guest destructor can call Getspecific/Setspecific.
    if (pthread_setspecific(g_native_key, values) != 0) {
        log("native keys: failed to restore thread-exit state");
        delete values;
        return;
    }
    native_keys().drain(*values, [](GuestDtor dtor, void* value) {
        d1_call_guest(reinterpret_cast<const void*>(dtor), reinterpret_cast<uint64_t>(value), 0, 0);
    });
    if (pthread_setspecific(g_native_key, nullptr) == 0) delete values;
    else log("native keys: failed to clear thread-exit state");
}
static void native_key_initialize() {
    g_native_key_error = pthread_key_create(&g_native_key, native_key_exit);
}
static int native_key_ready() {
    const int status = pthread_once(&g_native_key_once, native_key_initialize);
    return status ? status : g_native_key_error;
}

static GuestDtor g_key_dtors[kMaxKeys];
template <size_t K> static void key_dtor(void* v) { if (g_key_dtors[K]) g_key_dtors[K](v); }
template <size_t... K> static constexpr auto make_key_dtors(std::index_sequence<K...>) {
    return std::array<void (*)(void*), sizeof...(K)>{&key_dtor<K>...};
}
static constexpr auto kKeyDtors = make_key_dtors(std::make_index_sequence<kMaxKeys>{});

// Guest key K is backed by host key g_host_keys[K], created with key_dtor<K>.
static pthread_key_t g_host_keys[kMaxKeys];
static std::atomic<bool> g_key_used[kMaxKeys];
static int32_t scePthreadKeyCreate(uint32_t* key, GuestDtor dtor) {
    if (native_keys_enabled()) {
        if (!key) return sce_err(22);
        const int status = native_key_ready();
        if (status) return sce(status);
        return native_keys().create(*key,dtor) ? SCE_OK : sce_err(35);
    }
    for (size_t k = 0; k < kMaxKeys; ++k) {
        bool expected = false;
        if (!g_key_used[k].compare_exchange_strong(expected, true)) continue;
        g_key_dtors[k] = dtor;
        int r = pthread_key_create(&g_host_keys[k], dtor ? kKeyDtors[k] : nullptr);
        if (r) { g_key_used[k] = false; return sce(r); }
        *key = uint32_t(k);
        return SCE_OK;
    }
    return sce_err(35);  // EAGAIN: out of keys
}
HLE("scePthreadKeyCreate", scePthreadKeyCreate)
static int32_t scePthreadKeyDelete(uint32_t k) {
    if (native_keys_enabled()) return native_keys().erase(k) ? SCE_OK : sce_err(22);
    if (k >= kMaxKeys || !g_key_used[k]) return sce_err(22);
    pthread_key_delete(g_host_keys[k]);
    g_key_dtors[k] = nullptr;
    g_key_used[k] = false;
    return SCE_OK;
}
HLE("scePthreadKeyDelete", scePthreadKeyDelete)
static void* scePthreadGetspecific(uint32_t k) {
    if (native_keys_enabled()) {
        if (native_key_ready()) return nullptr;
        auto* values = static_cast<NativeKeys::Values*>(pthread_getspecific(g_native_key));
        return values ? native_keys().get(*values,k) : nullptr;
    }
    return k < kMaxKeys && g_key_used[k] ? pthread_getspecific(g_host_keys[k]) : nullptr;
}
HLE("scePthreadGetspecific", scePthreadGetspecific)
static int32_t scePthreadSetspecific(uint32_t k, const void* v) {
    if (native_keys_enabled()) {
        const int status = native_key_ready();
        if (status) return sce(status);
        auto* values = static_cast<NativeKeys::Values*>(pthread_getspecific(g_native_key));
        if (!values) {
            values = new (std::nothrow) NativeKeys::Values;
            if (!values) return sce_err(12);
            const int err = pthread_setspecific(g_native_key,values);
            if (err) { delete values; return sce(err); }
        }
        return native_keys().set(*values,k,const_cast<void*>(v)) ? SCE_OK : sce_err(22);
    }
    if (k >= kMaxKeys || !g_key_used[k]) return sce_err(22);
    return sce(pthread_setspecific(g_host_keys[k], v));
}
HLE("scePthreadSetspecific", scePthreadSetspecific)

struct Once { std::atomic<int32_t> state; int32_t pad; void* mutex; };
static int32_t scePthreadOnce(Once* o, D1_SYSV void (*fn)()) {
    static std::recursive_mutex mu;
    if (o->state.load() == 2) return SCE_OK;
    std::lock_guard lk(mu);
    if (o->state.load() != 2) {
        o->state = 1;
        fn();
        o->state = 2;
    }
    return SCE_OK;
}
HLE("scePthreadOnce", scePthreadOnce)

// ------------------------------------------------------------------ semaphores, event flags
// The console API over the PC's semaphores and event flags (host_sync.h): a SceKernelSema is a HostSemaphore,
// a SceKernelEventFlag a HostEventFlag. PS4 semantics (libkernel): waiting for more than the maximum is
// EINVAL; a timed wait writes the remaining time back (0 on timeout, ETIMEDOUT); signalling past the maximum
// fails with EINVAL and leaves the count unchanged; a delete while a thread waits is EBUSY.
static int32_t sceKernelCreateSema(HostSemaphore** out, const char* name, uint32_t, int init, int max, void*) {
    *out = host_semaphore_create(init, max, name);
    return SCE_OK;
}
HLE("sceKernelCreateSema", sceKernelCreateSema)
static int32_t sceKernelDeleteSema(HostSemaphore* s) { return host_result(host_semaphore_destroy(s)); }
HLE("sceKernelDeleteSema", sceKernelDeleteSema)
static int32_t sceKernelWaitSema(HostSemaphore* s, int need, uint32_t* timeout_us) { return host_result(host_semaphore_wait(s, need, timeout_us)); }
HLE("sceKernelWaitSema", sceKernelWaitSema)
static int32_t sceKernelSignalSema(HostSemaphore* s, int n) { return host_result(host_semaphore_signal(s, n)); }
HLE("sceKernelSignalSema", sceKernelSignalSema)

static int32_t sceKernelCreateEventFlag(HostEventFlag** out, const char* name, uint32_t, uint64_t init, void*) {
    *out = host_event_create(init, name);
    return SCE_OK;
}
HLE("sceKernelCreateEventFlag", sceKernelCreateEventFlag)
static int32_t sceKernelDeleteEventFlag(HostEventFlag* e) { return host_result(host_event_destroy(e)); }
HLE("sceKernelDeleteEventFlag", sceKernelDeleteEventFlag)
static int32_t sceKernelSetEventFlag(HostEventFlag* e, uint64_t bits) { host_event_set(e, bits); return SCE_OK; }
HLE("sceKernelSetEventFlag", sceKernelSetEventFlag)
static int32_t sceKernelClearEventFlag(HostEventFlag* e, uint64_t bits) { host_event_clear(e, bits); return SCE_OK; }
HLE("sceKernelClearEventFlag", sceKernelClearEventFlag)
// mode: 0x01 AND, 0x02 OR, 0x10 clear all, 0x20 clear matched (host_sync.h's values are the console's)
static int32_t sceKernelWaitEventFlag(HostEventFlag* e, uint64_t want, uint32_t mode, uint64_t* result, uint32_t* timeout_us) {
    return host_result(host_event_wait(e, want, mode, result, timeout_us));
}
HLE("sceKernelWaitEventFlag", sceKernelWaitEventFlag)
static int32_t sceKernelPollEventFlag(HostEventFlag* e, uint64_t want, uint32_t mode, uint64_t* result) {
    return host_result(host_event_poll(e, want, mode, result));
}
HLE("sceKernelPollEventFlag", sceKernelPollEventFlag)

}  // namespace d1
