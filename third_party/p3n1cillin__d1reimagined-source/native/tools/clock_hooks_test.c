// SPDX-License-Identifier: GPL-2.0-or-later
// d1rate.c's clock hooks on the executable's own code: installed over a copy of it, the game's helpers
// are called as the game calls them, before and after a live rate change. Needs D1_EBOOT.
#define _GNU_SOURCE
#ifdef NDEBUG
#error This standalone regression requires assertions; compile with -UNDEBUG.
#endif
#include <assert.h>
#include <stdio.h>
#include <sys/mman.h>

#include "../src/d1rate.c"

D1Settings g_set;

void d1_log(const char* fmt, ...) { (void)fmt; }
Module* d1_module_by_addr(u64 a) { static Module m; (void)a; return &m; }
int d1_mem_valid(u64 addr, u64 len) { return addr && len; }
int d1_tele_tick(void) { return 0; }
void d1_tele_note_tick_hook(void) {}

static void load(FILE* f, u64 addr) {
    static u64 done[256];
    static unsigned n;
    for (unsigned i = 0; i < n; i++)
        if (done[i] == addr) return;
    assert(n < 256);
    done[n++] = addr;
    assert(mmap((void*)addr, 0x10000, PROT_READ | PROT_WRITE | PROT_EXEC,
                MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) == (void*)addr);
    if (addr - EB >= 0x1700000) return;  // data: zero
    assert(!fseek(f, (long)(0x4000 + addr - EB), SEEK_SET) && fread((void*)addr, 1, 0x10000, f) == 0x10000);
}

static PS4_SYSV_ABI long game_lroundf(float v) { return lroundf(v); }
static u8* at_clock;  // the game's clock struct

// Runs a detoured site with the given registers, up to a ret written behind it: edx, the remainder.
typedef struct { u64 rax, rbx, rcx, r12, r14, rbp, r13; } Regs;
s32 enter_site(const Regs* regs, float* xmm01, u64 site);  // xmm0 in and out, xmm1 in
__asm__(".text\n"
        "enter_site:\n"
        "  push %rbx; push %rbp; push %r12; push %r13; push %r14\n"
        "  sub $8, %rsp\n"
        "  mov %rdx, %r9\n"
        "  movss (%rsi), %xmm0; movss 4(%rsi), %xmm1\n"
        "  mov 0(%rdi), %rax; mov 8(%rdi), %rbx; mov 16(%rdi), %rcx\n"
        "  mov 24(%rdi), %r12; mov 32(%rdi), %r14; mov 40(%rdi), %rbp; mov 48(%rdi), %r13\n"
        "  call *%r9\n"
        "  movss %xmm0, (%rsi)\n"
        "  mov %edx, %eax\n"
        "  add $8, %rsp\n"
        "  pop %r14; pop %r13; pop %r12; pop %rbp; pop %rbx\n"
        "  ret\n");

static void end_site(u32 va, u32 len) {
    assert(!mprotect((void*)((EB + va) & ~0xFFFull), 0x1000, PROT_READ | PROT_WRITE | PROT_EXEC));
    *(u8*)(EB + va + len) = 0xC3;
}

// the elapsed time when the rate went from 60 to 30 at tick 607
static double sec_at(s32 t) { return t <= 607 ? t / 60.0 : 607 / 60.0 + (t - 607) / 30.0; }
static int passes(s32 t, double period, double offset) {
    return floor((sec_at(t) + offset) / period + 1e-6) != floor((sec_at(t - 1) + offset) / period + 1e-6);
}

