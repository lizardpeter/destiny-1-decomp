#pragma once
// The CPU's time-stamp counter as the game's timebase, shared by os_posix.cpp and os_win.cpp.
//
// The executable reads the counter itself: hundreds of inline RDTSC / RDTSCP sites (scope timers, the
// middleware's clocks, Oodle's at 012899b0 converted with sceKernelGetTscFrequency at 01275930). So the
// counter every caller is given must be the one those instructions read, and its frequency must be that
// counter's. An OS clock with its own frequency (CLOCK_MONOTONIC, QueryPerformanceCounter) would disagree
// with every inline site.
//
// The frequency: CPUID leaf 0x15 gives it exactly when the CPU reports its crystal (TSC = crystal *
// numerator / denominator). Otherwise it is measured once against the OS's monotonic clock: counter reads
// bracketing each clock read (the tightest of several kept), 100 ms apart, an error of about 1e-6.
// The counter is invariant (constant rate in every power state, CPUID 0x80000007 EDX bit 8) on every
// x86-64 CPU this runs on; one that is not is reported.

#include <cpuid.h>
#include <cstdint>
#include <cstdio>
#include <x86intrin.h>

namespace d1::os::tsc {

inline uint64_t ticks() { return __rdtsc(); }

inline uint64_t from_cpuid() {
    unsigned a = 0, b = 0, c = 0, d = 0;
    if (__get_cpuid_max(0, nullptr) < 0x15) return 0;
    __cpuid(0x15, a, b, c, d);  // a: denominator, b: numerator, c: crystal Hz (0 when not reported)
    if (!a || !b || !c) return 0;
    return uint64_t(c) * b / a;
}

inline bool invariant() {
    unsigned a = 0, b = 0, c = 0, d = 0;
    if (__get_cpuid_max(0x80000000, nullptr) < 0x80000007) return false;
    __cpuid(0x80000007, a, b, c, d);
    return d & (1u << 8);
}

// A (counter, nanoseconds) pair with the counter read on both sides of the clock read, the tightest of 64.
template <class Ns> void sample(Ns ns, uint64_t& tick, uint64_t& at) {
    uint64_t best = ~0ull;
    for (int i = 0; i < 64; ++i) {
        const uint64_t t0 = __rdtsc();
        const uint64_t n = ns();
        const uint64_t t1 = __rdtsc();
        if (t1 - t0 < best) best = t1 - t0, tick = t0 + (t1 - t0) / 2, at = n;
    }
}

// ns: the OS's monotonic clock in nanoseconds; sleep_ms: a sleep.
template <class Ns, class Sleep> uint64_t measure(Ns ns, Sleep sleep_ms) {
    if (!invariant()) std::fprintf(stderr, "os: the CPU's time-stamp counter is not invariant; game time follows its rate\n");
    if (const uint64_t f = from_cpuid()) return f;
    uint64_t t0, n0, t1, n1;
    sample(ns, t0, n0);
    sleep_ms(100);
    sample(ns, t1, n1);
    return uint64_t((unsigned __int128)(t1 - t0) * 1000000000u / (n1 - n0));
}

}  // namespace d1::os::tsc
