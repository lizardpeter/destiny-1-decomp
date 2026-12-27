// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright 2026 Project Tiger contributors
// The game asks for a system event (an accepted fireteam invitation) only while the status says that one waits.
#include "../src/hle_system.c"
#include <assert.h>

void d1_log(const char* fmt, ...) { (void)fmt; }

static s32 waiting(void) {
    u8 st[12];
    s32 n;
    assert(!sceSystemServiceGetStatus(st) && st[6] == 1);
    memcpy(&n, st, 4);
    return n;
}

// not in main: gcc for Windows fails on main calling the game's calling convention
static __attribute__((noinline)) void check(void) {
    static u8 ev[4 + 8192];
    assert(waiting() == 0 && sceSystemServiceReceiveEvent(ev) == (s32)0x80A10004);
    d1_sysevent_push(0x10000002, "one", 4);
    d1_sysevent_push(0x10000002, "two", 4);
    assert(waiting() == 2);
    assert(!sceSystemServiceReceiveEvent(ev) && !memcmp(ev + 4, "one", 4) && waiting() == 1);
    assert(!sceSystemServiceReceiveEvent(ev) && !memcmp(ev + 4, "two", 4) && waiting() == 0);
}

int main(void) {
    check();
    puts("system events OK");
}
