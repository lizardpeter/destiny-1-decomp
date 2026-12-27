// SPDX-License-Identifier: GPL-2.0-or-later
// d1_code_poke while another thread runs code on the same page: the page must stay executable.
#define _GNU_SOURCE
#ifdef NDEBUG
#error This standalone regression requires assertions; compile with -UNDEBUG.
#endif
#include <assert.h>
#include <pthread.h>
#include <sched.h>
#include <stdatomic.h>
#include <stdio.h>
#include <sys/mman.h>

#include "../src/detour.c"

void d1_log(const char* fmt, ...) { (void)fmt; }
Module* d1_module_by_addr(u64 a) { (void)a; return NULL; }

static atomic_int calls, stop;
static u8* page;
static void* run(void* a) {
    while (!atomic_load(&stop)) { ((void (*)(void))page)(); atomic_fetch_add(&calls, 1); }
    return a;
}

int main(void) {
    page = mmap(NULL, 4096, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    assert(page != MAP_FAILED);
    page[0] = 0xC3;  // ret
    if (mprotect(page, 4096, PROT_READ | PROT_WRITE | PROT_EXEC)) {
        puts("SKIP code poke: this platform forbids writable and executable pages");
        return 0;
    }
    assert(!mprotect(page, 4096, PROT_READ | PROT_EXEC));
    pthread_t t;
    assert(!pthread_create(&t, NULL, run, NULL));
    while (atomic_load(&calls) < 1000) sched_yield();
    for (int i = 0; i < 20000; i++) {
        u8 v = (u8)i;
        d1_code_poke((u64)page + 100, &v, 1);
        assert(page[100] == v);
    }
    atomic_store(&stop, 1);
    assert(!pthread_join(t, NULL));
    puts("code_poke_test: PASS");
    return 0;
}
