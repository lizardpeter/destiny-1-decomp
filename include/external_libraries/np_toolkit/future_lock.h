// The lock and the condition variable in the results of Sony's NP Toolkit (its "future" objects). The toolkit never starts
// (P0106), but the engine still has five such objects of its own: one in the store's product look-up (0266d6c0) and four in
// the profile's (0266f410). Static initialisers make them and they are reset and ended with the game. Nothing ever waits
// on them or completes them. Names are made up after the toolkit's messages (records/names.tsv).
#pragma once
#include <cstddef>
#include <cstdint>

#include "d1/image.h"

namespace d1::np_toolkit {

struct Lock {
    const void* table;  // +0x00 01a140a0
    uint64_t mutex;     // +0x08
};
struct Signal {           // the condition variable
    const void* table;    // +0x00 01a13fe0
    uint64_t attributes;  // +0x08
    uint64_t condition;   // +0x10
    Lock lock;            // +0x18
};
static_assert(sizeof(Signal) == 0x28);
struct Future {
    const void* table;
    int32_t state;  // +0x08 0x400 when it is new, -1 while it is awaited, else its result
    uint32_t pad_c;
    Signal signal;  // +0x10
};

enum FutureError : uint32_t {
    kAlreadyMade = 0x80552c00,
    kBusy = 0x80552ce9,
    kTimedOut = 0x80552cec,
    kLockFailed = 0x80552ced,
    kNoLock = 0x80552cf1,
};

D1_GAME_ABI uint32_t signal_create(Signal* s);                    // 00fd7db0
D1_GAME_ABI uint32_t signal_destroy(Signal* s);                   // 00fd7e70
D1_GAME_ABI uint32_t signal_one(Signal* s);                       // 00fd7ec0
D1_GAME_ABI uint32_t signal_all(Signal* s);                       // 00fd7ed0
D1_GAME_ABI uint32_t signal_wait(Signal* s, uint32_t timeout_us);  // 00fd7ee0: 0 waits however long
D1_GAME_ABI void future_wait(Future* f, uint32_t timeout_us);     // 00fd8140: 0 only sleeps 0.1 ms
D1_GAME_ABI uint32_t lock_create(Lock* l, const char* name);      // 00fd82d0
D1_GAME_ABI uint32_t lock_destroy(Lock* l);                       // 00fd8310
D1_GAME_ABI uint32_t lock_take(Lock* l);                          // 00fd8350
D1_GAME_ABI uint32_t lock_leave(Lock* l);                         // 00fd8380
D1_GAME_ABI uint32_t lock_try(Lock* l);                           // 00fd83b0

}  // namespace d1::np_toolkit
