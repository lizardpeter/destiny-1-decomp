// libc.prx's formatted output, ported function by function from its machine code (pc_libc_printf.h). Names
// are Dinkumware's (the library's own, from its exports and its message strings); each function names the
// libc.prx address it reproduces. Long double is the x87 80-bit format on the console and on both PC hosts,
// and the arithmetic is done in it with the control word libc.prx runs under (64-bit precision, round to
// nearest), so every intermediate value is the console's.
#include "pc_libc_printf.h"

#include <cerrno>
#include <cstdio>
#include <cstring>

namespace d1::pc_libc {
namespace {

static_assert(sizeof(long double) == 16, "the x87 80-bit long double, in 16 bytes");

// A long double seen as Dinkumware sees it: four 16-bit mantissa words (w[3] the top, with the explicit
// integer bit) and the sign / exponent word w[4].
union Ld {
    long double v;
    uint16_t w[8];
};
static_assert(sizeof(Ld) == 16);

// ---------------------------------------------------------------- 80-bit helpers
bool mantissa_zero(const Ld& x) { return !x.w[3] && !x.w[2] && !x.w[1] && !x.w[0]; }
bool nan_bits(const Ld& x) { return (x.w[3] & 0x7FFF) || x.w[2] || x.w[1] || x.w[0]; }
uint64_t mantissa(const Ld& x) {
    return uint64_t(x.w[0]) | uint64_t(x.w[1]) << 16 | uint64_t(x.w[2]) << 32 | uint64_t(x.w[3]) << 48;
}
void set_mantissa(Ld& x, uint64_t m) {
    x.w[0] = uint16_t(m), x.w[1] = uint16_t(m >> 16), x.w[2] = uint16_t(m >> 32), x.w[3] = uint16_t(m >> 48);
}

// _LDnorm (0x282c0): the mantissa shifted up until its top bit is set; minus the shift. (Not called on zero.)
int16_t ld_norm(Ld& x) {
    const uint64_t m = mantissa(x);
    const int shift = __builtin_clzll(m);
    set_mantissa(x, m << shift);
    return int16_t(-shift);
}
// _LDunscale (0x253e0): x scaled to [0.5, 1) with its binary exponent in *exp: 2 NaN, 1 infinity (exp 0),
// 0 zero (exp 0), -1 otherwise.
int16_t ld_unscale(int16_t* exp, Ld& x) {
    const uint16_t e = x.w[4] & 0x7FFF;
    if (e == 0x7FFF) {
        *exp = 0;
        return nan_bits(x) ? 2 : 1;
    }
    if (mantissa_zero(x)) {
        *exp = 0;
        return 0;
    }
    const int16_t n = ld_norm(x);
    x.w[4] = uint16_t((x.w[4] & 0x8000) | 0x3FFE);
    *exp = int16_t((e == 0 ? -0x3FFD : int(e) - 0x3FFE) + n);
    return -1;
}
// _LDtest (0x2cc40): 0 zero, 1 infinity, 2 NaN, -1 normal, -2 subnormal (or no integer bit)
int16_t ld_test(const Ld& x) {
    const uint16_t e = x.w[4] & 0x7FFF;
    if (e == 0x7FFF) return nan_bits(x) ? 2 : 1;
    if (e == 0 && mantissa_zero(x)) return 0;
    return int16_t((x.w[3] >> 15) | 0xFFFE);
}
// _LDint (0x2cac0): the fraction below binary exponent `keep` (counted from the value's own) cleared; -1 when
// any bit was set, 0 when none, 1 / 2 for infinity / NaN.
int16_t ld_int(Ld& x, int16_t keep) {
    const uint16_t e = x.w[4] & 0x7FFF;
    if (e == 0x7FFF) return nan_bits(x) ? 2 : 1;
    if (mantissa_zero(x)) return 0;
    const int16_t bits = int16_t(0x403E - e - keep);
    if (bits <= 0) return 0;
    if (bits >= 0x40) {
        x.w[4] &= 0x8000;
        set_mantissa(x, 0);
        return -1;
    }
    const uint64_t m = mantissa(x), mask = (uint64_t(1) << bits) - 1;
    set_mantissa(x, m & ~mask);
    return (m & mask) ? -1 : 0;
}
// _LDscale (0x247b0): x times 2^lexp, rounding a subnormal result to nearest even; 0 zero, 1 infinity (and
// overflow), 2 NaN, -1 otherwise.
int16_t ld_scale(Ld& x, int64_t lexp) {
    const uint16_t e = x.w[4] & 0x7FFF;
    if (e == 0x7FFF) return nan_bits(x) ? 2 : 1;
    if (mantissa_zero(x)) {
        x.w[4] &= 0x8000;
        return 0;
    }
    int16_t xchar = int16_t((e == 0 ? 1 : e) + ld_norm(x));
    if (lexp > 0 && 0x7FFF - int64_t(xchar) <= lexp) {
        const bool negative = int16_t(x.w[4]) < 0;
        Ld inf;
        inf.w[0] = inf.w[1] = inf.w[2] = 0, inf.w[3] = 0x8000, inf.w[4] = 0x7FFF;
        x.v = negative ? -inf.v : inf.v;
        return 1;
    }
    const uint16_t sign = x.w[4] & 0x8000;
    if (-int64_t(xchar) < lexp) {
        x.w[4] = uint16_t(sign | uint16_t(int16_t(lexp) + xchar));
        return -1;
    }
    x.w[4] = sign;
    const uint64_t shift = uint64_t(int64_t(xchar) - 1 + lexp);
    if (shift < uint64_t(-64)) {  // (below -64)
        set_mantissa(x, 0);
        return 0;
    }
    int16_t k = int16_t(shift);
    uint16_t sticky = 0;
    while (k <= -16) {  // whole words
        sticky = uint16_t((sticky != 0) | x.w[0]);
        x.w[0] = x.w[1], x.w[1] = x.w[2], x.w[2] = x.w[3], x.w[3] = 0;
        k = int16_t(k + 16);
    }
    if (k != 0) {
        const int r = -k, l = 16 - r;
        const uint16_t w0 = x.w[0];
        x.w[0] = uint16_t(x.w[1] << l | w0 >> r);
        sticky = uint16_t((sticky != 0) | uint16_t(w0 << l));
        x.w[1] = uint16_t(x.w[2] << l | x.w[1] >> r);
        x.w[2] = uint16_t(x.w[3] << l | x.w[2] >> r);
        x.w[3] = uint16_t(x.w[3] >> r);
    }
    if (sticky > 0x8000 || (sticky == 0x8000 && (x.w[0] & 1))) {
        if (++x.w[0] == 0 && ++x.w[1] == 0 && ++x.w[2] == 0 && ++x.w[3] == 0x8000) {
            x.w[4] = uint16_t(sign | 1);
            return -1;
        }
    }
    return mantissa_zero(x) ? 0 : -1;
}
// _Feraise (0x2b0b0) for FE_INVALID, as _Xp_* raise it: libc.prx's feraiseexcept (0x314f0) sets the flag in
// both the x87 status word (its environment stored, the bit or'ed in, loaded back) and MXCSR, then errno
// EDOM. (The host's feraiseexcept sets only one of them.)
void raise_invalid() {
    struct { uint16_t cw, r0, sw, r1; uint32_t rest[5]; } env;
    uint32_t mxcsr;
    asm volatile("fnstenv %0" : "=m"(env));
    env.sw |= 1;
    asm volatile("fldenv %0" : : "m"(env));
    asm volatile("stmxcsr %0" : "=m"(mxcsr));
    mxcsr |= 1;
    asm volatile("ldmxcsr %0; fwait" : : "m"(mxcsr));
    errno = EDOM;
}

// ---------------------------------------------------------------- extended precision (_Xp_*)
// A value held as up to n long doubles of 32 significant bits each (the last one wider), summed.
// _Xp_setw (0x2d340)
void xp_setw(Ld* p, int n, long double x) {
    Ld x0;
    x0.v = x;
    if (n <= 0) return;
    if (n == 1) {
        p[0].v = x;
        return;
    }
    int16_t exp;
    const int16_t code = ld_unscale(&exp, x0);
    if (code == 0) {
        p[0].v = x0.v;
    } else if (code > 0) {
        p[0].v = x0.v, p[1].v = 0;
    } else {
        ld_int(x0, 32);
        ld_scale(x0, exp);
        p[0].v = x0.v;
        p[1].v = x - x0.v;
        if (n >= 3) p[2].v = 0;
    }
}
void xp_movx(Ld* p, int n, const Ld* q) { std::memcpy(p, q, size_t(n) * sizeof(Ld)); }  // _Xp_movx (0x2db00)
void shift_down(Ld* p, int n, int from) {  // (the components after `from` move up one place, the last cleared)
    for (int m = from + 1; m < n; ++m) {
        const long double v = p[m].v;
        p[m - 1].v = v;
        if (v == 0) break;
    }
    p[n - 1].v = 0;
}
// _Xp_addh (0x2d410): x added in
void xp_addh(Ld* p, int n, long double x0) {
    Ld x, xs;
    x.v = x0, xs.v = x0;
    if (n == 0) return;
    int16_t xexp;
    const int16_t code = ld_unscale(&xexp, xs);
    if (code > 0) {
        const int16_t c0 = code == 2 ? 0 : ld_test(p[0]);
        if (code == 2 || c0 < 1) {
            p[0].v = x.v;
        } else if (c0 != 2) {
            if (int16_t(x.w[4] ^ p[0].w[4]) < 0) {
                raise_invalid();
                Ld nan;
                nan.w[0] = nan.w[1] = nan.w[2] = 0, nan.w[3] = 0xC000, nan.w[4] = 0x7FFF;
                p[0].v = nan.v;
                if (n > 1) p[1].v = 0;
            }
        }
        return;
    }
    if (code == 0 || n <= 0) return;
    int k = 0;
    int64_t prevexp = 0x8000;
    do {
        Ld* pk = &p[k];
        Ld y;
        y.v = pk->v;
        int16_t yexp;
        int64_t d;
        for (;;) {
            const int16_t c = ld_unscale(&yexp, y);
            if (c > 0) return;
            if (c == 0) {
                pk->v = x.v;
                if (k + 1 < n) p[k + 1].v = 0;
                return;
            }
            d = int64_t(yexp) - int64_t(xexp);
            if (d > -32 || x.v == 0) break;
            // x is far above this component: it goes in before it
            int i = k + 1;
            for (;;) {
                if (i >= n) break;
                const long double v = p[i].v;
                if (v == 0) break;
                ++i;
            }
            if (i < n - 1) ++i;
            else if (i == n) --i;
            for (int m = i; m > k; --m) p[m].v = p[m - 1].v;
            pk->v = x.v;
            y.v = x.v;
            x.v = 0;
        }
        if (d < 32 || x.v == 0) {
            const long double s = pk->v + x.v;
            pk->v = s;
            if (s == 0) {
                shift_down(p, n, k);
                if (pk->v == 0) return;
            }
            x.v = pk->v;
            ld_unscale(&xexp, x);
            if (prevexp - 32 < int64_t(xexp)) {
                // more bits than this place holds below the one above: the head moves up a place
                ld_int(x, int16_t(xexp - int16_t(prevexp - 32)));
                ld_scale(x, xexp);
                const long double r = pk->v - x.v;
                pk->v = r;
                if (r == 0) shift_down(p, n, k);
                if (k - 1 == 0) {
                    k = 0, prevexp = 0x8000;
                } else {
                    Ld above;
                    above.v = p[k - 2].v;
                    int16_t aexp;
                    ld_unscale(&aexp, above);
                    k = k - 1, prevexp = aexp;
                }
            } else {
                const int old = k++;
                if (k == n) return;
                Ld whole;
                whole.v = p[old].v;
                int16_t wexp;
                ld_unscale(&wexp, p[old]);
                ld_int(p[old], 32);
                ld_scale(p[old], wexp);
                x.v = whole.v - p[old].v;
                Ld s2;
                s2.v = x.v != 0 ? x.v : p[old].v;
                prevexp = wexp;
                ld_unscale(&xexp, s2);
            }
        } else {
            ++k;
            prevexp = yexp;
        }
    } while (k < n);
}
// _Xp_mulh (0x2d880): times x
void xp_mulh(Ld* p, int n, long double x) {
    if (n <= 0) return;
    Ld buf[4];
    buf[0].v = p[0].v * x;
    const int16_t code = ld_test(buf[0]);
    if (code >= 0) {
        if (code == 2) raise_invalid();
        p[0].v = buf[0].v;
        if (code > 0 && n >= 2) p[1].v = 0;
        return;
    }
    p[0].v = 0;
    int j = 1;
    for (int k = 0; k < n; ++k) {
        for (; j < 4; ++j) {
            const int i = j + k;
            if (i >= n || p[i].v == 0) {
                buf[j].v = 0;
                j = 8;
                break;
            }
            buf[j].v = p[i].v * x;
            p[i].v = 0;
        }
        if (buf[0].v == 0) return;
        Ld t;
        t.v = buf[0].v;
        int16_t e;
        ld_unscale(&e, t);
        ld_int(t, 32);
        ld_scale(t, e);
        xp_addh(p, n, t.v);
        xp_addh(p, n, buf[0].v - t.v);
        for (int i = 1; i < j; ++i) {
            const long double v = buf[i].v;
            buf[i - 1].v = v;
            if (v == 0) break;
        }
        --j;
    }
}
// _Xp_mulx (0x2dca0): times the extended value q (m places), with ptemp's 2n places as scratch
void xp_mulx(Ld* p, int n, const Ld* q, int m, Ld* ptemp) {
    if (n == 0 || m == 0) return;
    if (q[0].v == 0 || q[1].v == 0) {
        xp_mulh(p, n, q[0].v);
        return;
    }
    xp_movx(ptemp, n, p);
    xp_mulh(p, n, q[0].v);
    for (int j = 1; j < m; ++j) {
        if (q[j].v == 0) return;
        Ld* pt = ptemp + n;
        xp_movx(pt, n, ptemp);
        xp_mulh(pt, n, q[j].v);
        for (int k = 0; k < n; ++k) {
            if (pt[k].v == 0) break;
            xp_addh(p, n, pt[k].v);
        }
    }
}

// ---------------------------------------------------------------- the conversion state (_Pft)
struct Pft {
    Ld v;            // +0x00 the value
    PrintPut pfn;    // +0x10
    void* arg;       // +0x18
    char* s;         // +0x20 the converted text
    int32_t n0, nz0, n1, nz1, n2, nz2;  // +0x28: prefix, zeros, text, zeros, text, zeros
    int32_t argno;   // +0x40 arguments to read past (n$)
    int32_t prec;    // +0x44
    int32_t nchar;   // +0x48
    int32_t width;   // +0x4c
    uint16_t flags;  // +0x50
    char qual;       // +0x52
    bool secure;     // +0x53
};
constexpr uint16_t kSpace = 1, kPlus = 2, kMinus = 4, kNum = 8, kZero = 0x10;

// The game's va_list, read as libc.prx reads it (an integer register slot while gp_offset <= 40, a vector
// slot while fp_offset <= 160, else the overflow area; a long double always from the overflow area, aligned).
uint64_t va_word(SysvVaList& ap) {
    uint64_t v;
    if (ap.gp_offset <= 40) {
        std::memcpy(&v, ap.reg_save + ap.gp_offset, 8);
        ap.gp_offset += 8;
    } else {
        std::memcpy(&v, ap.overflow, 8);
        ap.overflow += 8;
    }
    return v;
}
uint32_t va_int(SysvVaList& ap) {  // (4 bytes of the slot)
    uint32_t v;
    if (ap.gp_offset <= 40) {
        std::memcpy(&v, ap.reg_save + ap.gp_offset, 4);
        ap.gp_offset += 8;
    } else {
        std::memcpy(&v, ap.overflow, 4);
        ap.overflow += 8;
    }
    return v;
}
long double va_double(SysvVaList& ap) {
    double d;
    if (ap.fp_offset <= 160) {
        std::memcpy(&d, ap.reg_save + ap.fp_offset, 8);
        ap.fp_offset += 16;
    } else {
        std::memcpy(&d, ap.overflow, 8);
        ap.overflow += 8;
    }
    return d;
}
long double va_long_double(SysvVaList& ap) {
    uint8_t* at = reinterpret_cast<uint8_t*>((reinterpret_cast<uintptr_t>(ap.overflow) + 15) & ~uintptr_t(15));
    ap.overflow = at + 16;
    long double v;
    std::memcpy(&v, at, sizeof v);
    return v;
}
// (an argument is read argno + 1 times: the n$ form reads past the ones before it with this conversion's type)
template <class F>
auto read_arg(Pft& x, F read) {
    decltype(read()) v{};
    if (x.argno >= 0) {
        int32_t left;
        do {
            v = read();
            left = x.argno--;
        } while (left > 0);
    }
    return v;
}

// ---------------------------------------------------------------- multibyte (the C locale: UTF-8)
struct MbState {
    uint64_t wc;     // the character so far
    uint8_t pad[2];  // (+8)
    int8_t pending;  // +10 continuation bytes still to come
    uint8_t rest[5];
};
constexpr int kConsoleEilseq = 86;  // (the console's EILSEQ, which the game reads; the hosts' differ)
// _Mbtowc in the C locale (0x18650's UTF-8 path): 1-3 byte sequences, no overlong or surrogate checks
int32_t mbtowc_c(uint16_t* out, const uint8_t* s, int64_t n, MbState& st) {
    int8_t pending = st.pending;
    uint16_t prev = uint16_t(st.wc);
    for (int64_t i = 0; i < n; ++i) {
        const uint8_t b = s[i];
        uint16_t v = b;
        if (pending < 1) {
            if (!(b & 0x80)) {
                // a single byte
            } else if ((b & 0xE0) == 0xC0) {
                v = b & 0x1F, pending = 1;
                prev = v;
                continue;
            } else if ((b & 0xF0) == 0xE0) {
                v = b & 0x0F, pending = 2;
                prev = v;
                continue;
            } else {
                errno = kConsoleEilseq;
                return -1;
            }
        } else {
            if ((b & 0xC0) != 0x80) {
                errno = kConsoleEilseq;
                return -1;
            }
            v = uint16_t((b & 0x3F) | uint16_t(prev << 6));
            --pending;
        }
        if (pending == 0) {
            if (out) *out = v;
            st.pending = 0;
            return v == 0 ? 0 : int32_t(i + 1);
        }
        prev = v;
    }
    st.wc = prev, st.pending = pending;
    return -2;
}
// _Wctomb in the C locale (0x1cf40's UTF-8 path)
int32_t wctomb_c(uint8_t* out, uint16_t wc) {
    if (!(wc & 0xFF80)) {
        out[0] = uint8_t(wc);
        return 1;
    }
    const int k = (wc & 0xF800) ? 2 : 1;
    out[0] = uint8_t(k == 1 ? (wc >> 6) | 0xC0 : (wc >> 12) | 0xE0);
    for (int i = 1, sh = 6 * k; i <= k; ++i) {
        sh -= 6;
        out[i] = uint8_t(((wc >> sh) & 0x3F) | 0x80);
    }
    return k + 1;
}

// ---------------------------------------------------------------- output
constexpr char kSpaces[] = "                                ";
constexpr char kZeros[] = "00000000000000000000000000000000";
// (one stretch of n characters of `fill`, 32 at a time)
bool put_run(Pft& x, const char* fill, int32_t n) {
    for (int32_t left = n; left > 0;) {
        const int32_t k = left > 32 ? 32 : left;
        x.arg = x.pfn(x.arg, fill, size_t(k));
        if (!x.arg) return false;
        x.nchar += k;
        left -= k;
    }
    return true;
}
bool put_text(Pft& x, const char* s, int32_t n) {
    if (n <= 0) return true;
    x.arg = x.pfn(x.arg, s, size_t(n));
    if (!x.arg) return false;
    x.nchar += n;
    return true;
}
// _Puttxt (0x19b70): padding, prefix, zeros, text, zeros, text, zeros, padding
int32_t puttxt(Pft& x, const char* ac) {
    const int32_t pad = x.width - x.n0 - x.nz0 - x.n1 - x.nz1 - x.n2 - x.nz2;
    if (!(x.flags & kMinus) && !put_run(x, kSpaces, pad)) return -1;
    if (!put_text(x, ac, x.n0) || !put_run(x, kZeros, x.nz0) || !put_text(x, x.s, x.n1) ||
        !put_run(x, kZeros, x.nz1) || !put_text(x, x.s + x.n1, x.n2) || !put_run(x, kZeros, x.nz2))
        return -1;
    if ((x.flags & kMinus) && !put_run(x, kSpaces, pad)) return -1;
    return 0;
}

// _Litob (0x254b0)
void litob(Pft& x, char code) {
    const char* digits = code == 'X' ? "0123456789ABCDEF" : "0123456789abcdef";
    uint64_t v, base;
    uint64_t raw;
    std::memcpy(&raw, &x.v, 8);
    if (code == 'o') base = 8, v = raw;
    else if (code == 'x') base = 16, v = raw;
    else {
        base = code == 'X' ? 16 : 10;
        v = raw;
        if ((code == 'd' || code == 'i') && !(int64_t(raw) > 0)) v = 0 - raw;
    }
    char buf[24];
    int i = 24;
    if (v != 0 || x.prec != 0) buf[--i] = digits[v % base];
    if (v / base != 0) {
        v /= base;
        for (;;) {
            const uint64_t q = v / base;
            buf[i - 1] = digits[v - base * q];
            --i;
            if (q == 0 || i <= 0) break;
            v = q;
        }
    }
    if (base == 8 && (x.flags & kNum) && (i > 23 || buf[i] != '0')) buf[--i] = '0';
    x.n1 = 24 - i;
    std::memcpy(x.s, buf + i, size_t(x.n1));
    if (x.n1 < x.prec) {
        x.nz0 = x.prec - x.n1;
        x.flags = uint16_t(x.flags & ~kZero);
    } else if (x.prec < 0 && (x.flags & (kMinus | kZero)) == kZero) {
        const int32_t k = x.width - x.n1 - x.n0 - x.nz0;
        if (k > 0) x.nz0 = k;
    }
}

// _Genld (0x27ea0): the digits laid out in f, e, g or a form
void genld(Pft& x, char code, const char* p, int16_t nsig, int16_t xexp) {
    int16_t n = 1;
    const char* digits = "0";
    if (nsig > 0) n = nsig, digits = p;
    const char point = '.';  // (localeconv()->decimal_point in the C locale)
    const char lc = char(code | 0x20);
    if (lc == 'f' || ((code & 0xDF) == 'G' && -5 < xexp && xexp < x.prec)) {
        xexp = int16_t(xexp + 1);
        if (lc != 'f') {
            if (!(x.flags & kNum) && n < x.prec) x.prec = n;
            x.prec -= xexp;
            if (x.prec < 0) x.prec = 0;
        }
        if (xexp < 1) {
            x.s[x.n1++] = '0';
            if (x.prec > 0 || (x.flags & kNum)) x.s[x.n1++] = point;
            if (x.prec < -int32_t(xexp)) xexp = int16_t(-x.prec);
            x.nz1 = -int32_t(xexp);
            x.prec += xexp;
            const int32_t k = n <= x.prec ? n : x.prec;
            x.n2 = int16_t(k);
            std::memcpy(x.s + x.n1, digits, size_t(int16_t(k)));
            x.nz2 = x.prec - int16_t(k);
        } else if (n < xexp) {
            std::memcpy(x.s + x.n1, digits, size_t(n));
            x.n1 += n;
            x.nz1 = xexp - n;
            if (x.prec > 0 || (x.flags & kNum)) {
                x.s[x.n1] = point;
                ++x.n2;
            }
            x.nz2 = x.prec;
        } else {
            std::memcpy(x.s + x.n1, digits, size_t(xexp));
            x.n1 += xexp;
            n = int16_t(n - xexp);
            if (x.prec > 0 || (x.flags & kNum)) x.s[x.n1++] = point;
            if (x.prec < n) n = int16_t(x.prec);
            std::memcpy(x.s + x.n1, digits + xexp, size_t(n));
            x.n1 += n;
            x.nz1 = x.prec - n;
        }
    } else {
        char e;
        if (code == 'g' || code == 'G') {
            if (n < x.prec && !(x.flags & kNum)) x.prec = n;
            x.prec = x.prec < 1 ? 0 : x.prec - 1;
            e = code == 'g' ? 'e' : 'E';
        } else {
            e = code == 'a' ? 'p' : code == 'A' ? 'P' : code;
        }
        x.s[x.n1++] = digits[0];
        if (x.prec > 0 || (x.flags & kNum)) {
            x.s[x.n1++] = point;
            if (x.prec > 0) {
                int16_t k = int16_t(n - 1);
                if (x.prec < k) k = int16_t(x.prec);
                std::memcpy(x.s + x.n1, digits + 1, size_t(k));
                x.n1 += k;
                x.nz1 = x.prec - k;
            }
        }
        char* q = x.s + x.n1;
        *q++ = e;
        int16_t ex = xexp;
        if (ex < 0) *q++ = '-', ex = int16_t(-ex);
        else *q++ = '+';
        uint8_t dig[11];
        int k = 0;
        if (ex >= 1) {
            for (int v = ex; v > 0; v /= 10) dig[++k] = uint8_t(v % 10);
        }
        if (k < 2) {
            if ((e | 0x20) == 'e') *q++ = '0';
            if (k == 0) *q++ = '0';
        }
        for (; k > 0; --k) *q++ = char(dig[k] + '0');
        x.n2 = int32_t(q - (x.s + x.n1));
    }
    if ((x.flags & (kMinus | kZero)) == kZero) {
        const int32_t total = x.n1 + x.n0 + x.nz1 + x.n2 + x.nz2;
        if (total < x.width) x.nz0 = x.width - total;
    }
}

// _Ldtob (0x24c00): a floating value's digits
void ldtob(Pft& x, char code) {
    Ld v;
    v.v = x.v.v;
    const char lc = char(code | 0x20);
    if (lc != 'a') {
        if (x.prec < 0) x.prec = 6;
        else if (x.prec == 0 && lc == 'g') x.prec = 1;
    }
    int16_t xexp;
    const int16_t code2 = ld_unscale(&xexp, x.v);
    const bool lower = code == 'a' || code == 'e' || code == 'f' || code == 'g';
    if (code2 > 0) {
        std::memcpy(x.s, code2 == 2 ? (lower ? "nan" : "NAN") : (lower ? "inf" : "INF"), 3);
        x.n1 = 3;
        return;
    }
    // (the rounding below can look one place before the digits, as libc.prx's does: that place is defined here)
    char raw[49] = {};
    char* const buf = raw + 1;
    char* p = buf + 1;
    int16_t nsig;
    if (lc == 'a') {
        *x.s++ = '0';
        *x.s++ = code == 'a' ? 'x' : 'X';
        x.n0 += 2;
    }
    if (code2 == 0) {
        xexp = 0, nsig = 0;
        p = buf;
    } else if (lc == 'a') {
        const char* digs = code == 'a' ? "0123456789abcdef" : "0123456789ABCDEF";
        nsig = x.prec < 0 ? int16_t(0x21) : int16_t(x.prec + 1);
        Ld h;
        h.v = x.v.v;
        h.w[4] &= 0x7FFF;
        ld_scale(h, -3);
        xexp = int16_t(xexp - 1);
        int32_t left = nsig + 2;
        buf[0] = 0;
        char* q = buf + 1;
        while (left > 0 && h.v > 0) {
            ld_scale(h, 28);
            const int64_t k = int64_t(h.v);
            left -= 7;
            if (left > 0) h.v -= (long double)k;
            for (int i = 0; i < 7; ++i) q[6 - i] = char((k >> (4 * i)) & 0xF);
            q += 7;
        }
        const int32_t ndig = int32_t(q - (buf + 1));
        if (ndig < nsig) nsig = int16_t(ndig);
        if (nsig >= 0) {
            char c = 0;
            if (nsig < ndig && buf[nsig + 1] >= 8) c = 0xF;
            int32_t i = nsig;
            while (buf[i] == c) --i;
            if (c == 0xF) ++buf[i];
            nsig = int16_t(i);
            if (i < 1) {
                xexp = int16_t(xexp + 4);
                p = buf;
                nsig = int16_t(i + 1);
            }
            for (int32_t j = nsig; j > 0; --j) p[j - 1] = digs[int(p[j - 1])];
        }
        if (x.prec < 0) x.prec = nsig - 1;
    } else {
        Ld a;
        a.v = v.v;
        a.w[4] &= 0x7FFF;
        Ld xpv[3], fac[3], tmp[6], tmp2[3];
        xp_setw(xpv, 3, a.v);
        xexp = int16_t(int64_t(xexp) * 30103 / 100000 - 4);
        int32_t nmul = 0;
        if (xexp < 0) {
            nmul = (3 - xexp) & ~3;
            xexp = int16_t(-nmul);
            if (nmul != 0) xp_setw(fac, 3, 10.0L);
        } else if (xexp > 0) {
            xexp = int16_t(xexp & ~3);
            nmul = xexp;
            if (nmul != 0) {
                static const uint16_t tenth[3][5] = {{0x0000, 0x0000, 0xCCC8, 0xCCCC, 0x3FFB},
                                                     {0x0000, 0x0000, 0x9999, 0x9999, 0x3FDE},
                                                     {0x0000, 0x0000, 0x9999, 0x9999, 0x3FBE}};
                for (int i = 0; i < 3; ++i) {
                    fac[i].v = 0;
                    std::memcpy(fac[i].w, tenth[i], 10);
                }
            }
        }
        for (;;) {
            if (nmul & 1) xp_mulx(xpv, 3, fac, 3, tmp);
            nmul >>= 1;
            if (nmul == 0) break;
            xp_movx(tmp2, 3, fac);
            xp_mulx(fac, 3, tmp2, 3, tmp);
        }
        int32_t nd = (lc == 'f' ? xexp + 11 : 7) + x.prec;
        if (nd > 22) nd = 22;
        buf[0] = '0';
        char* q = buf + 1;
        while (nd > 0 && a.v > 0) {
            int64_t lo = 0;
            while (xpv[0].v >= 1) {
                const int64_t k = int64_t(xpv[0].v);
                xp_addh(xpv, 3, -(long double)k);
                lo += k;
            }
            nd -= 8;
            if (nd > 0) xp_mulh(xpv, 3, 100000000.0L);
            for (int i = 7; i >= 0; --i) {
                q[i] = char('0' + lo % 10);
                lo /= 10;
            }
            q += 8;
        }
        int32_t ndig;
        if (buf[1] == '0') {
            int z = 1;
            while (buf[z + 1] == '0') ++z;
            ndig = int32_t(q - (buf + 1)) - z;
            xexp = int16_t(xexp + 7 - z);
            p = buf + 1 + z;
        } else {
            ndig = int32_t(q - (buf + 1));
            xexp = int16_t(xexp + 7);
        }
        int32_t want = (lc == 'f' ? xexp + 1 : int32_t((code & 0xDF) == 'E')) + x.prec;
        if (ndig < int16_t(want)) want = ndig;
        nsig = int16_t(want);
        if (nsig >= 0) {
            char c = '0';
            if (nsig < ndig && p[nsig] >= '5') c = '9';
            int32_t i = nsig;
            while (p[i - 1] == c) --i;
            if (c == '9') ++p[i - 1];
            nsig = int16_t(i);
            if (i < 1) {
                xexp = int16_t(xexp + 1);
                --p;
                nsig = int16_t(i + 1);
            }
        }
    }
    genld(x, code, p, nsig, xexp);
}

// the constraint handler (0xf740) as printf reaches it: the message and a new line on the error stream; the
// conversion's result is the complement of the new line's fputc
int32_t constraint(const char* message) {
    std::fputs(message, stderr);
    return ~std::fputc('\n', stderr);
}

// the %ls / %lc text (0x198e0): wide characters converted and written, in 64-byte pieces
int32_t put_wide(Pft& x, const uint16_t* ws) {
    const int32_t prec = x.prec, width = x.width;
    int32_t limit = prec >= 0 ? prec : 0x7FFFFFFF;
    uint8_t one[8];
    uint64_t total = 0;
    for (const uint16_t* w = ws;;) {
        int32_t k = wctomb_c(one, *w);
        if (*w == 0) {
            if (k < 1) return -1;
            --k;
        }
        const uint64_t next = uint64_t(int64_t(k)) + total;
        if (next > uint64_t(int64_t(prec))) break;
        total = next;
        if (next > uint64_t(int64_t(width))) break;
        if (*w++ == 0) break;
    }
    int32_t pad = total <= uint64_t(int64_t(width)) ? int32_t(total) : 0;
    if (pad < 1) {
        x.width = 0, pad = 0;
    } else if (!(x.flags & kMinus)) {
        if (uint32_t(x.width) > 0x40) x.width = 0x40 - pad + x.width;
    } else {
        const int32_t w0 = x.width;
        x.width = 0;
        pad = w0 - pad;
    }
    char out[64];
    if (limit > 0) {
        for (;;) {
            int32_t k = wctomb_c(one, *ws);
            if (*ws == 0) {
                if (k < 1) return -1;
                --k;
            }
            const int32_t rest = limit - k;
            if (limit < k) break;
            int32_t at = x.n0;
            if (uint32_t(at + k) > 0x40) {
                const int32_t r = puttxt(x, out);
                if (r < 0) return r;
                x.width = 0, x.n0 = 0, at = 0;
            }
            std::memcpy(out + at, one, size_t(k));
            x.n0 += k;
            if (*ws == 0) break;
            ++ws;
            limit = rest;
            if (rest < 1) break;
        }
    }
    if ((x.flags & kMinus) && pad > 0) x.width = pad + x.n0;
    const int32_t r = puttxt(x, out);
    if (r == 0) x.width = 0, x.n0 = 0;
    return r;
}

// _Putfld (0x18e30): one conversion
int32_t putfld(Pft& x, SysvVaList& ap, uint8_t code, char* ac) {
    const auto signed_prefix = [&](bool negative) {
        if (negative) ac[x.n0++] = '-';
        else if (x.flags & kPlus) ac[x.n0++] = '+';
        else if (x.flags & kSpace) ac[x.n0++] = ' ';
    };
    const auto wide64 = [&] { return x.qual == 'j' || x.qual == 'l' || x.qual == 'q' || x.qual == 't' || x.qual == 'z'; };
    switch (code) {
    case 'a': case 'e': case 'f': case 'g': case 'A': case 'E': case 'F': case 'G': {
        x.v.v = read_arg(x, [&] { return x.qual == 'L' ? va_long_double(ap) : va_double(ap); });
        signed_prefix(int16_t(x.v.w[4]) < 0);
        x.s = ac + x.n0;
        ldtob(x, char(code));
        return 0;
    }
    case 'X': case 'o': case 'u': case 'x': {
        uint64_t v = read_arg(x, [&]() -> uint64_t { return wide64() ? va_word(ap) : va_int(ap); });
        if (x.qual == 'b') v &= 0xFF;
        else if (x.qual == 'h') v &= 0xFFFF;
        std::memcpy(&x.v, &v, 8);
        if ((x.flags & kNum) && v != 0 && (code | 0x20) == 'x') ac[x.n0++] = '0', ac[x.n0++] = char(code);
        x.s = ac + x.n0;
        litob(x, char(code));
        return 0;
    }
    case 'd': case 'i': {
        uint64_t v = read_arg(x, [&]() -> uint64_t {
            return wide64() ? va_word(ap) : uint64_t(int64_t(int32_t(va_int(ap))));
        });
        if (x.qual == 'b') v = uint64_t(int64_t(int8_t(v)));
        else if (x.qual == 'h') v = uint64_t(int64_t(int16_t(v)));
        std::memcpy(&x.v, &v, 8);
        signed_prefix(int64_t(v) < 0);
        x.s = ac + x.n0;
        litob(x, char(code));
        return 0;
    }
    case 'c':
        if (x.qual == 'l') {
            uint16_t w[2] = {uint16_t(read_arg(x, [&] { return va_int(ap); })), 0};
            x.prec = -1;
            return put_wide(x, w) < 0 ? -1 : 0;
        }
        ac[x.n0++] = char(read_arg(x, [&] { return va_int(ap); }));
        return 0;
    case 'S':
        x.qual = 'l';
        [[fallthrough]];
    case 's':
        if (x.qual == 'l') {
            const uint16_t* w = nullptr;
            if (x.argno >= 0) w = read_arg(x, [&] { return reinterpret_cast<const uint16_t*>(va_word(ap)); });
            if (!w) {
                if (x.secure) return constraint("printf_s: bad %ls argument");
                static const uint16_t null_text[] = {'(', 'n', 'u', 'l', 'l', ')', 0};
                w = null_text;
            }
            return put_wide(x, w) < 0 ? -1 : 0;
        } else {
            if (x.argno >= 0) x.s = read_arg(x, [&] { return reinterpret_cast<char*>(va_word(ap)); });
            if (!x.s) {
                if (x.secure) return constraint("printf_s: bad %s argument");
                x.s = const_cast<char*>("(null)");
                x.n1 = 6;
            } else if (x.prec < 0) {
                x.n1 = int32_t(std::strlen(x.s));
            } else {
                const void* z = std::memchr(x.s, 0, size_t(int64_t(x.prec)));
                x.n1 = z ? int32_t(static_cast<const char*>(z) - x.s) : x.prec;
            }
        }
        return 0;
    case 'p': {
        const uint64_t v = read_arg(x, [&] { return va_word(ap); });
        std::memcpy(&x.v, &v, 8);
        x.s = ac + x.n0;
        litob(x, 'x');
        return 0;
    }
    case 'n': {
        if (x.secure) return constraint("printf_s: %n disallowed");
        void* where = read_arg(x, [&] { return reinterpret_cast<void*>(va_word(ap)); });
        if (!where) return constraint("printf: bad %n argument");
        switch (x.qual) {
        case 'b': *static_cast<int8_t*>(where) = int8_t(x.nchar); break;
        case 'h': *static_cast<int16_t*>(where) = int16_t(x.nchar); break;
        case 'j': case 'l': case 'q': case 't': case 'z': *static_cast<int64_t*>(where) = x.nchar; break;
        default: *static_cast<int32_t*>(where) = x.nchar; break;
        }
        return 0;
    }
    case '%':
        ac[x.n0++] = '%';
        return 0;
    default:
        ac[x.n0++] = '%';
        if (code) ac[x.n0++] = char(code);
        return 0;
    }
}

bool c_digit(uint8_t c) { return c >= '0' && c <= '9'; }

// the control word libc.prx's arithmetic runs under: all exceptions masked, 64-bit precision, nearest
struct X87Extended {
    uint16_t saved;
    X87Extended() {
        __asm__ volatile("fnstcw %0" : "=m"(saved));
        const uint16_t want = 0x037F;
        __asm__ volatile("fldcw %0" : : "m"(want));
    }
    ~X87Extended() { __asm__ volatile("fldcw %0" : : "m"(saved)); }
};

void* put_bounded(void* arg, const char* s, size_t n) {  // (0x167b0)
    auto* b = static_cast<char**>(arg);
    size_t k = reinterpret_cast<size_t>(b[1]);
    if (n < k) k = n;
    if (k) {
        std::memcpy(b[0], s, k);
        b[0] += k;
        b[1] = reinterpret_cast<char*>(reinterpret_cast<size_t>(b[1]) - k);
    }
    return arg;
}
void* put_unbounded(void* arg, const char* s, size_t n) {  // (0x14890)
    std::memcpy(arg, s, n);
    return static_cast<char*>(arg) + n;
}

}  // namespace

void xp_set(long double* p, int n, long double x) { xp_setw(reinterpret_cast<Ld*>(p), n, x); }
void xp_add(long double* p, int n, long double x) { xp_addh(reinterpret_cast<Ld*>(p), n, x); }
void xp_mul(long double* p, int n, long double x) { xp_mulh(reinterpret_cast<Ld*>(p), n, x); }
void xp_mul_ext(long double* p, int n, const long double* q, int m, long double* scratch) {
    xp_mulx(reinterpret_cast<Ld*>(p), n, reinterpret_cast<const Ld*>(q), m, reinterpret_cast<Ld*>(scratch));
}

int32_t format(PrintPut put, void* arg, const char* fmt, const SysvVaList* ap_in, bool secure) {
    const X87Extended cw;
    const uint8_t* s = reinterpret_cast<const uint8_t*>(fmt);
    Pft x{};
    x.pfn = put, x.arg = arg, x.secure = secure;
    SysvVaList ap = *ap_in;
    MbState st{};
    x.nchar = 0;
    for (;;) {
        for (;;) {
            uint16_t wc = 0;
            int32_t n = mbtowc_c(&wc, s, 0x7FFFFFFF, st);
            if (n < 1) n = *s != 0;
            const int32_t k = n - (wc == '%');
            if (k > 0) {
                x.arg = x.pfn(x.arg, reinterpret_cast<const char*>(s), size_t(k));
                if (!x.arg) return -1;
                x.nchar += k;
            }
            s += n;
            if (wc == '%') break;
            if (wc == 0) return x.nchar;
        }
        // n$
        x.argno = 0;
        const uint8_t* p = s;
        do {
            if (!c_digit(*p)) break;
            x.argno = int32_t(uint32_t(x.argno) * 10 + *p - '0');
            ++p;
        } while (x.argno < 1000);
        if (*p == '$' && uint32_t(x.argno - 1) < 999) s = p + 1;
        else x.argno = 0;
        x.n0 = x.nz0 = x.n1 = x.nz1 = x.n2 = x.nz2 = 0;
        x.flags = 0;
        static constexpr char kFlagChars[] = " +-#0";
        static constexpr uint16_t kFlagBits[] = {kSpace, kPlus, kMinus, kNum, kZero};
        uint8_t c = *s;
        for (const void* f; (f = std::memchr(kFlagChars, char(c), 5)) != nullptr;) {
            x.flags = uint16_t(x.flags | kFlagBits[static_cast<const char*>(f) - kFlagChars]);
            c = *++s;
        }
        if (c == '*') {
            x.width = int32_t(va_int(ap));
            if (x.width < 0) x.width = -x.width, x.flags = uint16_t(x.flags | kMinus);
            ++s;
        } else {
            x.width = 0;
            for (; c_digit(*s); ++s)
                if (x.width != 0x7FFFFFFF) x.width = int32_t(uint32_t(x.width) * 10 + *s - '0');
        }
        if (*s == '.') {
            bool ignored = false;
            if (s[1] == '-') {
                s += 2, ignored = true;
            } else if (s[1] == '*') {
                x.prec = int32_t(va_int(ap));
                s += 2;
                goto qualifier;
            } else {
                ++s;
            }
            x.prec = 0;
            for (; c_digit(*s); ++s)
                if (!ignored && x.prec != 0x7FFFFFFF) x.prec = int32_t(uint32_t(x.prec) * 10 + *s - '0');
        } else {
            x.prec = -1;
        }
    qualifier:
        // (strchr finds the terminator too: a format ending here reads the byte after it; B0214)
        p = s + 1;
        x.qual = char(*s);
        if (!std::strchr("hjltzL", char(*s))) p = s, x.qual = 0;
        if (x.qual == 'l' && *p == 'l') x.qual = 'q', ++p;
        else if (x.qual == 'h' && *p == 'h') x.qual = 'b', ++p;
        SysvVaList* use = &ap;
        SysvVaList positional;
        if (x.argno >= 1) {
            --x.argno;
            positional = ap;
            use = &positional;
        }
        char ac[80];
        const int32_t r = putfld(x, *use, *p, ac);
        if (r != 0) return r;
        if (puttxt(x, ac) < 0) return -1;
        s = p + 1;
    }
}

int32_t format_bounded(char* out, size_t n, const char* fmt, const SysvVaList* ap) {
    char* b[2] = {nullptr, nullptr};
    if (n) b[0] = out, b[1] = reinterpret_cast<char*>(n - 1);
    const int32_t r = format(&put_bounded, b, fmt, ap, false);
    if (b[0]) *b[0] = 0;
    return r;
}

int32_t format_unbounded(char* out, const char* fmt, const SysvVaList* ap) {
    const int32_t r = format(&put_unbounded, out, fmt, ap, false);
    if (r >= 0) out[r] = 0;
    return r;
}

}  // namespace d1::pc_libc
