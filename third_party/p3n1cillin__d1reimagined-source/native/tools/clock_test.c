// SPDX-License-Identifier: GPL-2.0-or-later
// The engine clock across live rate changes (src/d1clock.h): the game's own bits without a change,
// continuity across changes, the capped segment list, and restarts. With D1_EBOOT, every listed site.
#ifdef NDEBUG
#error This standalone regression requires assertions; compile with -UNDEBUG.
#endif
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../src/d1clock.h"

static D1Clock c;
static struct { uint32_t live, rate; float period; int32_t tick; } clk;  // the game's clock struct

static void set_rate(uint32_t n) {
    d1clock_write_begin(&c);
    d1clock_change(&c, clk.tick, clk.rate, n);
    clk.rate = n;
    clk.period = 1.0f / (float)n;
    d1clock_write_end(&c);
}
static void start(uint32_t n, int32_t tick) {  // reset, or set_tick from the network
    d1clock_write_begin(&c);
    d1clock_restart(&c);
    d1clock_write_end(&c);
    clk.rate = n;
    clk.period = 1.0f / (float)n;
    clk.tick = tick;
}
static void run(double seconds) { clk.tick += (int32_t)lround(seconds * clk.rate); }
static int same(float a, float b) { return !memcmp(&a, &b, 4); }
static int near_(double a, double b) { return fabs(a - b) < 0.01; }
static void game_bits(float n) {
    assert(same(d1clock_elapsed(&c, &clk, n), n * clk.period));
    assert(same(d1clock_ticks(&c, &clk, n), n));
}

static void eboot_sites(const char* path) {
    FILE* f = fopen(path, "rb");
    assert(f);
    static uint8_t image[0xBBD000];
    assert(!fseek(f, 0x4000, SEEK_SET) && fread(image, 1, sizeof image, f) == sizeof image);
    fclose(f);
    for (unsigned i = 0; i < sizeof k_d1clock_since / sizeof *k_d1clock_since + 2; i++) {
        unsigned n = sizeof k_d1clock_since / sizeof *k_d1clock_since;
        uint32_t va = i < n ? k_d1clock_since[i] : i == n ? D1_CLOCK_ROUND_SITE : D1_CLOCK_MUL_THUNK;
        int32_t d;
        memcpy(&d, image + va + 1, 4);
        uint32_t to = va + 5 + (uint32_t)d;
        assert(image[va] == 0xE8 || image[va] == 0xE9);
        if (i == n) assert(to == D1_CLOCK_ROUND);
        else assert(to == D1_CLOCK_MUL || (i < n && to == D1_CLOCK_MUL_THUNK));
        if (i && i < n) assert(va > k_d1clock_since[i - 1]);  // sorted, none twice
    }
    for (unsigned i = 0; i < sizeof k_d1clock_inline / sizeof *k_d1clock_inline; i++)
        assert(!memcmp(image + k_d1clock_inline[i].va, k_d1clock_inline[i].code, k_d1clock_inline[i].len));
    int32_t d;
    memcpy(&d, image + D1_CLOCK_DAY_JMP + 1, 4);
    assert(image[D1_CLOCK_DAY_JMP] == 0xE9 && D1_CLOCK_DAY_JMP + 5 + (uint32_t)d == D1_CLOCK_MUL_THUNK);
    assert(!memcmp(image + D1_CLOCK_FRAME_SITE, k_d1clock_frame_code, sizeof k_d1clock_frame_code));
    assert(!memcmp(image + D1_CLOCK_SAW_SITE, k_d1clock_saw_code, sizeof k_d1clock_saw_code));
    assert(!memcmp(image + D1_CLOCK_TRIGGER_SITE, k_d1clock_trigger_code, sizeof k_d1clock_trigger_code));
    for (unsigned i = 0; i < sizeof k_d1clock_emit / sizeof *k_d1clock_emit; i++)
        assert(!memcmp(image + k_d1clock_emit[i], k_d1clock_emit_code, sizeof k_d1clock_emit_code));
    assert(!memcmp(image + D1_CLOCK_EMIT_LOCAL, k_d1clock_emit_local_code, sizeof k_d1clock_emit_local_code));
    assert(!memcmp(image + D1_CLOCK_EVERY_SITE, k_d1clock_every_code, sizeof k_d1clock_every_code));
    assert(!memcmp(image + D1_CLOCK_STAGGER_SITE, k_d1clock_emit_code, sizeof k_d1clock_emit_code));
    assert(!memcmp(image + D1_CLOCK_CLIP_SITE, k_d1clock_clip_code, sizeof k_d1clock_clip_code));
}

