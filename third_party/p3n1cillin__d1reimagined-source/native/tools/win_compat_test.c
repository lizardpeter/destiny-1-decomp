// SPDX-License-Identifier: GPL-2.0-or-later
// The parts of the Windows build that run anywhere: the game's printf formatter, its time structures and the tick conversion.
#ifdef NDEBUG
#error This standalone regression requires assertions; compile with -UNDEBUG.
#endif
#include <assert.h>
#include <dirent.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "d1_ticks.h"
#include "guest_fmt.h"
#include "guest_time.h"

static __attribute__((sysv_abi)) int fmt(char* b, size_t n, const char* f, ...) {
    __builtin_sysv_va_list ap;
    __builtin_sysv_va_start(ap, f);
    int r = d1_guest_vsnprintf(b, n, f, ap);
    __builtin_sysv_va_end(ap);
    return r;
}
#define IS(want, ...) do { int r = fmt(b, sizeof b, __VA_ARGS__); assert(!strcmp(b, want) && r == (int)strlen(want)); } while (0)

// Windows' time structures are smaller than the game's (guest_time.h). So in what the game calls (src/hle_*.c) no parameter may be the
// host's struct timeval, struct tm or time_t, nor a struct timespec it writes into (reading the game's is fine: the nanoseconds fit the
// lower half), and nowhere there may a pointer be cast to one.
static int host_time(const char* file) {
    static char src[1 << 20], sig[4096];
    static const char* const T[] = {"time_t", "struct timespec"};
    static const char* const never[] = {"struct timeval*", "struct timeval const*", "sizeof(struct timeval", "struct tm*", "struct tm const*", "sizeof(struct tm)"};
    int bad = 0;
    size_t n = 0;
    FILE* f = fopen(file, "rb");
    assert(f);
    for (int c; (c = fgetc(f)) != EOF;) { // comments go, runs of blanks become one
        if (n > 0 && src[n - 1] == '/' && c == '/') { n--; while ((c = fgetc(f)) != EOF && c != '\n') {} }
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n') { if (n && src[n - 1] == ' ') continue; c = ' '; }
        if (c == '*' && n && src[n - 1] == ' ') n--;
        assert(n < sizeof src - 1);
        src[n++] = (char)c;
    }
    src[n] = 0;
    fclose(f);
    for (int t = 0; t < 6; t++) // a pointer to one of Windows' own can only point at the game's memory
        if (strstr(src, never[t])) fprintf(stderr, "%s: %s\n", file, never[t]), bad++;
    for (int t = 0; t < 2; t++) {
        size_t l = strlen(T[t]);
        for (char* p = src; (p = strstr(p, "HLE(")); p++) { // the signature: from the name's ")" to the body
            char* a = strchr(p, ')');
            size_t len = a ? strcspn(a, "{;") : 0;
            if (!len || len >= sizeof sig) continue;
            memcpy(sig, a, len); sig[len] = 0;
            for (char* q = sig; (q = strstr(q, T[t])); q += l)
                if (q[l] == '*' || q[l] == ' ') if (t < 1 || q - sig < 6 || strncmp(q - 6, "const ", 6)) fprintf(stderr, "%s: %s\n", file, sig), bad++;
        }
        for (char* p = src; (p = strstr(p, T[t])); p += l) { // "(time_t*)", "(const struct timespec*)"
            char* a = p - 6 >= src && !strncmp(p - 6, "const ", 6) ? p - 6 : p;
            if (a > src && a[-1] == '(' && !strncmp(p + l + (p[l] == ' '), "*)", 2)) fprintf(stderr, "%s: cast %.40s\n", file, a - 1), bad++;
        }
    }
    return bad;
}

int main(void) {
    char b[256];
    IS("plain 100%", "plain 100%%");
    IS("-5 7 ff 0042|", "%d %u %x %04d|", -5, 7u, 255, 42);
    IS("-1234567890123 18446744073709551615 9", "%ld %lu %zu", -1234567890123LL, UINT64_MAX, (size_t)9);
    IS("44 -1", "%hhu %hd", 300, 65535);
    IS("[   ab][ab   ][abc][abcdef]", "[%*s][%*s][%.*s][%.*s]", 5, "ab", -5, "ab", 3, "abcdef", -1, "abcdef");
    IS("(null) x", "%s %c", (const char*)0, 'x');
    // eleven doubles: the last three come from the stack, the integers from the registers
    IS("1.50 2 3 4.5 5 6 7 8 9 10 11 12 end", "%.2f %g %g %g %d %g %g %g %g %g %g %g %s",
       1.5, 2.0, 3.0, 4.5, 5, 6.0, 7.0, 8.0, 9.0, 10.0, 11.0, 12.0, "end");
    IS("2.500000 7", "%Lf %d", 2.5L, 7);
    IS("w x 1234 z", "%S %C %'d %s", L"w", L'x', 1234, "z");
    IS("1 %k %s", "%d %k %s", 1, 2, "never read");
    int at = -1;
    IS("abcd", "ab%ncd", &at);
    assert(at == 2);
    // truncated: terminated inside the buffer, the full length returned, nothing written past it
    memset(b, '!', sizeof b);
    assert(fmt(b, 6, "%s-%d tail", "abc", 12345) == 14 && !strcmp(b, "abc-1") && b[6] == '!');
    assert(fmt(NULL, 0, "%d", 1234) == 4);

    struct timespec t;
    d1_ticks_to_ts(30ull * 86400 * 10000000 + 1234567, 10000000, &t);  // 30 days at 10 MHz
    assert(t.tv_sec == 30 * 86400 && t.tv_nsec == 123456700);
    d1_ticks_to_ts(400ull * 86400 * 3579545 + 3579544, 3579545, &t);
    assert(t.tv_sec == 400 * 86400 && t.tv_nsec == 999999720);

    GTime g;
    memset(&g, 0xa5, sizeof g);  // what the game's stack held before the call
    guest_ts(&g, t);
    assert(sizeof g == 16 && g.sec == 400 * 86400 && g.frac == 999999720);
    memset(&g, 0xa5, sizeof g);
    guest_tv(&g, (struct timeval){.tv_sec = 1798084939, .tv_usec = 999999});
    assert(g.sec == 1798084939 && g.frac == 999999);
    struct timeval h = host_tv(&(GTime){2, 250000});
    assert(h.tv_sec == 2 && h.tv_usec == 250000);
    int files = 0, bad = 0;
    DIR* d = opendir("src");
    assert(d);
    for (struct dirent* e; (e = readdir(d));) {
        size_t l = strlen(e->d_name);
        char path[300];
        if (strncmp(e->d_name, "hle_", 4) || strcmp(e->d_name + l - 2, ".c")) continue;
        snprintf(path, sizeof path, "src/%s", e->d_name);
        bad += host_time(path), files++;
    }
    closedir(d);
    assert(files >= 5 && !bad);
}
