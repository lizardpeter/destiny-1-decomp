// SPDX-FileCopyrightText: Copyright 2026 Project Tiger contributors
// SPDX-License-Identifier: GPL-2.0-or-later
// cc -std=gnu11 tools/geo_slots_test.c -o geo_slots_test
#undef NDEBUG
#include <assert.h>
#include <stdio.h>
#include "../src/geo_slots.h"

#define N 1024u
static GeoSlots g;
// a range of pages, as d1vk_geo_use takes them. 1: in neighbouring slots
static int take_range(uint32_t* s, uint32_t pages) {
    int together = 1;
    for (uint32_t p = 0; p < pages; p++) {
        int64_t t = geo_slots_take(&g, p ? s[p - 1] + 1 : UINT32_MAX, pages - p);
        assert(t >= 0);
        s[p] = (uint32_t)t;
        together &= !p || s[p] == s[p - 1] + 1;
    }
    return together;
}

int main(void) {
    uint32_t s[N];
    assert(!geo_slots_init(&g, N));
    for (uint32_t i = 0; i < N; i++) assert(geo_slots_take(&g, UINT32_MAX, 1) >= 0);
    assert(geo_slots_take(&g, UINT32_MAX, 1) < 0 && !g.nfree);

    // an area is left: its slots come back in no order
    for (uint32_t i = 0; i < N; i++) geo_slots_free(&g, i * 397 % N, 5);
    geo_slots_release(&g, 4);  // the GPU may still read them
    assert(g.nfree == N && !g.nready && geo_slots_take(&g, UINT32_MAX, 1) < 0);
    geo_slots_release(&g, 5);
    assert(g.nready == N);
    for (int i = 0; i < 8; i++) assert(take_range(s, 64));  // the order they were freed in would scatter these
    for (uint32_t i = 0; i < 512; i++) assert(geo_slots_take(&g, UINT32_MAX, 1) >= 0);

    // holes of one and one of three: a range takes the three, then what there is
    for (uint32_t i = 100; i < 200; i += 2) geo_slots_free(&g, i, 6);
    for (uint32_t i = 300; i < 303; i++) geo_slots_free(&g, i, 6);
    geo_slots_release(&g, 6);
    uint8_t moved[8] = {0};
    assert(geo_slots_move(&g, moved, 4) < 0 && g.longest == 3 && g.nready == 53);
    assert(take_range(s, 3) && s[0] == 300);
    assert(!take_range(s, 3) && g.nready == 47);
    // a slot freed later is found again
    for (uint32_t i = 0; i < 4; i++) geo_slots_free(&g, 600 + i, 7);
    geo_slots_release(&g, 7);
    assert(geo_slots_move(&g, moved, 4) == 600 && moved[0] == 1 && moved[3] == 1 && !moved[4]);
    // a run across the point the search starts from is found, one across the end of the cache is not one
    assert(!geo_slots_init(&g, N));
    for (uint32_t i = 0; i < N; i++) geo_slots_claim(&g, i);
    const uint32_t back[] = {698, 699, 700, 701, N - 2, N - 1, 0, 1};
    for (int i = 0; i < 8; i++) geo_slots_free(&g, back[i], 1);
    geo_slots_release(&g, 1);
    g.hint = 700;
    assert(geo_slots_find(&g, 4) == 698 && geo_slots_find(&g, 5) < 0 && g.longest == 4);

    // two ranges sharing page 3 move each other apart only so often
    assert(!geo_slots_init(&g, N));
    uint8_t shared[7] = {0};
    int moves = 0;
    for (int frame = 0; frame < 100; frame++) {
        moves += geo_slots_move(&g, shared, 4) >= 0;
        moves += geo_slots_move(&g, shared + 3, 4) >= 0;
    }
    assert(moves <= 2 * GEO_MOVES && shared[3] == GEO_MOVES);
    puts("geo_slots_test: ok");
    return 0;
}
