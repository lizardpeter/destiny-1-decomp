// CRIWARE's threading (the movie player, CRI Movie): its critical section, its event (a condition variable, a mutex and a
// flag) and its thread. The movie decoder makes five "CriDelegate" threads (00e6cf00, 00ffdf60), each with one such event
// that only it waits on. On the PC (P0118) they are the PC's. CRI builds each object in memory it is given, at the next
// multiple of 8. Names are made up after CRI's own (records/names.tsv).
#pragma once
#include <cstddef>
#include <cstdint>

#include "d1/image.h"

namespace d1::cri {

struct Mutex {
    uint64_t handle;
};
struct Event {
    uint64_t condition;  // (on the PC: the PC's event)
    uint64_t mutex;
    int32_t set;         // +0x10 cleared by the thread that waited
    uint32_t pad_14;
};
static_assert(sizeof(Event) == 0x18);
using ThreadMain = D1_GAME_ABI void (*)(void*);
struct Thread {
    uint64_t handle;
    ThreadMain main;  // +0x08
    void* argument;   // +0x10
};
static_assert(sizeof(Thread) == 0x18);
struct ThreadConfig {
    uint64_t cores;    // +0x00 a mask, 0: any
    int32_t priority;  // +0x08 0x100 (the highest) to 0x2ff, 0: its maker's
    uint32_t pad_c;
};

constexpr uint64_t kThreadStart = 0x00ffe910;  // where each starts: main(argument), result 0

D1_GAME_ABI Mutex* mutex_create(void* room, int32_t bytes);  // 00e59150: recursive; null on failure
D1_GAME_ABI void mutex_destroy(Mutex* m);                    // 00e59260
D1_GAME_ABI void mutex_lock(Mutex* m);                       // 00e592a0
D1_GAME_ABI void mutex_unlock(Mutex* m);                     // 00e592d0

D1_GAME_ABI Event* event_create(void* room, int32_t bytes);  // 00ffe380: not set; null on failure
D1_GAME_ABI void event_destroy(Event* e);                    // 00ffe420
D1_GAME_ABI void event_wait(Event* e);                       // 00ffe480
D1_GAME_ABI void event_set(Event* e);                        // 00ffe500

// 00ffe590: null on failure; stack 0 is 16 KB, name null "CriThread", config null what its maker has
D1_GAME_ABI Thread* thread_create(void* room, int32_t bytes, int32_t stack, ThreadMain main, void* argument, const char* name, const ThreadConfig* config);
D1_GAME_ABI void thread_destroy(Thread* t);                       // 00ffe7b0: waits for its end
D1_GAME_ABI void thread_set_priority(Thread* t, int32_t priority);  // 00ffe820
D1_GAME_ABI int32_t thread_priority(Thread* t);                   // 00ffe860: -1 on failure
D1_GAME_ABI bool thread_set_cores(Thread* t, uint64_t cores);     // 00ffe8c0

inline bool good_priority(int32_t p) { return uint32_t(p) - 0x100u < 0x200u; }

}  // namespace d1::cri
