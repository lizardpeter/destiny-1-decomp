#pragma once
// The PC's threads, semaphores and event flags: one implementation, held by handle in the engine's own objects
// (enhanced/.../engine/platform/thread.cpp calls these directly) and behind the console API the executable's
// other callers still import (hle_pthread.cpp: thin shims over the same objects, so a handle passed between
// the two is the same thing). Results are host-neutral: 0, or a HostError.
#include <cstdint>

#include "os.h"

namespace d1 {

enum HostError : int { kHostInvalid = 1, kHostTimedOut = 2, kHostBusy = 3, kHostAgain = 4 };

// ---- semaphores: a count between 0 and its maximum
struct HostSemaphore;
HostSemaphore* host_semaphore_create(int initial, int max, const char* name);
// Freed unless a thread is waiting on it (kHostBusy: then it stays as it is).
int host_semaphore_destroy(HostSemaphore* s);
// n units added; kHostInvalid for n < 1 or past the maximum (the count unchanged).
int host_semaphore_signal(HostSemaphore* s, int n);
// n units added, or as many of them as fit under the maximum (n < 1: none).
void host_semaphore_fill(HostSemaphore* s, int n);
// n units taken, waiting for them: forever (timeout_us null) or up to *timeout_us, the time left written back
// (0 and kHostTimedOut when it runs out); kHostInvalid for n < 1 or past the maximum.
int host_semaphore_wait(HostSemaphore* s, int n, uint32_t* timeout_us);

// ---- event flags: 64 bits, waited on for all (kEventAll) or any (kEventAny) of a pattern
struct HostEventFlag;
enum : uint32_t { kEventAll = 0x01, kEventAny = 0x02, kEventClearAll = 0x10, kEventClearPattern = 0x20 };
HostEventFlag* host_event_create(uint64_t bits, const char* name);
int host_event_destroy(HostEventFlag* e);  // freed unless a thread is waiting (kHostBusy)
void host_event_set(HostEventFlag* e, uint64_t bits);
void host_event_clear(HostEventFlag* e, uint64_t keep);  // bits &= keep
// Waits for the pattern (forever, or up to *timeout_us: 0 and kHostTimedOut when it runs out); *result the
// bits seen; then clears all of them (kEventClearAll) or the pattern (kEventClearPattern).
int host_event_wait(HostEventFlag* e, uint64_t want, uint32_t mode, uint64_t* result, uint32_t* timeout_us);
int host_event_poll(HostEventFlag* e, uint64_t want, uint32_t mode, uint64_t* result);  // kHostBusy: not set

// ---- mutexes. Results are the host's POSIX codes (0, EBUSY, EDEADLK, EPERM, EINVAL).
struct HostMutex;
enum HostMutexKind : int { kMutexChecked, kMutexRecursive, kMutexPlain };
HostMutex* host_mutex_create(HostMutexKind kind, const char* name);
// The mutex a slot in the game's objects holds, made on first use when the slot holds a static initializer
// (the console's: 0 the default kind, 1 adaptive, 2 and 3 others; all below 4). Made once under a lock.
HostMutex* host_mutex_at(HostMutex** slot);
void host_mutex_destroy(HostMutex** slot);  // (a static initializer: nothing to free) the slot cleared
int host_mutex_lock(HostMutex* m);
int host_mutex_trylock(HostMutex* m);
int host_mutex_unlock(HostMutex* m);
void* host_mutex_native(HostMutex* m);  // its pthread_mutex_t, for condition variables

// ---- threads: host threads running the game's code (its thread pointer and static TLS set up)
struct HostThread;
using ThreadEntry = D1_SYSV void* (*)(void*);
// entry(arg) on a new thread with `stack` bytes (at least 256 KiB); priority and affinity are the console's
// numbers, kept for the game to read back (the host schedules). *publish (when given) holds the thread before
// it starts, so the thread can find itself there. 0 (and *publish 0) with *error set when it cannot start.
HostThread* host_thread_create(ThreadEntry entry, void* arg, uint64_t stack, bool detached, int priority,
                               uint64_t affinity, const char* name, HostThread** publish, int* error);
HostThread* host_thread_self();  // the calling thread's (made for threads the game did not start)
HostThread* host_thread_self_named(const char* name);  // the same, named when it is made
int host_thread_join(HostThread* t, void** result);
int host_thread_detach(HostThread* t);
int host_thread_cancel(HostThread* t);
[[noreturn]] void host_thread_exit(void* result);  // back to the thread's start, past the game's frames
void host_thread_rename(HostThread* t, const char* name);
int host_thread_priority(HostThread* t);
void host_thread_set_priority(HostThread* t, int priority);
uint64_t host_thread_affinity(HostThread* t);
void host_thread_set_affinity(HostThread* t, uint64_t mask);
uint32_t host_thread_id();  // the OS's id of the calling thread
void host_thread_yield();

}  // namespace d1
