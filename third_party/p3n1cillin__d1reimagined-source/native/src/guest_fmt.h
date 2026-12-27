// SPDX-License-Identifier: GPL-2.0-or-later
// d1native: the game's printf family on a host whose va_list is not the PS4's (Windows). Walks the format,
// takes each argument from the guest's System V list and lets the host print that one conversion.
#pragma once
#include <stdint.h>
#include <stdio.h>
#include <string.h>

// The guest puts a long double's 16 bytes on the stack. MinGW's va_arg would follow them as a pointer (the Windows
// rule for that type), so it is read from the list by hand.
static inline double d1_guest_long_double(__builtin_sysv_va_list ap) {
    struct { unsigned gp, fp; char* stack; char* regs; }* v = (void*)ap;
    char* p = (char*)(((uintptr_t)v->stack + 15) & ~(uintptr_t)15);
    long double x;
    memcpy(&x, p, sizeof x);
    v->stack = p + 16;
    return (double)x;
}

// C99 vsnprintf: writes at most cap bytes with the terminator, returns the untruncated length.
static inline int d1_guest_vsnprintf(char* dst, size_t cap, const char* f, __builtin_sysv_va_list ap) {
    size_t n = 0;
    if (cap) dst[0] = 0;
    while (*f) {
        if (*f != '%' || f[1] == '%') {
            if (n + 1 < cap) { dst[n] = *f; dst[n + 1] = 0; }
            n++;
            f += *f == '%' ? 2 : 1;
            continue;
        }
        char spec[48] = "%";  // flags, width and precision stop growing before it is full
        int s = 1;
        const char* from = f;
        for (f++; *f && strchr("-+ #0'", *f); f++) if (*f != '\'' && s < 8) spec[s++] = *f;  // ': dropped
        if (*f == '*') { s += sprintf(spec + s, "%d", __builtin_va_arg(ap, int)); f++; }  // negative: the '-' flag
        else for (; *f >= '0' && *f <= '9'; f++) if (s < 20) spec[s++] = *f;
        if (*f == '.') {
            if (*++f == '*') {
                int p = __builtin_va_arg(ap, int);
                if (p >= 0) s += sprintf(spec + s, ".%d", p);  // negative: as if there were none
                f++;
            } else {
                spec[s++] = '.';
                for (; *f >= '0' && *f <= '9'; f++) if (s < 32) spec[s++] = *f;
            }
        }
        int h = 0, l = 0, ld = 0;  // the PS4's long and size_t are 64-bit, Windows' long is not
        for (; *f && strchr("hlzjtqL", *f); f++) {
            if (*f == 'h') h++;
            else if (*f == 'L') ld = 1;
            else l = 1;
        }
        char c = *f;
        if (!c) break;
        f++;
        if (c == 'S' || c == 'C') { l = 1; c += 'a' - 'A'; }  // the old names of %ls and %lc
        char* at = n < cap ? dst + n : NULL;
        size_t left = n < cap ? cap - n : 0;
        int k = 0;
#define CONV(mod, v) (spec[s] = 0, strcat(strcat(spec, mod), (char[]){c, 0}), k = snprintf(at, left, spec, v))
        if (strchr("diouxX", c)) {
            if (l) CONV("ll", __builtin_va_arg(ap, long long));
            else CONV(h > 1 ? "hh" : h ? "h" : "", __builtin_va_arg(ap, int));
        } else if (strchr("fFeEgGaA", c)) {
            double v = ld ? d1_guest_long_double(ap) : __builtin_va_arg(ap, double);
            CONV("", v);
        } else if (c == 'c') {
            CONV(l ? "l" : "", __builtin_va_arg(ap, int));
        } else if (c == 's') {
            const void* v = __builtin_va_arg(ap, const void*);
            if (!v) CONV("", "(null)");
            else CONV(l ? "l" : "", v);
        } else if (c == 'p') {
            CONV("", __builtin_va_arg(ap, void*));
        } else if (c == 'n') {
            void* v = __builtin_va_arg(ap, void*);
            if (!v) continue;
            if (l) *(long long*)v = (long long)n;
            else if (h > 1) *(signed char*)v = (signed char)n;
            else if (h) *(short*)v = (short)n;
            else *(int*)v = (int)n;
        } else {  // unknown: how many arguments it takes is too, so the rest of the format goes out as it is
            k = snprintf(at, left, "%s", from);
            f += strlen(f);
        }
#undef CONV
        if (k > 0) n += (size_t)k;
        else if (left) *at = 0;
    }
    return (int)n;
}
