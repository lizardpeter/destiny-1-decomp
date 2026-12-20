// The probe for verify_libc_strtod.py's second part: the double-based extended-precision helpers and _Dscale
// of pc_libc_strtod.cpp beside libc.prx's own. Each case starts both sides from the same value and applies the
// same random operations, most of them adds across the exponent range (far above the value, far below,
// cancelling, infinities, NaNs), then products by doubles and extended values, and the sum read back (with a
// random fourth place, the one _Xp_getw reads whatever n is: B0216). Every place, the places past n (a
// sentinel), _Xp_mulx's scratch, errno and the x87 invalid flag must agree after every operation. Then _Dscale
// on random doubles (subnormals included) and exponents around every limit: result bits and return value.
#include <cerrno>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>

#include "pc_libc_strtod.h"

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

using Set = void (*)(double*, int, double);  // (x arrives in xmm0, p and n in rdi / esi, whatever the order)
using Add = void (*)(double*, int, double);
using Mul = void (*)(double*, int, double);
using MulX = void (*)(double*, int, const double*, int, double*);
using Get = double (*)(double*, int);
using Scale = int16_t (*)(double*, int64_t);

double from_bits(uint64_t b) {
    double d;
    std::memcpy(&d, &b, 8);
    return d;
}
uint64_t bits(double d) {
    uint64_t b;
    std::memcpy(&b, &d, 8);
    return b;
}
double random_value(double ref) {
    switch (pick(12)) {
    case 0: return 0.0;
    case 1: return pick(2) ? INFINITY : -INFINITY;
    case 2: return NAN;
    case 3: return -ref;
    case 4: return std::ldexp(ref, int(pick(100)) - 50) * (pick(2) ? 1 : -1);
    case 5: return from_bits(rnd());
    case 6: return double(int64_t(rnd() >> pick(64))) * std::ldexp(1.0, int(pick(80)) - 40);
    case 7: return double(int64_t(pick(1000000000)));
    case 8: return std::ldexp(ref, int(pick(40)) + 22);  // 2^22..2^61 above: the insertion path
    case 9: return std::ldexp(ref, -int(pick(40)) - 22);
    case 10: return from_bits(rnd() >> 12);              // subnormals
    default: return from_bits((rnd() & 0x800FFFFFFFFFFFFFull) | (uint64_t(0x3FF + int(pick(100)) - 50) << 52));
    }
}
double random_ld(double ref) {
    const int saved = errno;
    const double v = random_value(ref);
    errno = saved;
    return v;
}
bool same(const double* a, const double* b, int n) { return std::memcmp(a, b, size_t(n) * 8) == 0; }
uint16_t x87_invalid_clear() {
    uint16_t sw;
    asm volatile("fnstsw %0; fnclex" : "=m"(sw));
    return sw & 1;
}
std::string dump(const double* p, int n) {
    std::string s;
    char b[32];
    for (int i = 0; i < n; ++i) {
        std::snprintf(b, sizeof b, " %016llx", (unsigned long long)bits(p[i]));
        s += b;
    }
    return s;
}
std::string g_report;
}  // namespace

