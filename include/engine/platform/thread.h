#pragma once
// The engine's platform threading (names made up, records/names.tsv): semaphores (000f51c0..000f5280), events
// (000f5a80..000f5c00) and threads (000f7680..000f7e70), each a thin wrapper over the console's libkernel in
// the console build. The engine keeps their handles in its own objects, laid out here.
#include <cstddef>
#include <cstdint>

#include "d1/image.h"

namespace d1::engine {

// An event: a one-bit flag waited on with auto-reset (manual 0: the wait clears it) or manual reset.
struct PlatformEvent {
    uint64_t handle;  // +0x00 the flag
    uint8_t manual;   // +0x08
    uint8_t unknown_9[7];
};
static_assert(sizeof(PlatformEvent) == 0x10);

using ThreadMain = D1_GAME_ABI int32_t (*)(void* arg);
// A thread: started at thread_entry, which waits on `start` (signalled at once unless created suspended,
// else by thread_resume) and then runs entry(arg).
struct PlatformThread {
    uint64_t handle;  // +0x00 the thread
    uint64_t start;   // +0x08 a semaphore (count 0, maximum 1)
    ThreadMain entry; // +0x10
    void* arg;        // +0x18
    uint8_t joined;   // +0x20
    uint8_t unknown_21[7];
};
static_assert(sizeof(PlatformThread) == 0x28 && offsetof(PlatformThread, joined) == 0x20);

// the console API's thread priority for each of the engine's levels (0x15b6070)
constexpr uint64_t kPriorityTable = 0x015b6070;
// the record of a thread the engine did not start (thread_current), and the thread-local slot's offset
constexpr uint64_t kOutsideThread = 0x018dac80;
constexpr uint64_t kCurrentThreadTls = 0x01a1f248;
constexpr uint64_t kSemaphoreName = 0x0160f5de;  // "unknown"
constexpr uint64_t kEventName = 0x01616f7a;      // "OrbisEvent"
constexpr uint64_t kThreadName = 0x01616fa7;     // a thread's name when none is given

// 000f51c0: a semaphore holding `initial` of at most `max`; its handle.
D1_GAME_ABI uint64_t semaphore_create(int32_t initial, int32_t max);
D1_GAME_ABI bool semaphore_destroy(uint64_t semaphore);         // 000f5210
D1_GAME_ABI bool semaphore_signal(uint64_t semaphore);          // 000f5220: one unit
D1_GAME_ABI bool semaphore_wait(uint64_t semaphore);            // 000f5240: one unit, however long
D1_GAME_ABI bool semaphore_wait_ms(uint64_t semaphore, int32_t ms);  // 000f5280: true when it got one

D1_GAME_ABI PlatformEvent* event_create(bool manual, bool initial);  // 000f5a80
D1_GAME_ABI void event_destroy(PlatformEvent* e);                    // 000f5ad0
D1_GAME_ABI void event_wait(PlatformEvent* e);                       // 000f5b00
// 000f5b60: -1 waits however long (true); 0 or less does not wait (false); more waits up to ms and gives
// false either way (B0222).
D1_GAME_ABI bool event_wait_ms(PlatformEvent* e, int32_t ms);
D1_GAME_ABI void event_set(PlatformEvent* e);    // 000f5be0
D1_GAME_ABI void event_reset(PlatformEvent* e);  // 000f5c00

D1_GAME_ABI bool thread_yield();               // 000f7680 (true)
D1_GAME_ABI void thread_sleep_ms(int32_t ms);  // 000f7690
// 000f7b90: the thread whose handle is at `handle` set to the engine's priority level
D1_GAME_ABI void thread_set_priority(const uint64_t* handle, uint32_t level);
D1_GAME_ABI PlatformThread* thread_current();  // 000f7bd0 (the outside record for a thread it did not start)
D1_GAME_ABI int64_t thread_current_id();       // 000f7c30: the OS's id of the calling thread
D1_GAME_ABI void thread_entry(PlatformThread* t);  // 000f7c50
// 000f7c90: entry(arg) on a new thread named `name` (or kThreadName) with 2 * half_stack bytes of stack
// (256 KiB when 0) at priority 700; started at once unless `suspended`; the thread's handle in *handle_out.
D1_GAME_ABI PlatformThread* thread_create(ThreadMain entry, void* arg, int32_t suspended, uint64_t unused,
                                          const char* name, int32_t half_stack, uint64_t* handle_out);
D1_GAME_ABI int32_t thread_resume(PlatformThread* t);  // 000f7db0: 0 when started
D1_GAME_ABI void thread_destroy(PlatformThread* t);    // 000f7dc0: joined unless it was, then freed
D1_GAME_ABI void thread_join(PlatformThread* t);       // 000f7df0
D1_GAME_ABI bool thread_join_checked(PlatformThread* t);  // 000f7e10 (true)
D1_GAME_ABI void thread_set_name(const char* name);    // 000f7e40: the calling thread's
// 000f7e70: the thread whose handle is at `handle` kept to a core (7: cores 4-5, 8: cores 0-5)
D1_GAME_ABI void thread_set_core(const uint64_t* handle, int32_t core);

}  // namespace d1::engine
