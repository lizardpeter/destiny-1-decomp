// SPDX-FileCopyrightText: Copyright 2026 Project Tiger contributors
// SPDX-License-Identifier: GPL-2.0-or-later
// The engine clock across live frame-rate changes (56578, #1744). The game's elapsed time is ticks
// x the current tick length, so a rate change rescales the past: time of day moves and running
// timers jump. Segments keep what each stretch of ticks really lasted. The same file is in
// project-tiger-source (native/src/d1clock.h) and in the shadPS4 fork (src/core/d1_clock.h), with
// the same site list: keep the two equal.
//
// The game's clock struct: +0x08 tick length (f32 s), +0x0C tick count (s32).
#pragma once
#include <math.h>
#include <stdint.h>

// Rate changes held exactly: 4.5 h of four a second. Past that the oldest half loses every other
// one.
#define D1_CLOCK_SEGS 65536
#define D1_CLOCK_MUL 0x5916E0u       // f32 ticks x tick length
#define D1_CLOCK_MUL_THUNK 0x241190u // jmp 0x5916E0, what another part of the game calls
#define D1_CLOCK_ROUND 0x591C20u     // s32 ticks -> whole seconds
#define D1_CLOCK_ROUND_SITE 0x585ECDu

// Every call (or tail jump) to D1_CLOCK_MUL or its thunk whose ticks end now: now - a stored tick,
// the tick count itself, or a counter the game adds to as ticks pass. Left out: durations from
// data, time remaining to a stored tick and differences of two stored ticks; the phases (ticks
// modulo a period) have their own sites below. Also 0x15B9EE, elapsed, but used beside the
// unconverted difference of two stored ticks at 0x15B9CE: both or neither.
static const uint32_t k_d1clock_since[] = {
    0x14986C, 0x14A1E2, 0x156F16, 0x156F92, 0x159514, 0x1595D4, 0x159694, 0x159754, 0x15BEDD,
    0x15BFAD, 0x15C07D, 0x15DB9F, 0x15E72B, 0x15E820, 0x19AD26, 0x1A06AB, 0x1A37A5, 0x1A3FA0,
    0x1B1F08, 0x1B40B6, 0x3B39E8, 0x3BD664, 0x3BE025, 0x3D0BBC, 0x3D0BEA, 0x3D1F4C, 0x3EC493,
    0x3EC5E5, 0x3EC8CC, 0x3FFD39, 0x40B883, 0x42692D, 0x42698F, 0x4269F1, 0x447CD7, 0x454A99,
    0x45F05A, 0x45FFC3, 0x4CAD4B, 0x4CB040, 0x4CB42F, 0x4F82DC, 0x50DAEC, 0x50DBCA, 0x5BE1B3,
    0x5BE1D7, 0x5BE490, 0x5BE4B8, 0x5FADB3, 0x6013B5, 0x609B89, 0x612635, 0x6142D7, 0x61FEE3,
    0x6289F4, 0x628A66, 0x628B0E, 0x628F32, 0x628FA4, 0x6317D2, 0x631A0E, 0x6499DD, 0x663929,
    0x66D0E8, 0x66D628, 0x6B9E7D, 0x710E18, 0x72B521, 0x73E1FA, 0x741700, 0x741EEA, 0x7CE961,
    0x9165C6, 0xBA8899, 0xBBC5E9, 0xBBC64B,
};
// The same, where the game reads the tick length and multiplies in line. The detour goes on the
// instruction before the multiply: xmm0 holds the ticks there.
static const struct {
    uint32_t va, len;
    uint8_t code[8];
} k_d1clock_inline[] = {
    {0x434C88, 8, {0xC5, 0xFA, 0x10, 0x8D, 0x00, 0xFF, 0xFF, 0xFF}}, // vmovss xmm1, [rbp-0x100]
    {0x46CDD4, 5, {0xC5, 0xFA, 0x10, 0x4D, 0xCC}},                   // vmovss xmm1, [rbp-0x34]
};
// Phases: (ticks modulo period x rate) x tick length, which a new tick length moves.
// The tail call of 0x239230, the sky and light clock (8 h day, 23 callers): xmm0 = ticks.
#define D1_CLOCK_DAY_JMP 0x23925Bu
#define D1_CLOCK_DAY 28800.0
// The frame's global record (0x82F460): the 8 h, 420 s and 1 s phases go to [rbx+0x0C], +0x10 and,
// here, +0x14 from xmm0.
#define D1_CLOCK_FRAME_SITE 0x82F514u
// vmovss [rbx+0x14], xmm0
static const uint8_t k_d1clock_frame_code[5] = {0xC5, 0xFA, 0x11, 0x43, 0x14};
// An effect's saw (0x3D1E50) since its start tick: rax = ticks since, [rbx+0x48] = period s.
#define D1_CLOCK_SAW_SITE 0x3D1EA7u // cdq; idiv r12d; vcvtsi2ss xmm0, xmm0, edx
static const uint8_t k_d1clock_saw_code[8] = {0x99, 0x41, 0xF7, 0xFC, 0xC5, 0xFA, 0x2A, 0xC2};
// A periodic trigger (0x3D01D0), fires at remainder 0: rbx = ticks since, [r14+0x48] = period s.
#define D1_CLOCK_TRIGGER_SITE 0x3D0A6Du // mov eax, ebx; cdq; idiv ecx
static const uint8_t k_d1clock_trigger_code[5] = {0x89, 0xD8, 0x99, 0xF7, 0xF9};
// More triggers at remainder 0 whose divisor is made again from the rate on each run: a new rate
// moves their phase, so they fire twice or skip one. rax holds the tick at each.
// Periodic effect emitters, catching up tick by tick: cdq; idiv ecx; test edx, edx. xmm0 = period x
// rate.
static const uint32_t k_d1clock_emit[] = {0x3EB586, 0x3EECF0, 0x3F0C6F};
static const uint8_t k_d1clock_emit_code[5] = {0x99, 0xF7, 0xF9, 0x85, 0xD2};
// The same loop at 0x3EE4D0. [rbp-0xE0] holds period x rate only until the first emission writes a
// position there; the period in seconds stays at [r12 + r13 + 0x60].
#define D1_CLOCK_EMIT_LOCAL 0x3EE5A2u // cdq; idiv dword [rbp-0xE4]
static const uint8_t k_d1clock_emit_local_code[7] = {0x99, 0xF7, 0xBD, 0x1C, 0xFF, 0xFF, 0xFF};
// 0x651940, [r12+0x3B0] = period s.
#define D1_CLOCK_EVERY_SITE 0x6519D9u // cdq; idiv ebx; mov bl, 1
static const uint8_t k_d1clock_every_code[5] = {0x99, 0xF7, 0xFB, 0xB3, 0x01};
// 0x907D40, one player after another, each every 5 s: rax = tick + the player's share of 5 s.
#define D1_CLOCK_STAGGER_SITE 0x907E31u // cdq; idiv ecx; test edx, edx
#define D1_CLOCK_STAGGER_PERIOD 5.0
// A looping clip of an animation blend (0x523C50): (tick % (frames - 1)) / tick rate is the time
// into it, in seconds, but the clip lasts (frames - 1) / 30 s (0x1C57A0): at another rate the pose
// jumps on a change and at 60 only half of it plays. xmm1 = the remainder, xmm0 = the rate,
// [rbp-0x3C] = frames - 1. The game's own at 30.
#define D1_CLOCK_CLIP_SITE 0x523DD7u // vdivss xmm0, xmm1, xmm0; vmovss xmm1, [rbp-0x40]
static const uint8_t k_d1clock_clip_code[9] = {0xC5, 0xF2, 0x5E, 0xC0, 0xC5,
                                               0xFA, 0x10, 0x4D, 0xC0};
