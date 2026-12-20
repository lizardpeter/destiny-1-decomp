// The probe for verify_libc_printf.py's second part: the extended-precision helpers of pc_libc_printf.cpp
// beside libc.prx's own _Xp_setw / _Xp_addh / _Xp_mulh / _Xp_mulx. Each case starts both sides from the same
// value and applies the same random operations, most of them adds across the whole exponent range (far above
// the value, far below, opposite signs, cancelling exactly, infinities and NaNs) so every path of _Xp_addh
// runs, then multiplications by long doubles and by extended values. Every place's 80 bits, errno, the x87
// status flags, the places past n (a sentinel) and _Xp_mulx's scratch must agree after every operation.
#include <cerrno>
#include <cmath>
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <string>

#include "pc_libc_printf.h"

namespace {
uint64_t g_seed;
uint64_t rnd() {
    g_seed = g_seed * 6364136223846793005ull + 1442695040888963407ull;
    uint64_t z = g_seed;
    z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ull;
    z = (z ^ (z >> 27)) * 0x94d049bb133111ebull;
    return z ^ (z >> 31);
}
uint64_t pick(uint64_t n) { return rnd() % n; }
int g_libc_errno;

using Set = void (*)(long double*, int, long double);
using Add = void (*)(long double*, int, long double);
using Mul = void (*)(long double*, int, long double);
using MulX = void (*)(long double*, int, const long double*, int, long double*);

long double random_value(long double ref);
// (the host's errno is the port's: generating a value must not touch it)
long double random_ld(long double ref) {
    const int saved = errno;
    const long double v = random_value(ref);
    errno = saved;
    return v;
}
long double random_value(long double ref) {
    switch (pick(12)) {
    case 0: return 0.0L;
    case 1: return pick(2) ? INFINITY : -INFINITY;
    case 2: return NAN;
    case 3: return -ref;  // cancels the head exactly
    case 4: return std::ldexp(ref, int(pick(200)) - 100) * (pick(2) ? 1 : -1);
    case 5: return std::ldexp(1.0L + (long double)(rnd() >> 11) / 9007199254740992.0L, int(pick(32768)) - 16384) * (pick(2) ? 1 : -1);
    case 6: return std::ldexp((long double)(int64_t(rnd() >> pick(64))), int(pick(160)) - 80);
    case 7: return (long double)(int64_t(pick(100000000)));
    case 8: return std::ldexp(ref, int(pick(40)) + 28);  // 2^28..2^67 above: the insertion path
    case 9: return std::ldexp(ref, -int(pick(40)) - 28);
    default: {
        long double v;
        uint64_t m = rnd() | uint64_t(1) << 63;
        uint16_t e = uint16_t(0x3FFF + int(pick(200)) - 100) | uint16_t(pick(2) << 15);
        std::memset(&v, 0, sizeof v);
        std::memcpy(&v, &m, 8), std::memcpy(reinterpret_cast<char*>(&v) + 8, &e, 2);
        return v;
    }
    }
}

bool same(const long double* a, const long double* b, int n) {
    for (int i = 0; i < n; ++i)
        if (std::memcmp(&a[i], &b[i], 10)) return false;
    return true;
}
uint16_t x87_status_clear() {
    uint16_t sw;
    asm volatile("fnstsw %0; fnclex" : "=m"(sw));
    return sw & 0x3F;
}
std::string g_report;
std::string dump(const long double* p, int n) {
    std::string s;
    char b[64];
    for (int i = 0; i < n; ++i) {
        uint64_t m;
        uint16_t e;
        std::memcpy(&m, &p[i], 8), std::memcpy(&e, reinterpret_cast<const char*>(&p[i]) + 8, 2);
        std::snprintf(b, sizeof b, " %04x:%016llx", e, (unsigned long long)m);
        s += b;
    }
    return s;
}
}  // namespace

extern "C" {
int* probe_libc_error() { return &g_libc_errno; }
uint64_t probe_libc_error_fn() { return uint64_t(&probe_libc_error); }
const char* probe_report() { return g_report.c_str(); }

uint64_t probe_xp(uint64_t set_a, uint64_t add_a, uint64_t mul_a, uint64_t mulx_a, uint64_t seed, uint64_t count) {
    auto lset = reinterpret_cast<Set>(set_a);
    auto ladd = reinterpret_cast<Add>(add_a);
    auto lmul = reinterpret_cast<Mul>(mul_a);
    auto lmulx = reinterpret_cast<MulX>(mulx_a);
    alignas(16) long double a[8], b[8], qa[8], qb[8], ta[16], tb[16];
    for (uint64_t c = 0; c < count; ++c) {
        g_seed = seed * 0x9E3779B97F4A7C15ull + c;
        const int n = 1 + int(pick(6));
        const long double x0 = random_ld(1.0L + (long double)pick(1000));
        // places past n hold a sentinel neither side may touch
        std::memset(a, 0xA5, sizeof a), std::memset(b, 0xA5, sizeof b);
        std::memset(a, 0, size_t(n) * sizeof *a), std::memset(b, 0, size_t(n) * sizeof *b);
        g_libc_errno = 0, errno = 0;
        x87_status_clear();
        lset(a, n, x0);
        const uint16_t fa0 = x87_status_clear();
        d1::pc_libc::xp_set(b, n, x0);
        const uint16_t fb0 = x87_status_clear();
        std::string trail = "set " + dump(&x0, 1);
        if (!same(a, b, n) || fa0 != fb0) goto bad;
        for (int op = 0, ops = 1 + int(pick(12)); op < ops; ++op) {
            const int kind = int(pick(10));
            int m = 0;
            long double arg = random_ld(a[0] == 0 ? 1.0L : a[pick(uint64_t(n))]);
            if (kind < 7) {
                trail += " | add" + dump(&arg, 1);
                x87_status_clear();
                ladd(a, n, arg);
            } else if (kind < 9) {
                trail += " | mul" + dump(&arg, 1);
                x87_status_clear();
                lmul(a, n, arg);
            } else {
                m = 1 + int(pick(4));
                std::memset(qa, 0, sizeof qa);
                lset(qa, m, random_ld(1.0L));
                if (m > 1 && pick(2)) ladd(qa, m, random_ld(qa[0]) * 1e-12L);
                std::memcpy(qb, qa, sizeof qa);
                std::memset(ta, 0x33, sizeof ta), std::memset(tb, 0x33, sizeof tb);
                trail += " | mulx" + dump(qa, m);
                x87_status_clear();
                lmulx(a, n, qa, m, ta);
            }
            const uint16_t fa = x87_status_clear();
            if (kind < 7) d1::pc_libc::xp_add(b, n, arg);
            else if (kind < 9) d1::pc_libc::xp_mul(b, n, arg);
            else d1::pc_libc::xp_mul_ext(b, n, qb, m, tb);
            const uint16_t fb = x87_status_clear();
            if (!same(a, b, 8) || fa != fb || g_libc_errno != errno || (kind == 9 && std::memcmp(ta, tb, sizeof ta))) {
                trail += " (x87 flags libc " + std::to_string(fa) + " native " + std::to_string(fb) + ")";
                goto bad;
            }
        }
        continue;
    bad:
        g_report = "n " + std::to_string(n) + ": " + trail + "\n libc  " + dump(a, n) + " errno " +
                   std::to_string(g_libc_errno) + "\n native" + dump(b, n) + " errno " + std::to_string(errno);
        return c + 1;
    }
    return 0;
}
}
