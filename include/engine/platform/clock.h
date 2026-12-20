#pragma once
// The engine's clocks and its own mutex wrappers (names made up, records/names.tsv): the time-stamp counter,
// its frequency and the milliseconds made from them (00068e50, 00068e80, 00069790, 000697a0), wall-clock
// microseconds (00089bf0); a recursive mutex's creation and its lock, try-lock, unlock and destroy
// (000f3030..000f30d0), and the global lock at 01afa148 (000b2a50 / 000b2a60).
#include <cstdint>

#include "d1/image.h"

namespace d1::engine {

constexpr uint64_t kTscFrequency = 0x01a23858;      // the frequency, cached by clock_frequency_init
constexpr uint64_t kTscFrequencyReady = 0x01a23860;
constexpr uint64_t kGlobalMutex = 0x01afa148;       // the slot of the mutex global_lock takes

D1_GAME_ABI void clock_frequency_init();  // 00068e50: the frequency cached once
D1_GAME_ABI uint64_t clock_ticks();       // 00068e80: the time-stamp counter
D1_GAME_ABI uint64_t clock_frequency();   // 00069790: its ticks per second
// 000697a0: milliseconds, ticks * 1000 / frequency (B0224: the product wraps after 2^64 / 1000 ticks)
D1_GAME_ABI uint64_t clock_ms();
D1_GAME_ABI void wall_clock_us(int64_t* out);  // 00089bf0: microseconds since 1970

// a mutex slot in the engine's objects: the console's ScePthreadMutex, the PC's HostMutex
D1_GAME_ABI void mutex_create_recursive(uint64_t* slot);  // 000f3030
D1_GAME_ABI int32_t mutex_destroy(uint64_t* slot);        // 000f30a0
D1_GAME_ABI int32_t mutex_lock(uint64_t* slot);           // 000f30b0
D1_GAME_ABI bool mutex_trylock(uint64_t* slot);           // 000f30c0: true when taken
D1_GAME_ABI int32_t mutex_unlock(uint64_t* slot);         // 000f30d0
D1_GAME_ABI int32_t global_lock();                        // 000b2a50
D1_GAME_ABI int32_t global_unlock();                      // 000b2a60

}  // namespace d1::engine