static void callbacks(void) {
    end_site(D1_CLOCK_FRAME_SITE, 5);
    end_site(D1_CLOCK_SAW_SITE, 8);
    end_site(D1_CLOCK_TRIGGER_SITE, 5);
    for (int i = 0; i < 3; i++) end_site(k_d1clock_emit[i], 5);
    end_site(D1_CLOCK_EMIT_LOCAL, 7);
    end_site(D1_CLOCK_EVERY_SITE, 5);
    end_site(D1_CLOCK_STAGGER_SITE, 5);
    end_site(D1_CLOCK_CLIP_SITE, 9);
    static u8 def[0x400];
    static u8 local[0x100];  // a frame: rbp = local + 0xE8
    const float two = 2, one = 1;
    memcpy(def + 0x48, &two, 4);
    memcpy(def + 0x3B0, &one, 4);
    const float sixty = 60;
    memcpy(local + 8, &sixty, 4);  // [rbp-0xE0]: 2 s at 30
    s32 divisor = 60;
    memcpy(local + 4, &divisor, 4);   // [rbp-0xE4]
    float x[2] = {0};
    s32 frames = 45;  // a 1.5 s clip, [rbp-0x3C]
    memcpy(local + 0xE8 - 0x3C, &frames, 4);

    // no rate change: the game's own remainders
    ((PS4_SYSV_ABI void (*)(u32))(uintptr_t)(EB + 0x591700))(600);
    Regs own = {.rax = 600, .rbx = 7, .rcx = 7, .r12 = (u64)(uintptr_t)def, .r14 = (u64)(uintptr_t)def};
    assert(enter_site(&own, x, EB + D1_CLOCK_EVERY_SITE) == 600 % 7);
    assert(enter_site(&own, x, EB + k_d1clock_emit[0]) == 600 % 7);
    assert(enter_site(&own, x, EB + D1_CLOCK_TRIGGER_SITE) == 7 % 7);

    // 60 at tick 607, then 30: elapsed time is (607 / 60) + (tick - 607) / 30
    ((PS4_SYSV_ABI void (*)(u32))(uintptr_t)(EB + 0x591700))(607);
    apply_rate_locked(30);
    int fired[4] = {0};
    for (s32 t = 608; t < 1200; t++) {
        u32 tick = (u32)t;
        memcpy(at_clock + 0x0C, &tick, 4);
        const s32 start = 300;
        Regs r = {.rax = (u64)t, .rbx = (u64)(t - start), .rcx = 60, .r14 = (u64)(uintptr_t)def};
        // 0x3D01D0: every 2 s since tick 300
        int rem = enter_site(&r, x, EB + D1_CLOCK_TRIGGER_SITE);
        assert((rem == 0) == passes(t, 2, -start / 60.0));
        fired[0] += !rem;
        // the emitters and 0x651940: every 2 s and every second of elapsed time
        for (int i = 0; i < 3; i++) {
            x[0] = 60;  // period x rate
            assert((enter_site(&r, x, EB + k_d1clock_emit[i]) == 0) == passes(t, 2, 0));
        }
        r.rbp = (u64)(uintptr_t)local + 0xE8;
        r.r12 = (u64)(uintptr_t)def - 0x20;  // [r12 + r13 + 0x60] = the period, 2 s
        r.r13 = 0x20;
        memcpy(def + 0x60, &two, 4);
        assert((enter_site(&r, x, EB + D1_CLOCK_EMIT_LOCAL) == 0) == passes(t, 2, 0));
        // the loop's next pass: an emission has put a position where period x rate was
        const float position = 12345.5f;
        memcpy(local + 8, &position, 4);
        assert((enter_site(&r, x, EB + D1_CLOCK_EMIT_LOCAL) == 0) == passes(t, 2, 0));
        // the clip: its time in seconds is the elapsed time modulo its 1.5 s
        r.rbp = (u64)(uintptr_t)local + 0xE8;
        x[0] = 30;
        x[1] = 7;
        enter_site(&r, x, EB + D1_CLOCK_CLIP_SITE);
        assert(fabs(remainder(x[0] - sec_at(t), 1.5)) < 0.001 && x[0] >= 0 && x[0] <= 1.5f);
        r.r12 = (u64)(uintptr_t)def;
        r.rbx = 30;
        rem = enter_site(&r, x, EB + D1_CLOCK_EVERY_SITE);
        assert((rem == 0) == passes(t, 1, 0));
        fired[1] += !rem;
        // 0x907D40: a player a second into the 5 s
        r.rax = (u64)(t + 30);
        r.rcx = 150;
        rem = enter_site(&r, x, EB + D1_CLOCK_STAGGER_SITE);
        assert((rem == 0) == passes(t, 5, 1));
        fired[2] += !rem;
        // the effect's saw: where the seconds since tick 300 are in 2 s, in ticks
        r.rax = (u64)(t - start);
        r.rbx = (u64)(uintptr_t)def;
        r.r12 = 60;
        rem = enter_site(&r, x, EB + D1_CLOCK_SAW_SITE);
        assert(fabs(remainder(rem / 30.0 - (sec_at(t) - sec_at(start)), 2)) <= 0.5 / 30 + 1e-4);
        // the frame record
        float record[8] = {0, 0, 0, 1, 2};
        r.rbx = (u64)(uintptr_t)record;
        x[0] = 0.25f;
        enter_site(&r, x, EB + D1_CLOCK_FRAME_SITE);
        assert(fabs(record[3] - fmod(sec_at(t), 28800)) < 0.001 && fabs(record[4] - fmod(sec_at(t), 420)) < 0.001);
        assert(fabs(remainder(record[5] - sec_at(t), 1)) < 0.001 && x[0] == record[5]);
    }
    // at 30 with no change since the game set the tick: the game's own remainder
    ((PS4_SYSV_ABI void (*)(u32))(uintptr_t)(EB + 0x591700))(5000);
    u32 tick = 5000;
    memcpy(at_clock + 0x0C, &tick, 4);
    Regs clip = {.rbp = (u64)(uintptr_t)local + 0xE8};
    x[0] = 30;
    x[1] = 7;
    enter_site(&clip, x, EB + D1_CLOCK_CLIP_SITE);
    assert(x[0] == (float)(5000 % 45) / 30.0f);
    assert(fired[0] >= 9 && fired[1] >= 19 && fired[2] >= 3);
}

