// The locks that middleware compiled into the executable takes by the console's names: Wwise's and Havok's lock and unlock are
// inlined in some 300 functions (docs/native-platform-inventory.md, Threads). A slot holds the PC's own lock (host_sync.h,
// host_condition.h), the same object the overridden functions of these libraries use. Nothing else of the console's
// thread library is left.
#include "hle.h"
#include "host_condition.h"
#include "host_sync.h"

namespace d1 {

static int32_t sce(int r) { return r ? sce_err(to_ps4_errno(r)) : SCE_OK; }

// ------------------------------------------------------------------ mutex
struct MutexAttr { int type = 1; int protocol = 0; };
// A ScePthreadMutex is a HostMutex (host_sync.h): the console types 1 error-checking, 2 recursive, 3 plain,
// 4 adaptive (plain).
using Mutex = HostMutex;
static HostMutexKind mutex_kind(int t) { return t == 2 ? kMutexRecursive : (t == 3 || t == 4) ? kMutexPlain : kMutexChecked; }
static Mutex* make_mutex(int type, const char* name) { return host_mutex_create(mutex_kind(type), name); }
static Mutex* get_mutex(Mutex** p) { return host_mutex_at(p); }

static int32_t scePthreadMutexattrInit(MutexAttr** a) { *a = new MutexAttr; return SCE_OK; }
HLE("scePthreadMutexattrInit", scePthreadMutexattrInit)
static int32_t scePthreadMutexattrDestroy(MutexAttr** a) { delete *a; *a = nullptr; return SCE_OK; }
HLE("scePthreadMutexattrDestroy", scePthreadMutexattrDestroy)
static int32_t scePthreadMutexattrSettype(MutexAttr** a, int t) { (*a)->type = t; return SCE_OK; }
HLE("scePthreadMutexattrSettype", scePthreadMutexattrSettype)

static int32_t scePthreadMutexInit(Mutex** m, MutexAttr** a, const char* name) {
    *m = make_mutex(a && *a ? (*a)->type : 1, name);
    return SCE_OK;
}
HLE("scePthreadMutexInit", scePthreadMutexInit)
static int32_t scePthreadMutexDestroy(Mutex** m) {
    host_mutex_destroy(m);
    return SCE_OK;
}
HLE("scePthreadMutexDestroy", scePthreadMutexDestroy)
static int32_t scePthreadMutexLock(Mutex** m) { return sce(host_mutex_lock(get_mutex(m))); }
HLE("scePthreadMutexLock", scePthreadMutexLock)
static int32_t scePthreadMutexUnlock(Mutex** m) { return sce(host_mutex_unlock(get_mutex(m))); }
HLE("scePthreadMutexUnlock", scePthreadMutexUnlock)

// POSIX flavours return errno values
static int px(int r) { return r ? to_ps4_errno(r) : 0; }
static int p_mutex_init(Mutex** m, MutexAttr** a) { *m = make_mutex(a && *a ? (*a)->type : 1, nullptr); return 0; }
HLE("pthread_mutex_init", p_mutex_init)
static int p_mutex_destroy(Mutex** m) { scePthreadMutexDestroy(m); return 0; }
HLE("pthread_mutex_destroy", p_mutex_destroy)
static int p_mutex_lock(Mutex** m) { return px(host_mutex_lock(get_mutex(m))); }
HLE("pthread_mutex_lock", p_mutex_lock)
static int p_mutex_trylock(Mutex** m) { return px(host_mutex_trylock(get_mutex(m))); }
HLE("pthread_mutex_trylock", p_mutex_trylock)
static int p_mutex_unlock(Mutex** m) { return px(host_mutex_unlock(get_mutex(m))); }
HLE("pthread_mutex_unlock", p_mutex_unlock)

// ------------------------------------------------------------------ condition variables
// A ScePthreadCond is a HostCondition (host_condition.h).
using Cond = HostCondition;
static Cond* get_cond(Cond** p) { return host_condition_at(p); }
static int32_t scePthreadCondInit(Cond** c, void**, const char*) { *c = host_condition_create(); return SCE_OK; }
HLE("scePthreadCondInit", scePthreadCondInit)
static int32_t scePthreadCondDestroy(Cond** c) { host_condition_destroy(c); return SCE_OK; }
HLE("scePthreadCondDestroy", scePthreadCondDestroy)
static int32_t scePthreadCondBroadcast(Cond** c) { return sce(host_condition_broadcast(get_cond(c))); }
HLE("scePthreadCondBroadcast", scePthreadCondBroadcast)

}  // namespace d1
