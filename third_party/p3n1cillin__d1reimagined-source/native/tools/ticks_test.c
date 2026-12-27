// SPDX-License-Identifier: GPL-2.0-or-later
// A throw's times fit the game's signed bytes at every rate, and last as long as on PS4 (src/d1ticks.h).
#include <stdio.h>
#include "../src/d1ticks.h"

int main(void) {
    int bad = 0;
    for (uint32_t rate = 30; rate <= 240; rate++) {
        if (d1_ticks_to_steps((int32_t)lroundf(-1.0f / 30.0f * (float)rate), rate) != -1) bad++, printf("none at %u\n", rate);
        for (int ms = 0; ms <= 4200; ms += 10) {
            int32_t due = d1_ticks_to_steps((int32_t)lroundf((float)ms / 1000.0f * (float)rate), rate);
            if (due < 0 || due > 127) { bad++; printf("%d ms at %u: %d steps\n", ms, rate, due); }
            // counted from any tick, one or two ticks an update, the moment comes within two PS4 ticks
            for (uint32_t start = 1000; start < 1008; start++)
                for (uint32_t by = 1; by <= 2; by++) {
                    uint32_t t = start, n = 0;
                    while (n < (uint32_t)due) { t += by; n += d1_steps_passed(t, by, rate); }
                    float off = (float)(t - start) / (float)rate - (float)ms / 1000.0f;
                    if (fabsf(off) > 2.0f / 30.0f + 0.001f) { bad++; printf("%d ms at %u: %.3f s off\n", ms, rate, off); }
                }
        }
    }
    printf(bad ? "ticks_test: %d FAILED\n" : "ticks_test: ok\n", bad);
    return bad != 0;
}
