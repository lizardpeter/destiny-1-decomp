// SPDX-License-Identifier: GPL-2.0-or-later
// Tick counts the game keeps in one byte (build 56578): the grenade action counts its throw, and the
// moments in it, in ticks of the engine's clock in signed bytes. At the PS4's 30 ticks a second a byte
// holds 4.2 s; at 144 only 0.88 s, less than a throw takes, so the grenade never left the hand.
// Counted in steps of whole ticks, at most 30 a second, everything fits as it did on PS4.
#pragma once
#include <math.h>
#include <stdint.h>

// ticks in one step: 1 up to 30 a second, 2 at 60, 5 at 144
static inline uint32_t d1_step_ticks(uint32_t rate) { return rate > 30 ? (rate + 29) / 30 : 1; }

// a time in ticks -> in steps; the game's "none" (-1 s / 30, so -1 tick on PS4) stays -1
static inline int32_t d1_ticks_to_steps(int32_t ticks, uint32_t rate) {
    return (int32_t)lroundf((float)ticks / (float)d1_step_ticks(rate));
}

// the steps that end in the last `ticks` ticks of the clock
static inline uint32_t d1_steps_passed(uint32_t clock_tick, uint32_t ticks, uint32_t rate) {
    uint32_t n = d1_step_ticks(rate);
    return clock_tick / n - (clock_tick - ticks) / n;
}
