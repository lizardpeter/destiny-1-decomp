// The engine's clocks and mutex wrappers (include/engine/platform/clock.h), as the console build does them:
// the console's libkernel time-stamp counter and clock, and its pthread mutexes, through the executable's
// import stubs. B0224: clock_ms's product wraps.
// The file path is a proposal (docs/source-tree.md); the names are made up (records/names.tsv).
#include "engine/platform/clock.h"

namespace d1::engine {
namespace {
template <class F>
F* kernel(uint64_t stub) { return game_function<F>(stub); }
uint64_t kernel_tsc_frequency() { return kernel<D1_GAME_ABI uint64_t()>(0x012aac80)(); }
}  // namespace

D1_GAME_ABI void clock_frequency_init() {
    if (!image_global<uint8_t>(kTscFrequencyReady)) image_global<uint64_t>(kTscFrequency) = kernel_tsc_frequency();
    image_global<uint8_t>(kTscFrequencyReady) = 1;
}
D1_FAITHFUL(00068e50, clock_frequency_init);
D1_GAME_ABI uint64_t clock_ticks() { return kernel<D1_GAME_ABI uint64_t()>(0x012aac90)(); }
D1_FAITHFUL(00068e80, clock_ticks);
D1_GAME_ABI uint64_t clock_frequency() { return kernel_tsc_frequency(); }
D1_FAITHFUL(00069790, clock_frequency);
D1_GAME_ABI uint64_t clock_ms() {
    const uint64_t ticks = game_function<D1_GAME_ABI uint64_t()>(0x00068e80)() * 1000;  // (B0224)
    return ticks / kernel_tsc_frequency();
}
D1_FAITHFUL(000697a0, clock_ms);
D1_GAME_ABI void wall_clock_us(int64_t* out) {
    struct { int64_t sec, nsec; } ts;
    kernel<D1_GAME_ABI int32_t(int32_t, void*)>(0x012aadd0)(0, &ts);  // CLOCK_REALTIME
    *out = ts.sec * 1000000 + ts.nsec / 1000;
}
D1_FAITHFUL(00089bf0, wall_clock_us);
namespace {
struct TimeOfDay { int64_t sec, usec; };
TimeOfDay time_of_day() {
    TimeOfDay t;
    kernel<D1_GAME_ABI int32_t(TimeOfDay*)>(0x012aaca0)(&t);  // sceKernelGettimeofday
    return t;
}
}  // namespace
D1_GAME_ABI int64_t wall_clock_s() { return time_of_day().sec; }
D1_FAITHFUL(000696a0, wall_clock_s);
D1_GAME_ABI uint32_t wall_clock_s32() { return uint32_t(time_of_day().sec); }
D1_FAITHFUL(000696e0, wall_clock_s32);
D1_GAME_ABI int64_t wall_clock_file_time() {
    const TimeOfDay t = time_of_day();
    return t.sec * 10000000 + t.usec * 10 + kFileTimeOf1970;
}
D1_FAITHFUL(00069720, wall_clock_file_time);

D1_GAME_ABI void mutex_create_recursive(uint64_t* slot) {
    uint64_t attr;
    kernel<D1_GAME_ABI int32_t(uint64_t*)>(0x012ab2c0)(&attr);
    kernel<D1_GAME_ABI int32_t(uint64_t*, int32_t)>(0x012ab2d0)(&attr, 2);  // recursive
    kernel<D1_GAME_ABI int32_t(uint64_t*, uint64_t*, const char*)>(0x012ab130)(slot, &attr, nullptr);
    kernel<D1_GAME_ABI int32_t(uint64_t*)>(0x012ab2e0)(&attr);
}
D1_FAITHFUL(000f3030, mutex_create_recursive);
D1_GAME_ABI int32_t mutex_destroy(uint64_t* slot) { return kernel<D1_GAME_ABI int32_t(uint64_t*)>(0x012ab2f0)(slot); }
D1_FAITHFUL(000f30a0, mutex_destroy);
D1_GAME_ABI int32_t mutex_lock(uint64_t* slot) { return kernel<D1_GAME_ABI int32_t(uint64_t*)>(0x012ab110)(slot); }
D1_FAITHFUL(000f30b0, mutex_lock);
D1_GAME_ABI bool mutex_trylock(uint64_t* slot) { return kernel<D1_GAME_ABI int32_t(uint64_t*)>(0x012ab300)(slot) == 0; }
D1_FAITHFUL(000f30c0, mutex_trylock);
D1_GAME_ABI int32_t mutex_unlock(uint64_t* slot) { return kernel<D1_GAME_ABI int32_t(uint64_t*)>(0x012ab120)(slot); }
D1_FAITHFUL(000f30d0, mutex_unlock);
D1_GAME_ABI int32_t global_lock() { return kernel<D1_GAME_ABI int32_t(uint64_t*)>(0x012ab110)(&image_global<uint64_t>(kGlobalMutex)); }
D1_FAITHFUL(000b2a50, global_lock);
D1_GAME_ABI int32_t global_unlock() { return kernel<D1_GAME_ABI int32_t(uint64_t*)>(0x012ab120)(&image_global<uint64_t>(kGlobalMutex)); }
D1_FAITHFUL(000b2a60, global_unlock);

}  // namespace d1::engine
