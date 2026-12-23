// DemonWare's threading and time: what its bdThread, bdMutex, bdSemaphore and bdStopwatch ask of the platform
// (bdPlatformThread, bdPlatformMutex-ps4.cpp, bdPlatformSemaphore, bdPlatformTiming). Its threads are the look-up of a
// name (01235960) and the worker of its HTTP requests (0122c680, 0009ec20). On the PC (P0117) they are the PC's. Names are
// made up where the game's own messages do not give them (records/names.tsv).
#pragma once
#include <cstddef>
#include <cstdint>

#include "d1/image.h"

namespace d1::demonware {

struct Runnable {  // bdRunnable
    struct Table {
        const void* destroy[2];
        D1_GAME_ABI int32_t (*run)(Runnable*, void* args);  // +0x10
    };
    const Table* table;
};
struct Thread;
struct ThreadRun {  // what a thread is started with
    void* args;     // a copy the thread object owns, or null
    Runnable* runnable;
    Thread* thread;
};
struct Thread {          // bdThread
    Runnable* runnable;  // +0x00
    ThreadRun run;       // +0x08
    uint64_t handle;     // +0x20 the platform's thread
    uint8_t running;     // +0x28 cleared by the thread as it ends
    uint8_t pad_29[3];
    uint32_t stack;      // +0x2c the bytes asked for (0x8000 for every one but the look-up's): the platform's create ignores them
    int32_t priority;    // +0x30 700: ignored too
    uint32_t unknown_34;
};
static_assert(offsetof(Thread, run) == 0x08 && offsetof(Thread, handle) == 0x20 && offsetof(Thread, running) == 0x28 &&
              offsetof(Thread, stack) == 0x2c && sizeof(Thread) == 0x38);

using ThreadStart = D1_GAME_ABI void* (*)(void*);
// 0123f440: start(run) on a new thread, its handle in *handle; whether it started. The rest is not used.
D1_GAME_ABI bool thread_create(ThreadStart start, void* run, uint64_t* handle, int32_t priority, uint32_t stack, uint32_t, uint32_t);
D1_GAME_ABI void thread_join(const uint64_t* handle);  // 0123f480
D1_GAME_ABI void* thread_main(ThreadRun* run);         // 01228e30: where each thread starts; it does not return

D1_GAME_ABI uint64_t mutex_create();         // 0123ea60: a recursive one's handle, 0 if there is none to have
D1_GAME_ABI bool mutex_lock(uint64_t* m);    // 0123eb90
D1_GAME_ABI bool mutex_unlock(uint64_t* m);  // 0123ebf0
D1_GAME_ABI bool mutex_destroy(uint64_t* m);  // 0123ec50

D1_GAME_ABI uint64_t semaphore_create(int32_t initial, int32_t most);  // 012aa440: its handle, or 0
D1_GAME_ABI void semaphore_destroy(const uint64_t* s);                 // 012aa4c0
D1_GAME_ABI void semaphore_signal(const uint64_t* s);                  // 012aa4d0: one unit
D1_GAME_ABI bool semaphore_wait(const uint64_t* s);                    // 012aa4e0: one unit, however long

D1_GAME_ABI uint64_t time_us();           // 0123f750: microseconds since 1970
D1_GAME_ABI uint32_t time_ms();           // 0123f7f0: milliseconds since 1970, the low 32 bits
D1_GAME_ABI void sleep_ms(uint32_t ms);   // 0123f7e0

}  // namespace d1::demonware
