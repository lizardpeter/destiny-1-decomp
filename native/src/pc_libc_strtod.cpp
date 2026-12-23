// libc.prx's _Stodx, ported (see pc_libc_strtod.h). Addresses are libc.prx's. A value in the extended-precision
// arithmetic is up to n doubles summed, each holding 26 significant bits below the one above (the last wider).
#include "pc_libc_strtod.h"

#include <cerrno>
#include <cstring>

namespace d1::pc_libc {
namespace {

constexpr uint64_t kSign = uint64_t(1) << 63;
constexpr uint64_t kFrac = (uint64_t(1) << 52) - 1;
constexpr int kConsoleErange = 34;
constexpr int kConsoleEdom = 33;

uint64_t bits(double x) {
    uint64_t b;
    std::memcpy(&b, &x, 8);
    return b;
}
double from_bits(uint64_t b) {
    double x;
    std::memcpy(&x, &b, 8);
    return x;
}
int16_t exp_field(uint64_t b) { return int16_t((b >> 52) & 0x7FF); }
// a * b and a + b with a as the first operand, as libc.prx computes them: when both are NaN the result is a's
// (the compiler would otherwise be free to swap them)
double mul(double a, double b) {
    asm("mulsd %1, %0" : "+x"(a) : "x"(b));
    return a;
}
double add(double a, double b) {
    asm("addsd %1, %0" : "+x"(a) : "x"(b));
    return a;
}

// ---------------------------------------------------------------- double helpers
// _Dnorm (0x27ca0): a subnormal's fraction shifted up until bit 52 would be set (that bit then dropped, the
// exponent field left 0); returns 1 - the shift, or 1 for a zero (left signed zero).
int16_t d_norm(double& x) {
    const uint64_t b = bits(x);
    uint64_t m = b & kFrac;
    if (m == 0) {
        x = from_bits(b & kSign);
        return 1;
    }
    int16_t e = 1;
    while (!(m >> 52)) m <<= 1, --e;
    x = from_bits((b & kSign) | (m & kFrac));
    return e;
}
// _Dtest (0x2ab10): 2 NaN, 1 infinity, 0 zero, -1 normal, -2 subnormal
int16_t d_test(double x) {
    const uint64_t b = bits(x);
    if (exp_field(b) == 0x7FF) return (b & kFrac) ? 2 : 1;
    if (!(b & ~kSign)) return 0;
    return exp_field(b) ? -1 : -2;
}
// _Dunscale (0x60e70): x scaled to [0.5, 1) with its binary exponent in *exp: 2 NaN, 1 infinity, 0 zero
// (exp 0), -1 otherwise.
int16_t d_unscale(int16_t* exp, double& x) {
    int16_t e = exp_field(bits(x));
    if (e == 0) {
        e = d_norm(x);
        if (e > 0) {
            *exp = 0;
            return 0;
        }
    } else if (e == 0x7FF) {
        *exp = 0;
        return (bits(x) & kFrac) ? 2 : 1;
    }
    x = from_bits((bits(x) & (kSign | kFrac)) | (uint64_t(0x3FE) << 52));
    *exp = int16_t(e - 0x3FE);
    return -1;
}
// _Dint (0x2a990): the fraction below binary exponent `keep` (counted from the value's own) cleared; -1 when
// anything was cleared, 0 when not (or zero), 1 infinity, 2 NaN.
int16_t d_int(double& x, int16_t keep) {
    const uint64_t b = bits(x);
    const int16_t e = exp_field(b);
    if (e == 0x7FF) return (b & kFrac) ? 2 : 1;
    if (!(b & ~kSign)) return 0;
    const int16_t n = int16_t(int16_t(0x433 - e) - keep);
    if (n < 1) return 0;
    if (n > 0x34) {
        x = from_bits(b & kSign);
        return -1;
    }
    const uint64_t mask = (uint64_t(1) << n) - 1;
    x = from_bits(b & ~mask);
    return (b & mask) ? -1 : 0;
}
// _Dscale (0x20b50): x times 2^lexp, a subnormal result rounded to nearest even; 0 zero, 1 infinity (and
// overflow), 2 NaN, -1 otherwise.
int16_t d_scale(double& x, int64_t lexp) {
    int16_t e = exp_field(bits(x));
    if (e == 0) {
        e = d_norm(x);
        if (e > 0) return 0;
    } else if (e == 0x7FF) {
        return (bits(x) & kFrac) ? 2 : 1;
    }
    const uint64_t b = bits(x);
    if (lexp > 0 && 0x7FF - int64_t(e) <= lexp) {
        x = from_bits((b & kSign) | (uint64_t(0x7FF) << 52));
        return 1;
    }
    if (-int64_t(e) < lexp) {
        const uint16_t field = uint16_t(uint16_t(int16_t(lexp) + e) << 4);
        x = from_bits((b & (kSign | kFrac)) | (uint64_t(field) << 48));
        return -1;
    }
    // a subnormal result: the fraction with its leading bit shifted down, rounded half to even
    const int64_t xchar = int64_t(e) - 1 + lexp;
    if (uint64_t(xchar) < uint64_t(-53)) {
        x = from_bits(b & kSign);
        return 0;
    }
    const int sh = int(-xchar);
    const uint64_t m = (b & kFrac) | (uint64_t(1) << 52);
    uint64_t q = m >> sh;
    const uint64_t rem = m & ((uint64_t(1) << sh) - 1), half = uint64_t(1) << (sh - 1);
    if (rem > half || (rem == half && (q & 1))) ++q;
    x = from_bits((b & kSign) | q);
    return q ? -1 : 0;
}
// _Feraise (0x2b0b0) for FE_INVALID: the flag in the x87 status word and MXCSR (libc.prx's feraiseexcept,
// 0x314f0), errno EDOM
void raise_invalid() {
    struct { uint16_t cw, r0, sw, r1; uint32_t rest[5]; } env;
    uint32_t mxcsr;
    asm volatile("fnstenv %0" : "=m"(env));
    env.sw |= 1;
    asm volatile("fldenv %0" : : "m"(env));
    asm volatile("stmxcsr %0" : "=m"(mxcsr));
    mxcsr |= 1;
    asm volatile("ldmxcsr %0; fwait" : : "m"(mxcsr));
    errno = kConsoleEdom;
}
constexpr double kNan = __builtin_nan("");  // libc.prx's NaN (0x80ac0): 7ff8000000000000

// ---------------------------------------------------------------- extended precision (_Xp_*)
// _Xp_setw (0x2ea60): up to three places, each cut to 26 bits from its value scaled to [0.5, 1)
void xp_setw(double* p, int n, double x) {
    if (n <= 0) return;
    double head = x;
    int16_t exp = 0;
    const int16_t code = n == 1 ? 0 : d_unscale(&exp, head);
    if (n == 1 || code == 0) {
        p[0] = head;
        return;
    }
    if (code > 0) {
        p[0] = head, p[1] = 0;
        return;
    }
    d_int(head, 26);
    d_scale(head, exp);
    p[0] = head;
    double rem = x - head;
    p[1] = rem;
    if (n < 3 || rem == 0) {
        if (n > 2) p[2] = 0;
        return;
    }
    d_unscale(&exp, p[1]);
    d_int(p[1], 26);
    d_scale(p[1], exp);
    rem = rem - p[1];
    p[2] = rem;
    if (n > 3 && rem != 0) p[3] = 0;
}
void xp_setn(double* p, int n, int64_t v) { xp_setw(p, n, double(v)); }  // _Xp_setn (0x2f200)
void xp_movx(double* p, int n, const double* q) { std::memcpy(p, q, size_t(n) * 8); }  // _Xp_movx (0x2f220)
// _Xp_getw (0x2e9b0): the places summed. With three non-zero places it also reads a fourth, p[3], whatever n
// is, and folds it in as a sticky bit (B0216: no n = 3 operation writes it; on the console it is stale stack).
double xp_getw(double* p, int n) {
    if (n == 0) return 0;
    if (n == 1) return p[0];
    double a = p[0];
    if (a == 0) return a;
    double b = p[1];
    if (b == 0) return a;
    if (n != 2) {
        double c = p[2];
        if (c != 0) {
            const double s = add(a, b);
            if (p[3] != 0) {
                uint64_t w = bits(p[2]) | 1;
                p[2] = from_bits(w);
                c = p[2], a = p[0], b = p[1];
            }
            if (s - a == b) return add(s, c);
            b = add(b, c);
        }
    }
    return add(a, b);
}
void shift_down(double* p, int n, int from) {  // (the places after `from` move up one, the last cleared)
    for (int m = from + 1; m < n; ++m) {
        const double v = p[m];
        p[m - 1] = v;
        if (v == 0) break;
    }
    p[n - 1] = 0;
}
// _Xp_addh (0x2ebc0): x added in
void xp_addh(double* p, int n, double x0) {
    if (n == 0) return;
    double x = x0, xs = x0;
    int16_t xexp;
    const int16_t code = d_unscale(&xexp, xs);
    if (code > 0) {
        const int16_t c0 = code == 2 ? 0 : d_test(p[0]);
        if (code == 2 || c0 < 1) {
            p[0] = x;
        } else if (c0 != 2 && int64_t(bits(x) ^ bits(p[0])) < 0) {
            raise_invalid();
            p[0] = kNan;
            if (n > 1) p[1] = 0;
        }
        return;
    }
    if (code == 0 || n <= 0) return;
    int k = 0;
    int64_t prevexp = 0x800;
    do {
        double* pk = &p[k];
        double y = *pk;
        int16_t yexp;
        int64_t d;
        for (;;) {
            const int16_t c = d_unscale(&yexp, y);
            if (c > 0) return;
            if (c == 0) {
                *pk = x;
                if (k + 1 < n) p[k + 1] = 0;
                return;
            }
            d = int64_t(yexp) - int64_t(xexp);
            if (d > -26 || x == 0) break;
            // x is far above this place: it goes in before it
            int i = k + 1;
            while (i < n && p[i] != 0) ++i;
            if (i < n - 1) ++i;
            else if (i == n) --i;
            for (int m = i; m > k; --m) p[m] = p[m - 1];
            *pk = x;
            y = x;
            x = 0;
        }
        if (d < 26 || x == 0) {
            const double s = add(x, *pk);
            *pk = s;
            double v = s;
            if (s == 0) {
                shift_down(p, n, k);
                v = *pk;
                if (v == 0) return;
            }
            x = v;
            d_unscale(&xexp, x);
            if (prevexp - 26 < int64_t(xexp)) {
                // more bits than this place holds below the one above: the head moves up a place
                d_int(x, int16_t(xexp - int16_t(prevexp - 26)));
                d_scale(x, xexp);
                const double r = *pk - x;
                *pk = r;
                if (r == 0) shift_down(p, n, k);
                if (k - 1 == 0) {
                    k = 0, prevexp = 0x800;
                } else {
                    double above = p[k - 2];
                    int16_t aexp;
                    d_unscale(&aexp, above);
                    k = k - 1, prevexp = aexp;
                }
            } else {
                const int old = k++;
                if (k == n) return;
                double whole = p[old];
                int16_t wexp;
                d_unscale(&wexp, p[old]);
                d_int(p[old], 26);
                d_scale(p[old], wexp);
                x = whole - p[old];
                double s2 = x == 0 ? p[old] : x;
                prevexp = wexp;
                d_unscale(&xexp, s2);
            }
        } else {
            ++k;
            prevexp = yexp;
        }
    } while (k < n);
}
// _Xp_mulh (0x2f010): times x
void xp_mulh(double* p, int n, double x) {
    if (n <= 0) return;
    double buf[4];
    buf[0] = mul(x, p[0]);
    const int16_t code = d_test(buf[0]);
    if (code >= 0) {
        if (code == 2) raise_invalid();
        p[0] = buf[0];
        if (code > 0 && n > 1) p[1] = 0;
        return;
    }
    p[0] = 0;
    int j = 1;
    for (int k = 0; k < n; ++k) {
        for (; j < 4; ++j) {
            const int i = k + j;
            if (i >= n || p[i] == 0) {
                buf[j] = 0;
                j = 8;
                break;
            }
            buf[j] = mul(p[i], x);
            p[i] = 0;
        }
        if (buf[0] == 0) return;
        double t = buf[0];
        int16_t e;
        d_unscale(&e, t);
        d_int(t, 26);
        d_scale(t, e);
        xp_addh(p, n, t);
        xp_addh(p, n, buf[0] - t);
        for (int i = 1; i < j; ++i) {
            const double v = buf[i];
            buf[i - 1] = v;
            if (v == 0) break;
        }
        --j;
    }
}
// _Xp_mulx (0x2f390): times the extended value q (m places), with ptemp's 2n places as scratch
void xp_mulx(double* p, int n, const double* q, int m, double* ptemp) {
    if (n == 0 || m == 0) return;
    if (q[0] == 0 || q[1] == 0) {
        xp_mulh(p, n, q[0]);
        return;
    }
    xp_movx(ptemp, n, p);
    xp_mulh(p, n, q[0]);
    for (int j = 1; j < m; ++j) {
        if (q[j] == 0) return;
        double* t = ptemp + n;
        xp_movx(t, n, ptemp);
        xp_mulh(t, n, q[j]);
        for (int i = 0; i < n; ++i) {
            if (t[i] == 0) break;
            xp_addh(p, n, t[i]);
        }
    }
}
// _Xp_addx (0x2f250): plus the extended value q (m places)
void xp_addx(double* p, int n, const double* q, int m) {
    for (int i = 0; i < m; ++i) {
        if (q[i] == 0) return;
        xp_addh(p, n, q[i]);
    }
}

// _Dtento (0x20df0): the extended value times 10^n, as a double; ERANGE (and *perr bit 0) when that is zero
// or infinite
double d_tento(double* xp, int64_t n, int32_t* perr) {
    if (n == 0 || xp[0] == 0) return xp_getw(xp, 3);
    double pw[4] = {}, t[4] = {}, tmp[8] = {};
    if (n < 1) {
        // 0.1 in three places (libc.prx 0x80de0)
        static const uint64_t kTenth[3] = {0x3FB9999980000000, 0x3E39999990000000, 0x3CA3333330000000};
        for (int i = 0; i < 3; ++i) pw[i] = from_bits(kTenth[i]);
        n = -n;
    } else {
        xp_setw(pw, 3, 10.0);
    }
    for (;;) {
        if (n & 1) xp_mulx(xp, 3, pw, 3, tmp);
        n >>= 1;
        if (n == 0) break;
        xp_movx(t, 3, pw);
        xp_mulx(pw, 3, t, 3, tmp);
    }
    const double d = xp_getw(xp, 3);
    if (d == 0 || d == __builtin_inf() || d == -__builtin_inf()) {
        errno = kConsoleErange;
        if (perr) *perr |= 1;
    }
    return d;
}

// ---------------------------------------------------------------- parsing
// The C locale's character classes (libc.prx's _Getpctype table, 0x7fef2): none above 0x7f.
bool c_space(uint8_t c) { return c == ' ' || (c >= '\t' && c <= '\r'); }  // (class bits 0x144)
bool c_digit(uint8_t c) { return c >= '0' && c <= '9'; }                     // (0x20)
bool c_xdigit(uint8_t c) { return c_digit(c) || ((c | 0x20) >= 'a' && (c | 0x20) <= 'f'); }  // (1)
bool c_alnum(uint8_t c) { return c_digit(c) || ((c | 0x20) >= 'a' && (c | 0x20) <= 'z'); }   // (0x232)
// The hex digit set and values _Stoxflt searches (0x805e0, values 0x20 bytes on): -1 for none. (The search is
// memchr over the 22 digits: a NUL is not found.)
int hex_value(uint8_t c) {
    static const char kDigits[] = "0123456789abcdefABCDEF";
    const void* f = c ? std::memchr(kDigits, c, 22) : nullptr;
    if (!f) return -1;
    const int i = int(static_cast<const char*>(f) - kDigits);
    return i < 16 ? i : i - 6;
}
constexpr uint8_t kDecimalPoint = '.';  // localeconv()->decimal_point[0] in the C locale

// _Stopfx (0x1b140): white space and a sign skipped; 1 decimal, 2 hex (s after its 0x), 3 infinity, 4 NaN, 0
// neither (s at the start), plus 8 for a minus sign (lost by the NaN form and the failed ones). For the
// infinity and NaN forms *end is set too.
uint32_t prefix(const uint8_t** ps, char** end) {
    const uint8_t* s = *ps;
    while (c_space(*s)) ++s;
    uint32_t code = 0;
    if (*s == '+') ++s;
    else if (*s == '-') code = 8, ++s;
    const uint8_t c = *s;
    const uint8_t* p;
    if (c == '0' && (s[1] | 0x20) == 'x') {
        p = s + 2;
        if (*p == '.') p = s + 3;
        if (c_xdigit(*p)) {
            *ps = s + 2;
            return code | 2;
        }
    } else if (c == 'I' || c == 'i') {
        if ((s[1] | 0x20) == 'n' && (s[2] | 0x20) == 'f') {
            code |= 3;
            p = s + 3;
            if ((s[3] | 0x20) == 'i' && (s[4] | 0x20) == 'n' && (s[5] | 0x20) == 'i' && (s[6] | 0x20) == 't' &&
                (s[7] | 0x20) == 'y')
                p = s + 8;
        } else {
            p = *ps, code = 0;
        }
        if (end) *end = const_cast<char*>(reinterpret_cast<const char*>(p));
        *ps = p;
        return code;
    } else if (c == 'N' || c == 'n') {
        if ((s[1] | 0x20) == 'a' && (s[2] | 0x20) == 'n') {
            code = 4;
            p = s + 3;
            if (s[3] == '(') {
                const uint8_t* q = s + 5;
                while (c_alnum(q[-1]) || q[-1] == '_') ++q;
                if (q[-1] == ')') p = q;
            }
        } else {
            p = *ps, code = 0;
        }
        if (end) *end = const_cast<char*>(reinterpret_cast<const char*>(p));
        *ps = p;
        return code;
    }
    *ps = s;
    return code | 1;
}

// _Stoflt (0x1a870): the decimal digits from s, at most maxsig * 9 (capped at 45) significant; lo[0] the
// power of ten, lo[1..] the digits in chunks of 9; returns the chunks (0 when no digit); *end past the
// numeral, or s0.
int digits_decimal(const uint8_t* s0, const uint8_t* s, char** end, int64_t* lo, int maxsig) {
    lo[0] = lo[1] = 0;
    bool seen = false;
    while (*s == '0') seen = true, ++s;
    const int cap = maxsig * 9 < 0x2E ? maxsig * 9 : 0x2D;
    char buf[48];
    int nd = 0;
    if (c_digit(*s)) {
        seen = true;
        for (; c_digit(*s); ++s) {
            if (cap < nd) ++lo[0];
            else buf[nd++] = char(*s - '0');
        }
    }
    if (*s == kDecimalPoint) ++s;
    if (nd == 0 && *s == '0') {
        seen = true;
        for (; *s == '0'; ++s) --lo[0];
    }
    for (; c_digit(*s); ++s) {
        seen = true;
        if (nd <= cap) buf[nd++] = char(*s - '0'), --lo[0];
    }
    if (cap < nd) {
        // the digit past the last kept one rounds it up (no carry: it can become 10)
        if (buf[cap] > 4) ++buf[cap - 1];
        ++lo[0];
        nd = cap;
    }
    for (; nd > 0 && buf[nd - 1] == 0; --nd) ++lo[0];
    if (nd == 0) buf[0] = 0, nd = 1;
    int chunks = 0;
    if (seen) {
        int phase = (nd / 9) * 9 - nd + 9;
        chunks = phase % 9 != 0;
        for (int i = 0; i < nd; ++i, ++phase) {
            if (phase % 9 == 0) lo[++chunks] = buf[i];
            else lo[chunks] = buf[i] + lo[chunks] * 10;
        }
        if ((*s | 0x20) == 'e') {
            const uint8_t* q = s + 1;
            uint8_t sign = '+';
            if (*q == '+' || *q == '-') sign = *q++;
            int64_t e = 0;
            for (; c_digit(*q); ++q) {
                if (e < 100000000) e = e * 10 + (*q - '0');
                s = q + 1;
            }
            lo[0] += sign == '-' ? -e : e;
        }
    }
    if (end) *end = const_cast<char*>(reinterpret_cast<const char*>(seen ? s : s0));
    return seen ? chunks : 0;
}

// _Stoxflt (0x1b800): the hex digits from s, at most maxsig * 7 (capped at 35) significant; lo[0] the power
// of two, lo[1..] the digits in chunks of 7; as digits_decimal.
int digits_hex(const uint8_t* s0, const uint8_t* s, char** end, int64_t* lo, int maxsig) {
    lo[0] = lo[1] = 0;
    bool seen = false;
    while (*s == '0') seen = true, ++s;
    const int cap = maxsig * 7 < 0x24 ? maxsig * 7 : 0x23;
    char buf[48];
    int nd = 0;
    for (int v; (v = hex_value(*s)) >= 0; ++s) {
        seen = true;
        if (cap < nd) ++lo[0];
        else buf[nd++] = char(v);
    }
    if (*s == kDecimalPoint) ++s;
    if (nd == 0 && *s == '0') {
        seen = true;
        for (; *s == '0'; ++s) --lo[0];
    }
    if (hex_value(*s) >= 0) {
        seen = true;
        for (int v; (v = hex_value(*s)) >= 0; ++s)
            if (nd <= cap) buf[nd++] = char(v), --lo[0];
    }
    if (cap < nd) {
        if (buf[cap] > 7) ++buf[cap - 1];  // (no carry: it can become 16)
        ++lo[0];
        nd = cap;
    }
    for (; nd > 0 && buf[nd - 1] == 0; --nd) ++lo[0];
    if (nd == 0) buf[0] = 0, nd = 1;
    lo[0] = int64_t(uint64_t(lo[0]) << 2);
    int chunks = 0;
    if (seen) {
        int phase = 7 - nd % 7;
        chunks = phase % 7 != 0;
        for (int i = 0; i < nd; ++i, ++phase) {
            if (phase % 7 == 0) lo[++chunks] = buf[i];
            else lo[chunks] = buf[i] + lo[chunks] * 16;
        }
        if ((*s | 0x20) == 'p') {
            const uint8_t* q = s + 1;
            uint8_t sign = '+';
            if (*q == '+' || *q == '-') sign = *q++;
            int64_t e = 0;
            for (; c_digit(*q); ++q) {
                if (e < 100000000) e = e * 10 + (*q - '0');
                s = q + 1;
            }
            lo[0] += sign == '-' ? -e : e;
        }
    }
    if (end) *end = const_cast<char*>(reinterpret_cast<const char*>(seen ? s : s0));
    return seen ? chunks : 0;
}

// _Stodx's value: the chunks in base `chunk` (1e9 or 2^28) in three places
void build(double* x, const int64_t* lo, int chunks, double chunk) {
    double pw[4] = {}, t[4] = {}, tmp[8] = {};
    xp_setw(pw, 3, chunk);
    if (chunks == 0) {
        xp_setw(x, 3, 0);
        return;
    }
    xp_setn(x, 3, lo[1]);
    for (int i = 1; i < chunks; ++i) {
        xp_mulx(x, 3, pw, 3, tmp);
        xp_setn(t, 3, lo[i + 1]);
        xp_addx(x, 3, t, 3);
    }
}

}  // namespace

double read_double_checked(const char* s0, char** end, int64_t pten, int32_t* perr) {
    const uint8_t* s = reinterpret_cast<const uint8_t*>(s0);
    const uint8_t* const start = s;
    const uint32_t code = prefix(&s, end);
    if (perr) *perr = 0;
    double d;
    // (the fourth place _Xp_getw reads is zero here: B0216)
    double x[4] = {};
    int64_t lo[4] = {};
    switch (code & ~8u) {
    case 1: {
        const int n = digits_decimal(start, s, end, lo, 2);
        build(x, lo, n, 1e9);
        d = d_tento(x, pten + lo[0], perr);
        break;
    }
    case 2: {
        const int n = digits_hex(start, s, end, lo, 2);
        build(x, lo, n, 268435456.0);
        d = d_tento(x, pten, perr);
        d_scale(d, lo[0]);
        break;
    }
    case 3: d = __builtin_inf(); break;
    case 4: d = kNan; break;
    default: d = 0;
    }
    if (code & 8) d = from_bits(bits(d) ^ kSign);
    return d;
}

uint32_t numeral_prefix(const uint8_t** s, char** end) { return prefix(s, end); }
int read_digits_decimal(const uint8_t* s0, const uint8_t* s, char** end, int64_t* lo, int maxsig) {
    return digits_decimal(s0, s, end, lo, maxsig);
}
int read_digits_hex(const uint8_t* s0, const uint8_t* s, char** end, int64_t* lo, int maxsig) {
    return digits_hex(s0, s, end, lo, maxsig);
}

void xpd_set(double* p, int n, double x) { xp_setw(p, n, x); }
void xpd_add(double* p, int n, double x) { xp_addh(p, n, x); }
void xpd_mul(double* p, int n, double x) { xp_mulh(p, n, x); }
void xpd_mul_ext(double* p, int n, const double* q, int m, double* scratch) { xp_mulx(p, n, q, m, scratch); }
double xpd_get(double* p, int n) { return xp_getw(p, n); }
int16_t scale_double(double* x, int64_t lexp) { return d_scale(*x, lexp); }

double read_double_scaled(const char* s, char** end, int64_t pten) { return read_double_checked(s, end, pten, nullptr); }
double read_double(const char* s, char** end) { return read_double_checked(s, end, 0, nullptr); }

}  // namespace d1::pc_libc
