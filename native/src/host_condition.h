#pragma once
// The PC's condition variables, held by handle in the engine's own objects like the mutexes of host_sync.h, and
// behind the console API the executable's other callers still import (hle_pthread.cpp: thin shims over the same
// objects). Results are the host's POSIX codes, 0 for success.
#include <cstdint>

#include "host_sync.h"

namespace d1 {

struct HostCondition;
HostCondition* host_condition_create();
// The one a slot in the game's objects holds, made on first use when the slot is 0 (the static initializer).
HostCondition* host_condition_at(HostCondition** slot);
// The slot cleared. The object stays: a thread may still be on its way out of a wait on it.
void host_condition_destroy(HostCondition** slot);
// m let go, woken (or not: test the condition again), m taken again. EPERM at once when the caller doesn't hold an
// error-checking or recursive m.
int host_condition_wait(HostCondition* c, HostMutex* m);
int host_condition_wait_us(HostCondition* c, HostMutex* m, uint32_t us);  // ETIMEDOUT after us
int host_condition_signal(HostCondition* c);
int host_condition_broadcast(HostCondition* c);

}  // namespace d1
