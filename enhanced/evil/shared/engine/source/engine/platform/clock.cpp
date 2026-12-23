// P0076: the engine's clocks and mutex wrappers on the PC's own: the time-stamp counter is the CPU's
// own with its frequency from CPUID or a bracketed measurement (os.h / os_tsc.h; the timebase the executable's
// inline RDTSC sites, the console API's remaining callers and video out's flip status share), wall-clock time the host's, and a mutex slot holds a HostMutex (host_sync.h;
// the console API's remaining callers lock the same objects). clock_ms no longer wraps (B0224 fixed). Results
// of the mutex calls are 0 or the host's POSIX code, not the console's.
#include "engine/platform/clock.h"

#include "host_sync.h"
#include "os.h"

namespace d1::engine {
namespace {
HostMutex** mutex(uint64_t* slot) { return reinterpret_cast<HostMutex**>(slot); }
}  // namespace

D1_GAME_ABI void clock_frequency_init_enhanced() {
    if (!image_global<uint8_t>(kTscFrequencyReady)) image_global<uint64_t>(kTscFrequency) = os::clock_frequency();
    image_global<uint8_t>(kTscFrequencyReady) = 1;
}
D1_ENHANCED(00068e50, clock_frequency_init_enhanced);
D1_GAME_ABI uint64_t clock_ticks_enhanced() { return os::clock_ticks(); }
D1_ENHANCED(00068e80, clock_ticks_enhanced);
D1_GAME_ABI uint64_t clock_frequency_enhanced() { return os::clock_frequency(); }
D1_ENHANCED(00069790, clock_frequency_enhanced);
D1_GAME_ABI uint64_t clock_ms_enhanced() {
    const uint64_t t = os::clock_ticks(), f = os::clock_frequency();
    return t / f * 1000 + t % f * 1000 / f;  // (B0224 fixed: no product to wrap)
}
D1_ENHANCED(000697a0, clock_ms_enhanced);
D1_GAME_ABI void wall_clock_us_enhanced(int64_t* out) { *out = os::realtime_us(); }
D1_ENHANCED(00089bf0, wall_clock_us_enhanced);
// P0119: the date.
D1_GAME_ABI int64_t wall_clock_s_enhanced() { return os::realtime_us() / 1000000; }
D1_ENHANCED(000696a0, wall_clock_s_enhanced);
D1_GAME_ABI uint32_t wall_clock_s32_enhanced() { return uint32_t(os::realtime_us() / 1000000); }
D1_ENHANCED(000696e0, wall_clock_s32_enhanced);
D1_GAME_ABI int64_t wall_clock_file_time_enhanced() { return os::realtime_us() * 10 + kFileTimeOf1970; }  // (only a crash report's id is made of it)
D1_ENHANCED(00069720, wall_clock_file_time_enhanced);

D1_GAME_ABI void mutex_create_recursive_enhanced(uint64_t* slot) { *mutex(slot) = host_mutex_create(kMutexRecursive, nullptr); }
D1_ENHANCED(000f3030, mutex_create_recursive_enhanced);
D1_GAME_ABI int32_t mutex_destroy_enhanced(uint64_t* slot) {
    host_mutex_destroy(mutex(slot));
    return 0;
}
D1_ENHANCED(000f30a0, mutex_destroy_enhanced);
D1_GAME_ABI int32_t mutex_lock_enhanced(uint64_t* slot) { return host_mutex_lock(host_mutex_at(mutex(slot))); }
D1_ENHANCED(000f30b0, mutex_lock_enhanced);
D1_GAME_ABI bool mutex_trylock_enhanced(uint64_t* slot) { return host_mutex_trylock(host_mutex_at(mutex(slot))) == 0; }
D1_ENHANCED(000f30c0, mutex_trylock_enhanced);
D1_GAME_ABI int32_t mutex_unlock_enhanced(uint64_t* slot) { return host_mutex_unlock(host_mutex_at(mutex(slot))); }
D1_ENHANCED(000f30d0, mutex_unlock_enhanced);
D1_GAME_ABI int32_t global_lock_enhanced() { return mutex_lock_enhanced(&image_global<uint64_t>(kGlobalMutex)); }
D1_ENHANCED(000b2a50, global_lock_enhanced);
D1_GAME_ABI int32_t global_unlock_enhanced() { return mutex_unlock_enhanced(&image_global<uint64_t>(kGlobalMutex)); }
D1_ENHANCED(000b2a60, global_unlock_enhanced);

}  // namespace d1::engine