extern "C" {
int* probe_libc_error() { return &g_libc_errno; }
uint64_t probe_libc_error_fn() { return uint64_t(&probe_libc_error); }
const char* probe_report() { return g_report.c_str(); }

uint64_t probe_xp(uint64_t set_a, uint64_t add_a, uint64_t mul_a, uint64_t mulx_a, uint64_t get_a, uint64_t seed,
                  uint64_t count) {
    auto lset = reinterpret_cast<Set>(set_a);
    auto ladd = reinterpret_cast<Add>(add_a);
    auto lmul = reinterpret_cast<Mul>(mul_a);
    auto lmulx = reinterpret_cast<MulX>(mulx_a);
    auto lget = reinterpret_cast<Get>(get_a);
    double a[8], b[8], qa[8], qb[8], ta[16], tb[16];
    for (uint64_t c = 0; c < count; ++c) {
        g_seed = seed * 0x9E3779B97F4A7C15ull + c;
        const int n = 1 + int(pick(6));
        const double x0 = random_ld(1.0 + double(pick(1000)));
        // places past n hold a sentinel neither side may touch
        std::memset(a, 0xA5, sizeof a), std::memset(b, 0xA5, sizeof b);
        // and the places themselves start as the same garbage, so a store _Xp_setw does not make shows
        for (int i = 0; i < n; ++i) a[i] = b[i] = from_bits(rnd());
        g_libc_errno = 0, errno = 0;
        x87_invalid_clear();
        lset(a, n, x0);
        d1::pc_libc::xpd_set(b, n, x0);
        std::string trail = "set" + dump(&x0, 1);
        if (!same(a, b, 8)) goto bad;
        for (int op = 0, ops = 1 + int(pick(12)); op < ops; ++op) {
            const int kind = int(pick(11));
            int m = 0;
            double arg = random_ld(a[0] == 0 ? 1.0 : a[pick(uint64_t(n))]);
            uint16_t fa = 0, fb = 0;
            if (kind < 6) {
                trail += " | add" + dump(&arg, 1);
                x87_invalid_clear();
                ladd(a, n, arg);
                fa = x87_invalid_clear();
                d1::pc_libc::xpd_add(b, n, arg);
            } else if (kind < 8) {
                trail += " | mul" + dump(&arg, 1);
                x87_invalid_clear();
                lmul(a, n, arg);
                fa = x87_invalid_clear();
                d1::pc_libc::xpd_mul(b, n, arg);
            } else if (kind < 10) {
                m = 1 + int(pick(4));
                for (int i = 0; i < 8; ++i) qa[i] = from_bits(rnd() | 1);
                lset(qa, m, random_ld(1.0));
                if (m > 1 && pick(2)) ladd(qa, m, random_ld(qa[0]) * 1e-9);
                std::memcpy(qb, qa, sizeof qa);
                std::memset(ta, 0x33, sizeof ta), std::memset(tb, 0x33, sizeof tb);
                trail += " | mulx" + dump(qa, m);
                x87_invalid_clear();
                lmulx(a, n, qa, m, ta);
                fa = x87_invalid_clear();
                d1::pc_libc::xpd_mul_ext(b, n, qb, m, tb);
            } else {
                // the sum read back, with a random fourth place when n is 3 (B0216)
                if (n == 3 && pick(2)) a[3] = b[3] = random_ld(a[2] == 0 ? 1.0 : a[2]);
                trail += " | get";
                const double ga = lget(a, n), gb = d1::pc_libc::xpd_get(b, n);
                if (bits(ga) != bits(gb)) {
                    trail += " (sums" + dump(&ga, 1) + " /" + dump(&gb, 1) + ")";
                    goto bad;
                }
                if (n == 3) {
                    std::memset(a + 3, 0xA5, 8), std::memset(b + 3, 0xA5, 8);
                }
            }
            fb = x87_invalid_clear();
            if (!same(a, b, 8) || fa != fb || g_libc_errno != errno || (kind >= 8 && kind < 10 && !same(ta, tb, 16))) {
                trail += " (invalid flag libc " + std::to_string(fa) + " native " + std::to_string(fb) + ")";
                goto bad;
            }
        }
        continue;
    bad:
        g_report = "n " + std::to_string(n) + ": " + trail + "\n libc  " + dump(a, 8) + " errno " +
                   std::to_string(g_libc_errno) + "\n native" + dump(b, 8) + " errno " + std::to_string(errno);
        return c + 1;
    }
    return 0;
}

uint64_t probe_scale(uint64_t scale_a, uint64_t seed, uint64_t count) {
    auto lscale = reinterpret_cast<Scale>(scale_a);
    for (uint64_t c = 0; c < count; ++c) {
        g_seed = seed * 0x9E3779B97F4A7C15ull + c;
        double x;
        switch (pick(4)) {
        case 0: x = from_bits(rnd()); break;
        case 1: x = from_bits(rnd() >> 12 | (rnd() & (uint64_t(1) << 63))); break;  // subnormal or zero
        case 2: x = from_bits((rnd() & 0x800FFFFFFFFFFFFFull) | (uint64_t(pick(60)) << 52)); break;
        default: x = from_bits((rnd() & 0x800FFFFFFFFFFFFFull) | (uint64_t(0x7FF - pick(60)) << 52));
        }
        const int16_t e = int16_t((bits(x) >> 52) & 0x7FF);
        int64_t lexp;
        switch (pick(4)) {
        case 0: lexp = int64_t(pick(4401)) - 2200; break;
        case 1: lexp = -int64_t(e) - int64_t(pick(60)) + 2; break;        // around the subnormal limit
        case 2: lexp = 0x7FF - int64_t(e) - int64_t(pick(5)) + 2; break;  // around overflow
        default: lexp = -int64_t(e) - 53 + int64_t(pick(5)) - 2;          // around nothing left
        }
        double xa = x, xb = x;
        const int16_t ra = lscale(&xa, lexp), rb = d1::pc_libc::scale_double(&xb, lexp);
        if (bits(xa) != bits(xb) || ra != rb) {
            char line[200];
            std::snprintf(line, sizeof line, "_Dscale(%016llx, %lld): libc %016llx %d, native %016llx %d",
                          (unsigned long long)bits(x), (long long)lexp, (unsigned long long)bits(xa), ra,
                          (unsigned long long)bits(xb), rb);
            g_report = line;
            return c + 1;
        }
    }
    return 0;
}
}