// Every other division of the tick, or by a count made from seconds, is left alone:
//   fixed count from data or stored at the start, so nothing moves: 0x6B65CA 0x6B6867 0x6B6AD7
//     0x6B7544 0x6B770E (n = the lifetime in ticks, kept in the record), 0x6B86BD 0x6B8721
//   a ring slot, tick modulo the history length: 0x614A08
//   a per-run counter against a tick period, the phase can shift once: 0x4465B4
//   a drawn frame count, only while byte 0x2709848 is set (no writer found): 0x82F522
//   not the clock's tick: 0x591C12 (ticks to whole seconds), 0x5946A7 (present pacer, us),
//     0x630BC8 (frames from data), 0x0CB03E (a measured duration)
// Constant divisors and masks are fixed tick counts, continuous in ticks.

typedef struct {
    int32_t tick;
    double sec; // the time at this tick; to the next segment it runs straight
} D1ClockSeg;

typedef struct {
    uint32_t seq;  // odd while a writer is inside; the caller serializes writers
    uint32_t n;    // 0: no rate change since the clock started, so every value is the game's own
    double period; // tick length from the newest segment on
    D1ClockSeg seg[D1_CLOCK_SEGS];
} D1Clock;

// ---- writers. The game's own clock fields change inside the same begin/end. ----
static inline void d1clock_write_begin(D1Clock* c) {
    __atomic_store_n(&c->seq, c->seq + 1, __ATOMIC_RELAXED);
    __atomic_thread_fence(__ATOMIC_RELEASE);
}
static inline void d1clock_write_end(D1Clock* c) {
    __atomic_store_n(&c->seq, c->seq + 1, __ATOMIC_RELEASE);
}

