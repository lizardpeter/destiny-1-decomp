// Oodle's platform threading (radrtl, orbis_rrThreads.cpp): threads, mutexes, a lock with a broadcast, events, the
// calling thread's record and the clocks. Its decompressor, work manager and file queue are built on these. The engine
// starts Oodle (0006bb90) with no worker and no file thread, and then decompresses on its own threads, so in the game the
// mutexes, the events and the clocks are used and thread_create is not. On the PC (P0113) the library's objects hold the
// PC's own. The file name is the library's (016c4b2c), and so are rrThreadCreate, rrEventCreate and rrEventWaitAndClear;
// the other names are made up (records/names.tsv).
#pragma once
#include <cstddef>
#include <cstdint>

#include "d1/image.h"

namespace d1::oodle {

// What an object keeps of the platform's lies in the object itself, on a 16-byte boundary, found by a pointer.
struct Mutex {
    uint8_t storage[0x78];
    uint64_t* handle;  // +0x78: into the storage
};
static_assert(sizeof(Mutex) == 0x80 && offsetof(Mutex, handle) == 0x78);

struct LockHandles {
    uint64_t mutex;
    uint64_t condition;  // nothing in the executable waits on it
};
// The work manager's lock, let go of with a broadcast.
struct BroadcastLock {
    uint8_t storage[0x78];
    LockHandles* handles;
};
static_assert(sizeof(BroadcastLock) == 0x80 && offsetof(BroadcastLock, handles) == 0x78);

// One bit, which the wait that sees it clears.
struct Event {
    uint64_t handle;
    uint8_t storage[0x30];
    Event* self;  // +0x38: the console's calls reach the handle through it
};
static_assert(sizeof(Event) == 0x40 && offsetof(Event, self) == 0x38);

using ThreadMain = D1_GAME_ABI uint32_t (*)(void* argument);
struct ThreadRecord {
    int64_t number;
    ThreadMain entry;
    void* argument;
    const char* name;
    uint64_t thread;  // +0x20
    uint64_t start;   // +0x28: a semaphore that holds the thread back until thread_start
};
static_assert(sizeof(ThreadRecord) == 0x30 && offsetof(ThreadRecord, thread) == 0x20);
struct Thread {
    uint8_t storage[0xf8];
    ThreadRecord* record;  // +0xf8: into the storage
};
static_assert(sizeof(Thread) == 0x100 && offsetof(Thread, record) == 0xf8);
template <class T>
T* aligned(void* storage) { return reinterpret_cast<T*>((reinterpret_cast<uint64_t>(storage) + 0xf) & ~uint64_t(0xf)); }

constexpr uint64_t kThreadCount = 0x02953148;     // int64: threads created
constexpr uint64_t kSelfKey = 0x01a11ca8;         // int32: the console's key of the calling thread's record, -1: none
constexpr uint64_t kSecondsPerTick = 0x02953140;  // double
constexpr uint64_t kAssertHandler = 0x02f68de0;   // told of a failed assertion; nonzero, or no handler: stop there
constexpr uint64_t kThreadsFile = 0x016c4b2c;     // "v:\devel\projects\oodle\radrtl\orbis\orbis_rrThreads.cpp"
constexpr uint64_t kThreadStartName = 0x016c4b20;  // "threadstart"
constexpr uint64_t kThreadCreateName = 0x016c4b65, kSemaphoreFailed = 0x016c4b74, kCreateFailed = 0x016c4b88;
constexpr uint64_t kMutexName = 0x016c4b99;        // "RAD Mutex"
constexpr uint64_t kEventName = 0x016c4ba3;        // "rrEventCreate"
constexpr uint64_t kEventWaitName = 0x016c4bb1, kPollFailed = 0x016c4bc5;

// The library stops at this wherever a call fails that it does not expect to.
inline void stop() { __asm__ volatile("int $0x41"); }
inline void assertion_failed(int32_t line, uint64_t function, uint64_t message) {
    using Handler = D1_GAME_ABI int32_t (*)(int32_t* ignore, const char* file, int32_t line, const char* function, const char* message);
    const Handler handler = image_global<Handler>(kAssertHandler);
    if (!handler || handler(nullptr, &image_global<const char>(kThreadsFile), line, &image_global<const char>(function),
                            &image_global<const char>(message)) != 0)
        stop();
}

D1_GAME_ABI uint32_t broadcast_lock_init(BroadcastLock* l);  // 01275730: 1 when made
D1_GAME_ABI int32_t broadcast_lock_take(BroadcastLock* l);   // 01275780
D1_GAME_ABI int32_t broadcast_lock_leave(BroadcastLock* l);  // 01275790
D1_GAME_ABI int32_t broadcast_lock_wake(BroadcastLock* l);   // 012757a0: all waiting woken, and left

D1_GAME_ABI void ticks_init();        // 01275930: the seconds of a tick of the CPU's counter
D1_GAME_ABI uint64_t process_time();  // 01275970: microseconds since the start

D1_GAME_ABI void thread_self_init();  // 01275aa0
D1_GAME_ABI Thread* thread_self();    // 01275ad0: null on a thread that is not the library's
// 01275b00: entry(argument) on a new thread at its creator's priority; held back until thread_start if flags & 1. 1 when made.
D1_GAME_ABI uint32_t thread_create(Thread* t, ThreadMain entry, uint32_t stack, void* argument, uint32_t flags, const char* name);
D1_GAME_ABI uint32_t thread_entry(Thread* t);  // 01275d20
D1_GAME_ABI int32_t thread_start(Thread* t);   // 01275d80
// 01275da0: -2..2 set levels, 0x10..0x14 ones relative to its own or its creator's; anything else does nothing. Every one
// ends at the lowest priority, 767 (B0237).
D1_GAME_ABI void thread_set_priority(Thread* t, uint32_t level);
constexpr int32_t kLowestPriority = 0x2ff;
inline bool priority_level(uint32_t level) { return level <= 2 || level >= 0xfffffffe || (level >= 0x10 && level <= 0x14); }
D1_GAME_ABI uint64_t thread_id();  // 01275ef0: the calling thread's
D1_GAME_ABI int32_t yield();       // 01275fa0

D1_GAME_ABI uint32_t mutex_init(Mutex* m);  // 01275f00: one that its holder may take again; 1 when made
D1_GAME_ABI void mutex_lock(Mutex* m);      // 01275f60
D1_GAME_ABI void mutex_unlock(Mutex* m);    // 01275f80

D1_GAME_ABI uint32_t event_init(Event* e);  // 01275fc0: not set; 1 when made
// 01275ff0: 1 when it was set, and it is clear then. Waits up to ms (0: does not wait, -1: however long).
D1_GAME_ABI uint32_t event_wait(Event* e, int32_t ms);
D1_GAME_ABI int32_t event_clear(Event* e);  // 012760a0
D1_GAME_ABI void event_set(Event* e);       // 012760b0

}  // namespace d1::oodle