int main(void) {
    const char* path = getenv("D1_EBOOT");
    if (!path || !*path) {
        puts("clock_hooks_test: SKIP (D1_EBOOT not set)");
        return 0;
    }
    // Only the 64 KiB pieces the hooks touch: Windows keeps some of the low addresses for itself
    FILE* f = fopen(path, "rb");
    assert(f);
    static const u64 fixed[] = {0x241190, 0x2A2F6F, 0x434C88, 0x46CDD4, 0x585ECD, 0x591632, 0x6638F0,
                                0x239230, 0x3D0A6D, 0x3D1EA7, 0x82F514, 0x12AB480, 0x161FBD8, 0x3EB586,
                                0x3EECF0, 0x3F0C6F, 0x3EE5A2, 0x6519D9, 0x907E31, 0x523DD7, CADENCE_PTR, CLOCK_PTR};
    const unsigned nfixed = sizeof fixed / sizeof *fixed, nsince = sizeof k_d1clock_since / sizeof *k_d1clock_since;
    for (unsigned i = 0; i < nfixed + nsince; i++) {
        u64 va = i < nfixed ? fixed[i] : k_d1clock_since[i - nfixed];
        load(f, (EB + va) & ~0xFFFFull);
        load(f, (EB + va + 15) & ~0xFFFFull);
    }
    fclose(f);
    u8* at = (u8*)EB;
    static struct { u32 live, rate; float period; s32 tick; } clk = {1, 60, 1.0f / 60, 6000};
    static u64 cadence[16];
    u64 p = (u64)(uintptr_t)&clk;
    at_clock = (u8*)&clk;
    memcpy(at + CLOCK_PTR, &p, 8);
    p = (u64)(uintptr_t)cadence;
    memcpy(at + CADENCE_PTR, &p, 8);
    // lroundf is an import, which the day phase calls: a jump to ours
    u8 jump[12] = {0x48, 0xB8, 0, 0, 0, 0, 0, 0, 0, 0, 0xFF, 0xE0};
    p = (u64)(uintptr_t)game_lroundf;
    memcpy(jump + 2, &p, 8);
    memcpy(at + 0x12AB480, jump, sizeof jump);
    PS4_SYSV_ABI float (*day)(void) = (PS4_SYSV_ABI float (*)(void))(uintptr_t)(EB + 0x239230);

    // a game function that returns (tick - stored) x period with a tail jump
    static u8 obj[0x300];
    const s32 stamp = 5400;  // 10 s ago at 60
    memset(obj + 0x1E4, 0xFF, 4);  // no slot is the excluded one
    obj[0x1F8] = 1;
    memcpy(obj + 0x1FC, &stamp, 4);
    PS4_SYSV_ABI float (*age)(u8*, int) = (PS4_SYSV_ABI float (*)(u8*, int))(uintptr_t)(EB + 0x6638F0);
    PS4_SYSV_ABI float (*seconds)(void) = (PS4_SYSV_ABI float (*)(void))(uintptr_t)(EB + 0x5916B0);
    const float age0 = age(obj, 0), sec0 = seconds(), day0 = day();
    assert(day0 == 6000 * clk.period);

    install_clock_continuity();
    assert(g_clock_hooks_ok && !d1_detour_seal());
    assert(age(obj, 0) == age0 && seconds() == sec0 && day() == day0);  // no change: the same bits

    apply_rate_locked(30);
    assert(clk.rate == 30);
    assert(fabsf(age(obj, 0) - 10) < 0.001f && fabsf(seconds() - 100) < 0.001f);
    assert(fabsf(day() - 100) < 0.001f);
    clk.tick += 60;  // 2 s at 30
    assert(fabsf(age(obj, 0) - 12) < 0.001f && fabsf(seconds() - 102) < 0.001f);
    // the game's set_tick, then a rate change: both from the new tick
    ((PS4_SYSV_ABI void (*)(u32))(uintptr_t)(EB + 0x591700))(900);
    apply_rate_locked(60);
    assert(clk.tick == 900 && fabsf(seconds() - 30) < 0.001f);
    callbacks();
    puts("clock_hooks_test: PASS");
    return 0;
}