// the game's own phase: (tick % lroundf(period x rate)) x tick length
static float game_phase(float period) {
    return (float)(clk.tick % (int32_t)lroundf(period * (float)clk.rate)) * clk.period;
}
static float phase(float period) { return d1clock_phase(&c, &clk, period, game_phase(period)); }
// distance on the circle
static double apart(double a, double b, double period) { return fabs(remainder(a - b, period)); }

static void phases(void) {
    static const float periods[] = {28800, 420, 1};
    static const uint32_t rates[] = {49, 60, 30, 144};
    start(60, 1727993);  // 0.1 s short of 8 h
    for (int i = 0; i < 3; i++) assert(same(phase(periods[i]), game_phase(periods[i])));  // the game's bits
    double day = clk.tick / 60.0;
    for (int r = 0; r < 4; r++) {
        float before[3];
        for (int i = 0; i < 3; i++) before[i] = phase(periods[i]);
        set_rate(rates[r]);
        for (int i = 0; i < 3; i++) assert(apart(phase(periods[i]), before[i], periods[i]) < 0.005);
        run(10);
        day += (double)(int32_t)lround(10.0 * clk.rate) / clk.rate;
        for (int i = 0; i < 3; i++) {
            const float v = phase(periods[i]);
            assert(v >= 0 && v <= periods[i] && apart(v, day, periods[i]) < 0.005);
        }
        assert(phase(28800) < 100);  // wrapped
    }

    // a saw and a trigger started now, period 0.5 s: in step with real time over the changes, the
    // trigger once a period
    start(60, 1000);
    const int32_t from = clk.tick;
    assert(d1clock_saw(&c, &clk, 77, 0.5f) == 77 && d1clock_trigger(&c, 77, from - 77, from, 0.5f, 0) == 77);
    double sec = 0;
    int fired = 0;
    for (int i = 0; i < 40; i++) {
        set_rate(rates[i % 4]);
        for (int k = 0; k < 13; k++) {
            clk.tick++;
            sec += 1.0 / clk.rate;
            const int32_t since = clk.tick - from, n = (int32_t)lroundf(0.5f * (float)clk.rate);
            const int32_t saw = d1clock_saw(&c, &clk, since, 0.5f);
            if (c.n && from < c.seg[c.n - 1].tick) {
                assert(apart(saw % n * clk.period, sec, 0.5) < 1.5 * clk.period);
                fired += d1clock_trigger(&c, since, from, clk.tick, 0.5f, 0) % n == 0;
            } else {
                assert(saw == since);
                fired += since % n == 0;
            }
        }
    }
    assert(abs(fired - (int)(sec / 0.5)) <= 1);
}

// The rate changes on the tick a trigger has just fired on: the next firing is one period later, not
// the next tick, and not later.
static void change_on_firing_tick(void) {
    static const float periods[] = {0.1f, 0.5f, 1, 5, 7};
    static const uint32_t from_rates[] = {30, 60, 120}, to_rates[] = {30, 49, 60, 120, 144, 240};
    for (int p = 0; p < 5; p++)
        for (int i = 0; i < 3; i++)
            for (int j = 0; j < 6; j++) {
                if (to_rates[j] == from_rates[i]) continue;  // no change, the game's own rule
                const int32_t n = (int32_t)lroundf(periods[p] * (float)from_rates[i]);
                for (int32_t k = 1; k <= 400; k++) {
                    const int32_t from = k % 7;
                    start(from_rates[i], from + k * n);
                    set_rate(to_rates[j]);
                    int32_t first = 0;
                    const int32_t period = (int32_t)ceil((double)periods[p] * to_rates[j] - 1e-3);
                    for (int32_t s = 1; s <= period && !first; s++) {
                        clk.tick++;
                        const int32_t since = clk.tick - from;
                        if (!d1clock_trigger(&c, since, from, clk.tick, periods[p], 0)) first = s;
                    }
                    assert(first == period);
                }
            }
}

