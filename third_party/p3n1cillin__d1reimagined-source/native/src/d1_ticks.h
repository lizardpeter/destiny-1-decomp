// SPDX-License-Identifier: GPL-2.0-or-later
// d1native: a tick counter (Windows' QueryPerformanceCounter) as a timespec.
#pragma once
#include <time.h>

// Whole seconds first: ticks * 1e9 would overflow 64 bits after half an hour at 10 MHz.
static inline void d1_ticks_to_ts(unsigned long long ticks, unsigned long long freq, struct timespec* ts) {
    ts->tv_sec = (time_t)(ticks / freq);
    ts->tv_nsec = (long)(ticks % freq * 1000000000ull / freq);
}