// The game reset the clock or set its tick (a new world, the network's time): its values again.
static inline void d1clock_restart(D1Clock* c) {
    c->n = 0;
}

// The rate changes at tick from old_rate to new_rate ticks a second.
static inline void d1clock_change(D1Clock* c, int32_t tick, uint32_t old_rate, uint32_t new_rate) {
    if (!old_rate || !new_rate) {
        return;
    }
    if (c->n && tick < c->seg[c->n - 1].tick) {
        c->n = 0; // the clock went back on its own
    }
    if (!c->n) {
        if (old_rate == new_rate) {
            return;
        }
        const int32_t from = tick < 0 ? tick : 0;
        c->period = 1.0 / old_rate;
        c->seg[0].tick = from;
        c->seg[0].sec = from * c->period;
        c->n = 1;
    }
    const D1ClockSeg* last = &c->seg[c->n - 1];
    const double period = 1.0 / new_rate;
    if (tick != last->tick) {
        if (period == c->period) {
            return;
        }
        const double sec = last->sec + ((double)tick - last->tick) * c->period;
        if (c->n == D1_CLOCK_SEGS) {
            // Full: every other segment of the oldest half goes. The kept ticks keep their time.
            uint32_t to = 0;
            for (uint32_t i = 0; i < c->n; i += i < D1_CLOCK_SEGS / 2 ? 2 : 1) {
                c->seg[to++] = c->seg[i];
            }
            c->n = to;
        }
        c->seg[c->n].tick = tick;
        c->seg[c->n].sec = sec;
        c->n++;
    }
    c->period = period;
}

// ---- readers: lock-free, called hundreds of times a frame from any thread ----
static inline uint32_t d1clock_read_begin(const D1Clock* c) {
    uint32_t s;
    while ((s = __atomic_load_n(&c->seq, __ATOMIC_ACQUIRE)) & 1) {
    }
    return s;
}
static inline int d1clock_read_retry(const D1Clock* c, uint32_t s) {
    __atomic_thread_fence(__ATOMIC_ACQUIRE);
    return __atomic_load_n(&c->seq, __ATOMIC_RELAXED) != s;
}
static inline float d1clock_period(const volatile void* clk) {
    return *(const volatile float*)((const volatile char*)clk + 0x08);
}
static inline int32_t d1clock_tick(const volatile void* clk) {
    return *(const volatile int32_t*)((const volatile char*)clk + 0x0C);
}
static inline double d1clock_at(const D1Clock* c, uint32_t n, double t) {
    uint32_t i = 0, end = n; // the last segment at or before t, else the first
    while (end - i > 1) {
        const uint32_t mid = i + (end - i) / 2;
        if (t < c->seg[mid].tick) {
            end = mid;
        } else {
            i = mid;
        }
    }
    const D1ClockSeg* s = &c->seg[i];
    const double period =
        i + 1 < n ? (s[1].sec - s->sec) / ((double)s[1].tick - s->tick) : c->period;
    return s->sec + (t - s->tick) * period;
}

// The clock's time in seconds (the game's: tick count x tick length).
static inline float d1clock_now(const D1Clock* c, const volatile void* clk) {
    float r;
    uint32_t s;
    do {
        s = d1clock_read_begin(c);
        uint32_t n = c->n <= D1_CLOCK_SEGS ? c->n : 0;
        int32_t t = d1clock_tick(clk);
        r = n ? (float)d1clock_at(c, n, t) : (float)t * d1clock_period(clk);
    } while (d1clock_read_retry(c, s));
    return r;
}

