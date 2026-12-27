// SPDX-License-Identifier: GPL-2.0-or-later
// d1native: the game's struct timespec, struct timeval and struct tm.
#pragma once
#include <sys/time.h>
#include <time.h>

// Both are two 64-bit numbers on the PS4 (and on Linux). Windows' second one has 32 bits, its timeval's first one too: written straight
// into the game's memory, half of the value stays whatever was there before.
typedef struct { long long sec, frac; } GTime;

static inline void guest_ts(GTime* g, struct timespec t) { g->sec = t.tv_sec; g->frac = t.tv_nsec; }
static inline void guest_tv(GTime* g, struct timeval t) { g->sec = t.tv_sec; g->frac = t.tv_usec; }
static inline struct timeval host_tv(const GTime* g) { return (struct timeval){.tv_sec = g->sec, .tv_usec = g->frac}; }
// Winsock counts whole milliseconds and reads 0 as "no limit" (a socket's timeout) or "don't wait" (a poll): rounded up, at most INT_MAX.
static inline int tv_ms(struct timeval t) {
    long long ms = t.tv_sec * 1000ll + (t.tv_usec + 999) / 1000;
    return ms > 0x7fffffff ? 0x7fffffff : (int)ms;
}

// The game's struct tm ends with the offset from UTC and the zone's name, as glibc's does; Windows' has neither.
typedef union {
    struct tm t;
    struct { int f[9]; long long gmtoff; const char* zone; } g;
} GTm;
_Static_assert(sizeof(GTm) == 56, "the PS4's struct tm");
static inline GTm* guest_tm(GTm* g, const struct tm* t, long long at) {
    if (!t) return NULL;
    g->t = *t;
#ifdef _WIN32
    struct tm c = *t;
    g->g.gmtoff = _mkgmtime64(&c) - at;
    g->g.zone = "";
#endif
    return g;
}