int main(void) {
    // no change: the game's own product and time, bit for bit, negative and huge counts too
    start(60, 123457);
    static const float counts[] = {-600, -1, 0, 1, 7, 59.5f, 3600, 123457, 2e9f};
    for (unsigned i = 0; i < sizeof counts / sizeof *counts; i++) game_bits(counts[i]);
    assert(same(d1clock_now(&c, &clk), (float)clk.tick * clk.period));
    double sec;
    assert(!d1clock_span(&c, 0, clk.tick, &sec));
    set_rate(60);  // not a change
    assert(!c.n);
    // a looping clip at 30 is the game's own remainder; at 60 it plays its whole length
    for (int32_t frames = 1; frames <= 45; frames += 11) {
        for (int32_t t = 0; t < 20000; t++) {
            start(30, t);
            assert(d1clock_clip(&c, &clk, frames, 30) == (float)(t % frames));
            start(60, 2 * t);
            assert(near_(d1clock_clip(&c, &clk, frames, 60) / 60, (t % frames) / 30.0));
        }
    }

    // 60 -> 30 -> 144 -> 60: the time of day and a timer's progress don't move
    start(60, 0);
    run(100);
    const int32_t stamp = clk.tick;  // a timer starts
    run(5);
    double day = 105, age = 5;
    static const uint32_t rates[] = {30, 144, 60};
    for (int i = 0; i < 3; i++) {
        float before = d1clock_now(&c, &clk), timer = d1clock_elapsed(&c, &clk, (float)(clk.tick - stamp));
        set_rate(rates[i]);
        assert(near_(d1clock_now(&c, &clk), before) && near_(before, day));
        assert(near_(d1clock_elapsed(&c, &clk, (float)(clk.tick - stamp)), timer) && near_(timer, age));
        run(10);
        day += 10;
        age += 10;
        assert(near_(d1clock_now(&c, &clk), day));
        assert(near_(d1clock_elapsed(&c, &clk, (float)(clk.tick - stamp)), age));
        assert(near_(d1clock_ticks(&c, &clk, (float)(clk.tick - stamp)) * clk.period, age));
        // the tick count itself means "now"
        assert(near_(d1clock_elapsed(&c, &clk, (float)clk.tick), day));
        // a span inside the current rate, and time still to come, stay the game's own
        game_bits(60);
        game_bits(-60);
        assert(!d1clock_span(&c, clk.tick - 60, clk.tick, &sec));
        assert(d1clock_span(&c, stamp, clk.tick, &sec) && near_(sec, age));
    }

    // four changes a second, any rate from 10 to 60: exact for 4.5 hours, bounded after 12
    for (int hours = 3; hours <= 12; hours *= 4) {
        const int changes = hours * 3600 * 4;
        static int32_t stamps[12 * 3600 * 4];
        static double at[12 * 3600 * 4];
        double total = 0, worst = 0;
        start(60, 0);
        srand(1);
        for (int i = 0; i < changes; i++) {
            set_rate(10 + rand() % 51);
            stamps[i] = clk.tick;
            at[i] = total;
            const int ticks = (int)clk.rate / 4;
            clk.tick += ticks;
            total += (double)ticks / clk.rate;
            assert(c.n <= D1_CLOCK_SEGS);
        }
        assert(near_(d1clock_now(&c, &clk), total));
        for (int i = 0; i < changes; i++) {
            double err = fabs(d1clock_elapsed(&c, &clk, (float)(clk.tick - stamps[i])) - (total - at[i]));
            if (err > worst) worst = err;
        }
        printf("clock_test: %d h of changes, worst timer error %.3f s\n", hours, worst);
        fflush(stdout);
        assert(worst < (hours == 3 ? 0.02 : 3));
    }

    // two changes on one tick
    start(60, 0);
    run(10);
    set_rate(30);
    set_rate(120);
    run(1);
    assert(near_(d1clock_now(&c, &clk), 11));

    // a new world, and set_tick from the network: the game's values again
    start(30, 0);
    game_bits(900);
    set_rate(60);
    start(60, 5000);
    assert(!c.n && same(d1clock_now(&c, &clk), 5000 * clk.period));
    set_rate(30);
    run(2);
    assert(near_(d1clock_now(&c, &clk), 5000.0 / 60 + 2));
    // the tick going back without a restart starts over at the game's own value
    clk.tick = 10;
    set_rate(60);
    assert(near_(d1clock_now(&c, &clk), 10.0 / 30));

    phases();
    change_on_firing_tick();

    const char* eboot = getenv("D1_EBOOT");
    if (eboot && *eboot) eboot_sites(eboot);
    else puts("clock_test: D1_EBOOT not set, site list not checked against the executable");
    puts("clock_test: PASS");
    return 0;
}