// Seconds that the last `ticks` ticks lasted. Within the current rate this is the game's own
// product, bit for bit; a negative count is time still to come, at the current rate.
static inline float d1clock_elapsed(const D1Clock* c, const volatile void* clk, float ticks) {
    float r;
    uint32_t s;
    do {
        s = d1clock_read_begin(c);
        uint32_t n = c->n <= D1_CLOCK_SEGS ? c->n : 0;
        r = ticks * d1clock_period(clk);
        if (n && ticks > 0) {
            double to = d1clock_tick(clk), from = to - ticks;
            if (from < c->seg[n - 1].tick)
                r = (float)(d1clock_at(c, n, to) - d1clock_at(c, n, from));
        }
    } while (d1clock_read_retry(c, s));
    return r;
}

// The same time as a count of ticks at the current rate, for code that multiplies or rounds by
// itself.
static inline float d1clock_ticks(const D1Clock* c, const volatile void* clk, float ticks) {
    float sec = d1clock_elapsed(c, clk, ticks), period = d1clock_period(clk);
    return sec == ticks * period || !(period > 0) ? ticks : sec / period;
}

// Seconds between two ticks, when the span crosses a rate change (0: the game's own arithmetic
// holds).
static inline int d1clock_span(const D1Clock* c, int32_t from, int32_t to, double* sec) {
    int crosses;
    uint32_t s;
    do {
        s = d1clock_read_begin(c);
        uint32_t n = c->n <= D1_CLOCK_SEGS ? c->n : 0;
        crosses = n && (from < c->seg[n - 1].tick || to < c->seg[n - 1].tick);
        if (crosses)
            *sec = d1clock_at(c, n, to) - d1clock_at(c, n, from);
    } while (d1clock_read_retry(c, s));
    return crosses;
}

// The clock's time modulo `period` seconds; `own`, the game's value, without a rate change.
static inline float d1clock_phase(const D1Clock* c, const volatile void* clk, double period,
                                  float own) {
    float r;
    uint32_t s;
    do {
        s = d1clock_read_begin(c);
        uint32_t n = c->n <= D1_CLOCK_SEGS ? c->n : 0;
        r = n ? (float)fmod(d1clock_at(c, n, d1clock_tick(clk)), period) : own;
    } while (d1clock_read_retry(c, s));
    return r;
}

// Ticks since a start, for the game's (since % (period x rate)): across a rate change, the count
// whose remainder is where the elapsed seconds are in the period.
static inline int32_t d1clock_saw(const D1Clock* c, const volatile void* clk, int32_t since,
                                  float period) {
    const int32_t t = d1clock_tick(clk);
    double sec;
    if (!(period > 0) || !d1clock_span(c, t - since, t, &sec)) {
        return since;
    }
    return (int32_t)lround(fmod(sec, period) / d1clock_period(clk));
}

// Whole periods in sec. The tolerance keeps a tick that lies on a boundary on its upper side
// through rounding (of the sum, and of a float period), so the next tick doesn't pass it again.
static inline double d1clock_periods(double sec, double period) {
    return floor(sec / period * (1 + 1e-7) + 1e-6);
}

// For code that fires when the game's dividend `own` leaves remainder 0, counting from tick `from`
// to tick `at`: across a rate change, 0 on the one tick that passes each whole period of elapsed
// time (plus `offset` s), else 1. Without one, `own`.
static inline int32_t d1clock_trigger(const D1Clock* c, int32_t own, int32_t from, int32_t at,
                                      double period, double offset) {
    double sec, before;
    if (!(period > 0) || at <= from || !d1clock_span(c, from, at, &sec) ||
        !d1clock_span(c, from, at - 1, &before)) {
        return own;
    }
    return d1clock_periods(sec + offset, period) == d1clock_periods(before + offset, period);
}

// The remainder that puts a clip of `frames` thirtieths of a second where the elapsed time is in
// it, for the game's division by `rate` ticks a second.
static inline float d1clock_clip(const D1Clock* c, const volatile void* clk, int32_t frames,
                                 float rate) {
    const uint32_t ticks_a_second = *(const volatile uint32_t*)((const volatile char*)clk + 0x04);
    double at = 0; // in thirtieths; one division, so a whole number of them stays whole
    uint32_t s;
    if (frames <= 0 || !ticks_a_second) {
        return 0;
    }
    do {
        s = d1clock_read_begin(c);
        uint32_t n = c->n <= D1_CLOCK_SEGS ? c->n : 0;
        const int32_t t = d1clock_tick(clk);
        at = n ? d1clock_at(c, n, t) * 30 : (double)t * 30 / ticks_a_second;
    } while (d1clock_read_retry(c, s));
    return (float)(fmod(at, frames) / 30 * rate);
}
