// SPDX-FileCopyrightText: Copyright 2026 Project Tiger contributors
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
// Which slot of the geometry cache a page gets (vk.c). An index buffer is bound from the cache only when its pages lie
// in neighbouring slots, so slots are not handed out in the order they were freed: a page follows the one before it, or
// starts where the rest of its range fits. A freed slot waits in line until the GPU has passed its timeline value.
#include <stdint.h>
#include <stdlib.h>

#define GEO_MOVES 2  // times a page is moved to make a range lie together: two ranges sharing it can't go on for ever
#define GEO_WORDS(n) (((n) + 63) / 64)
typedef struct { uint64_t tl; uint32_t slot; } GeoFreed;
typedef struct {
    uint32_t n, nfree, nready, head, hint;  // nfree: ready and waiting
    uint32_t longest;                       // no run of ready slots is longer: a search that fails is not made again
    uint64_t* ready;                        // one bit per slot
    GeoFreed* line;                         // the nfree - nready waiting, oldest first
} GeoSlots;

static inline int geo_slots_is_ready(const GeoSlots* g, uint32_t s) { return g->ready[s >> 6] >> (s & 63) & 1; }
static inline void geo_slots_set_ready(GeoSlots* g, uint32_t s) {
    g->ready[s >> 6] |= 1ull << (s & 63);
    g->nready++;
    // the run it is now part of, so that slots coming back one by one don't have every search made again
    uint32_t run = 1;
    for (uint32_t i = s; run < 64 && i && geo_slots_is_ready(g, i - 1); i--) run++;
    for (uint32_t i = s; run < 64 && i + 1 < g->n && geo_slots_is_ready(g, i + 1); i++) run++;
    if (run >= 64) g->longest = g->n;  // not measured further: anything may fit
    else if (run > g->longest) g->longest = run;
}
// all free. 0, or -1: no memory
static inline int geo_slots_init(GeoSlots* g, uint32_t n) {
    *g = (GeoSlots){.n = n, .nfree = n};
    g->ready = calloc(GEO_WORDS(n), sizeof *g->ready);
    g->line = calloc(n, sizeof *g->line);
    if (!g->ready || !g->line) return -1;
    for (uint32_t s = 0; s < n; s++) geo_slots_set_ready(g, s);
    return 0;
}
// tl: never less than the one before
static inline void geo_slots_free(GeoSlots* g, uint32_t s, uint64_t tl) {
    g->line[(g->head + g->nfree - g->nready) % g->n] = (GeoFreed){tl, s};
    g->nfree++;
}
static inline void geo_slots_release(GeoSlots* g, uint64_t done) {
    while (g->nfree > g->nready && g->line[g->head].tl <= done) {
        geo_slots_set_ready(g, g->line[g->head].slot);
        g->head = (g->head + 1) % g->n;
    }
}
// The first `want` ready slots in a row within [from, to), or -1; best: the longest shorter run passed.
static inline int64_t geo_slots_scan(const GeoSlots* g, uint32_t from, uint32_t to, uint32_t want, uint32_t* best) {
    uint32_t start = 0, len = 0;
    for (uint32_t i = from; i < to;) {
        uint64_t w = g->ready[i >> 6] >> (i & 63);
        uint32_t left = 64 - (i & 63);
        if (left > to - i) left = to - i;
        uint32_t zeros = w ? (uint32_t)__builtin_ctzll(w) : left;
        if (zeros) {
            len = 0;
            i += zeros < left ? zeros : left;
            continue;
        }
        uint32_t ones = ~w ? (uint32_t)__builtin_ctzll(~w) : 64;
        if (ones > left) ones = left;
        if (!len) start = i;
        len += ones;
        i += ones;
        if (len >= want) return start;
        if (len > *best) *best = len;
    }
    return -1;
}
// The same over all slots, from where the last one was found. At most one pass over the bitmap and `want` slots more.
static inline int64_t geo_slots_find(GeoSlots* g, uint32_t want) {
    if (want > g->longest || want > g->nready) return -1;
    uint32_t best = 0, end = g->n - g->hint > want ? g->hint + want : g->n;
    int64_t s = geo_slots_scan(g, g->hint, g->n, want, &best);
    if (s < 0) s = geo_slots_scan(g, 0, end, want, &best);
    if (s < 0) g->longest = best;
    return s;
}
static inline void geo_slots_claim(GeoSlots* g, uint32_t s) {
    g->ready[s >> 6] &= ~(1ull << (s & 63));
    g->nready--;
    g->nfree--;
}
// A slot for a page: `next`, the one after the previous page's (>= n: none), else the start of a run for the `want`
// pages left of the range, else any. -1: none is ready.
static inline int64_t geo_slots_take(GeoSlots* g, uint32_t next, uint32_t want) {
    if (!g->nready) return -1;
    int64_t s = next;
    if (next >= g->n || !geo_slots_is_ready(g, next)) {
        s = want > 1 ? geo_slots_find(g, want) : -1;
        // the search starts past the run next time: others leave it to this range
        uint32_t past = s >= 0 ? want : 1;
        if (s < 0) s = geo_slots_find(g, 1);
        g->hint = (uint32_t)((s + past) % g->n);
    }
    geo_slots_claim(g, (uint32_t)s);
    return s;
}
// A run for all `pages` of a range whose slots are apart: the first of them, claimed, or -1. moved: per page of the
// range, how often it has been moved.
static inline int64_t geo_slots_move(GeoSlots* g, uint8_t* moved, uint32_t pages) {
    for (uint32_t i = 0; i < pages; i++)
        if (moved[i] >= GEO_MOVES) return -1;
    int64_t s = geo_slots_find(g, pages);
    if (s < 0) return -1;
    for (uint32_t i = 0; i < pages; i++) {
        geo_slots_claim(g, (uint32_t)s + i);
        moved[i]++;
    }
    g->hint = (uint32_t)((s + pages) % g->n);
    return s;
}
