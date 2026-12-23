// libc.prx's wide formatted output, ported function by function from its machine code (pc_libc_text.h): the
// console's wchar_t is 16 bits. Names are Dinkumware's; each function names the libc.prx address it reproduces.
// Not _Printf made wide: its float digits come from plain long double arithmetic (a power of ten multiplied
// in once), not from the extended precision _Ldtob uses; %s is multibyte text and %ls wide; %S is no
// conversion; and text that does not fit is an error.
#include <cstring>

#include "pc_libc_format.h"
#include "pc_libc_text.h"

namespace d1::pc_libc {
namespace {

using PutWide = bool (*)(void* arg, const uint16_t* text, size_t n);

// the conversion state (_Pft's wide form)
struct Pft {
    long double v;  // +0x00 the value
    PutWide put;    // +0x10
    void* arg;      // +0x18
    uint16_t* s;    // +0x20 the converted text
    int32_t n0, nz0, n1, nz1, n2, nz2;  // +0x28: prefix, zeros, text, zeros, text, zeros
    int32_t argno;   // +0x40 arguments to read past (n$)
    int32_t prec;    // +0x44
    int32_t nchar;   // +0x48
    int32_t width;   // +0x4c
    uint16_t flags;  // +0x50
    uint16_t qual;   // +0x52
};
constexpr uint16_t kSpace = 1, kPlus = 2, kMinus = 4, kNum = 8, kZero = 0x10;

bool digit(uint16_t c) { return c >= '0' && c <= '9'; }  // (iswdigit in the C locale)
void copy_wide(uint16_t* to, const uint16_t* from, int32_t n) {
    if (n > 0) std::memcpy(to, from, size_t(n) * 2);
}
bool negative(const long double& v) {
    uint16_t w;
    std::memcpy(&w, reinterpret_cast<const char*>(&v) + 8, 2);
    return w & 0x8000;
}

// ---------------------------------------------------------------- output (0x1e550)
bool put_text(Pft& x, const uint16_t* s, int32_t n) {
    if (n <= 0) return true;
    if (!x.put(x.arg, s, size_t(n))) return false;
    x.nchar += n;
    return true;
}
bool put_run(Pft& x, uint16_t fill, int32_t n) {
    uint16_t run[31];
    for (uint16_t& c : run) c = fill;
    for (; n > 0; n -= 31)
        if (!put_text(x, run, n < 31 ? n : 31)) return false;
    return true;
}
// padding, prefix, zeros, text, zeros, text, zeros, padding
int32_t put_field(Pft& x, const uint16_t* ac) {
    const int32_t pad = x.width - x.n0 - x.nz0 - x.n1 - x.nz1 - x.n2 - x.nz2;
    if (!(x.flags & kMinus) && !put_run(x, ' ', pad)) return -1;
    if (!put_text(x, ac, x.n0) || !put_run(x, '0', x.nz0) || !put_text(x, x.s, x.n1) || !put_run(x, '0', x.nz1) ||
        !put_text(x, x.s + x.n1, x.n2) || !put_run(x, '0', x.nz2))
        return -1;
    return !(x.flags & kMinus) || put_run(x, ' ', pad) ? 0 : -1;
}

// ---------------------------------------------------------------- integers (_WLitob, 0x27b00)
void integer_text(Pft& x, uint64_t v, uint16_t code) {
    const char* const digits = code == 'X' ? "0123456789ABCDEF" : "0123456789abcdef";
    const uint64_t base = code == 'o' ? 8 : code == 'x' || code == 'X' ? 16 : 10;
    if ((code == 'd' || code == 'i') && int64_t(v) <= 0) v = 0 - v;
    uint16_t buf[24];
    int32_t i = 24;
    if (v || x.prec) buf[--i] = uint8_t(digits[v % base]);
    for (v /= base; v && i > 0; v /= base) buf[--i] = uint8_t(digits[v % base]);
    if (base == 8 && (x.flags & kNum) && (i > 23 || buf[i] != '0')) buf[--i] = '0';
    x.n1 = 24 - i;
    copy_wide(x.s, buf + i, x.n1);
    if (x.n1 < x.prec) {
        x.nz0 = x.prec - x.n1;
        x.flags = uint16_t(x.flags & ~kZero);
    } else if (x.prec < 0 && (x.flags & (kMinus | kZero)) == kZero) {
        const int32_t k = x.width - x.n1 - x.n0 - x.nz0;
        if (k > 0) x.nz0 = k;
    }
}

// ---------------------------------------------------------------- floating values
// _WGenld (0x28400): the digits laid out in f, e, g or a form
void lay_out(Pft& x, uint16_t code, const uint16_t* p, int16_t nsig, int16_t xexp) {
    static const uint16_t kNil[] = {'0'};
    constexpr uint16_t point = '.';  // (localeconv()->decimal_point in the C locale)
    int16_t n = 1;
    if (nsig > 0) n = nsig;
    else p = kNil;
    const uint16_t lower = code | 0x20;
    if (lower == 'f' || (lower == 'g' && -5 < xexp && xexp < x.prec)) {
        ++xexp;
        if (lower != 'f') {
            if (!(x.flags & kNum) && n < x.prec) x.prec = n;
            x.prec = x.prec < xexp ? 0 : x.prec - xexp;
        }
        const bool dot = x.prec > 0 || (x.flags & kNum);
        if (xexp <= 0) {
            x.s[x.n1++] = '0';
            if (dot) x.s[x.n1++] = point;
            if (x.prec < -int32_t(xexp)) xexp = int16_t(-x.prec);
            x.nz1 = -int32_t(xexp);
            x.prec += xexp;
            x.n2 = x.prec < n ? int16_t(x.prec) : n;
            copy_wide(x.s + x.n1, p, x.n2);
            x.nz2 = x.prec - x.n2;
        } else if (n < xexp) {
            copy_wide(x.s + x.n1, p, n);
            x.n1 += n;
            x.nz1 = xexp - n;
            if (dot) x.s[x.n1] = point, ++x.n2;
            x.nz2 = x.prec;
        } else {
            copy_wide(x.s + x.n1, p, xexp);
            x.n1 += xexp;
            n = int16_t(n - xexp);
            if (dot) x.s[x.n1++] = point;
            if (x.prec < n) n = int16_t(x.prec);
            copy_wide(x.s + x.n1, p + xexp, n);
            x.n1 += n;
            x.nz1 = x.prec - n;
        }
    } else {
        if (lower == 'g') {
            if (n < x.prec && !(x.flags & kNum)) x.prec = n;
            x.prec = x.prec > 0 ? x.prec - 1 : 0;
            code = code == 'g' ? 'e' : 'E';
        } else if (lower == 'a') {
            code = code == 'a' ? 'p' : 'P';
        }
        x.s[x.n1++] = p[0];
        if (x.prec > 0) {
            x.s[x.n1++] = point;
            --n;
            if (x.prec < n) n = int16_t(x.prec);
            copy_wide(x.s + x.n1, p + 1, n);
            x.n1 += n;
            x.nz1 = x.prec - n;
        } else if (x.flags & kNum) {
            x.s[x.n1++] = point;
        }
        uint16_t* const start = x.s + x.n1;
        uint16_t* q = start;
        *q++ = code;
        *q++ = xexp < 0 ? '-' : '+';
        if (xexp < 0) xexp = int16_t(-xexp);
        char text[8];
        int k = 0;
        for (; xexp > 0; xexp = int16_t(xexp / 10)) text[k++] = char('0' + xexp % 10);
        if (k < 2 && (code | 0x20) == 'e') *q++ = '0';
        if (k == 0) *q++ = '0';
        while (k > 0) *q++ = uint8_t(text[--k]);
        x.n2 = int32_t(q - start);
    }
    if ((x.flags & (kMinus | kZero)) == kZero) {
        const int32_t n_all = x.n0 + x.n1 + x.nz1 + x.n2 + x.nz2;
        if (n_all < x.width) x.nz0 = x.width - n_all;
    }
}

// 10^(2^i) as libc.prx holds them (0x80f70): 80-bit values, the large ones not all the nearest
struct Power { uint64_t mantissa; uint16_t exponent; };
constexpr Power kPowers[] = {
    {0xA000000000000000, 0x4002}, {0xC800000000000000, 0x4005}, {0x9C40000000000000, 0x400C},
    {0xBEBC200000000000, 0x4019}, {0x8E1BC9BF04000000, 0x4034}, {0x9DC5ADA82B70B59E, 0x4069},
    {0xC2781F49FFCFA6D5, 0x40D3}, {0x93BA47C980E98CE0, 0x41A8}, {0xAA7EEBFB9DF9DE8E, 0x4351},
    {0xE319A0AEA60E91C7, 0x46A3}, {0xC976758681750C17, 0x4D48}, {0x9E8B3B5DC53D5DE5, 0x5A92},
    {0xC46052028A20979B, 0x7525}};
long double power(int i) {
    long double v = 0;
    std::memcpy(&v, &kPowers[i].mantissa, 8);
    std::memcpy(reinterpret_cast<char*>(&v) + 8, &kPowers[i].exponent, 2);
    return v;
}

// _WLdtob (0x273f0): a floating value's digits
void float_text(Pft& x, uint16_t code) {
    const uint16_t lower = code | 0x20;
    if (lower != 'a') {
        if (x.prec < 0) x.prec = 6;
        else if (x.prec == 0 && lower == 'g') x.prec = 1;
    }
    long double v = negative(x.v) ? -x.v : x.v;
    int16_t xexp;
    const int16_t kind = unscale_long_double(&xexp, &x.v);
    if (kind > 0) {
        const char* const text = kind == 2 ? (code == lower ? "nan" : "NAN") : (code == lower ? "inf" : "INF");
        for (int i = 0; i < 3; ++i) x.s[i] = uint8_t(text[i]);
        x.n1 = 3;
        return;
    }
    if (lower == 'a') {
        *x.s++ = '0', *x.s++ = code == 'a' ? 'x' : 'X';
        x.n0 += 2;
    }
    // (the rounding can look one place before the digits, as libc.prx's does: that place is defined here)
    uint16_t raw[49] = {};
    uint16_t* const buf = raw + 1;
    uint16_t* p = buf + 1;
    int16_t nsig = 0;
    if (kind == 0) {
        xexp = 0;
    } else if (lower == 'a') {
        const char* const digits = code == 'a' ? "0123456789abcdef" : "0123456789ABCDEF";
        nsig = x.prec < 0 ? int16_t(0x21) : int16_t(x.prec + 1);
        long double h = negative(x.v) ? -x.v : x.v;
        scale_long_double(&h, -3);
        --xexp;
        uint16_t* q = p;
        for (int32_t left = nsig + 2; left > 0 && h > 0; q += 7) {
            scale_long_double(&h, 28);
            int64_t k = int64_t(h);
            left -= 7;
            if (left > 0) h -= (long double)k;
            for (int i = 6; i >= 0; --i, k >>= 4) q[i] = k & 0xF;
        }
        const int32_t ndig = int32_t(q - p);
        if (ndig < nsig) nsig = int16_t(ndig);
        if (nsig >= 0) {
            const uint16_t drop = nsig < ndig && p[nsig] > 7 ? 0xF : 0;
            int32_t i = nsig;
            while (buf[i] == drop) --i;
            if (drop) ++buf[i];
            if (i <= 0) ++i, xexp = int16_t(xexp + 4), --p;
            nsig = int16_t(i);
            for (int32_t j = 0; j < nsig; ++j) p[j] = uint8_t(digits[p[j]]);
        }
        if (x.prec < 0) x.prec = nsig - 1;
    } else {
        xexp = int16_t(int64_t(xexp) * 30103 / 100000 - 4);
        if (xexp < 0) {
            int32_t n = (3 - xexp) & ~3;
            xexp = int16_t(-n);
            for (int i = 0; n > 0; n >>= 1, ++i)
                if (n & 1) v *= power(i);
        } else if (xexp > 0) {
            xexp = int16_t(xexp & ~3);
            long double f = 1;
            int i = 0;
            for (int32_t n = xexp; n > 0; n >>= 1, ++i)
                if (n & 1) f *= power(i);
            v /= f;
        }
        int32_t want = x.prec + (lower == 'f' ? xexp + 11 : 7);
        if (want > 22) want = 22;
        buf[0] = '0';
        uint16_t* q = p;
        for (; want > 0 && v > 0; q += 8) {
            int64_t k = int64_t(v);
            want -= 8;
            if (want > 0) v = (v - (long double)k) * 1e8L;
            for (int i = 7; i >= 0; --i, k /= 10) q[i] = uint16_t('0' + (k > 0 ? k % 10 : 0));
        }
        int32_t ndig = int32_t(q - p);
        xexp = int16_t(xexp + 7);
        for (; *p == '0'; ++p) --ndig, --xexp;
        nsig = int16_t((lower == 'f' ? xexp + 1 : lower == 'e') + x.prec);
        if (ndig < nsig) nsig = int16_t(ndig);
        if (nsig >= 0) {
            const uint16_t drop = nsig < ndig && p[nsig] > '4' ? '9' : '0';
            int32_t i = nsig;
            while (p[i - 1] == drop) --i;
            if (drop == '9') ++p[i - 1];
            if (i <= 0) ++i, ++xexp, --p;
            nsig = int16_t(i);
        }
    }
    lay_out(x, code, p, nsig, xexp);
}

// ---------------------------------------------------------------- conversions
// multibyte text converted and written, in 64-character pieces (0x1e2c0)
int32_t put_multibyte(Pft& x, const char* s) {
    const uint64_t prec = uint64_t(int64_t(x.prec)), width = uint64_t(int64_t(x.width));
    int32_t limit = x.prec < 0 ? 0x7FFFFFFF : x.prec;
    MbState count_state{}, state{};
    uint64_t total = 0;
    for (const char* p = s;;) {
        uint16_t wc = 0;
        const int32_t n = multibyte_to_wide(&wc, p, 0x7FFFFFFF, count_state);
        if (n < 0) return -1;
        if (n == 0 && wc == 0) break;
        if (total + 1 > prec) break;
        if (++total > width) break;
        p += n;
    }
    int32_t pad = total <= width ? int32_t(total) : 0;
    if (pad <= 0) {
        x.width = 0, pad = 0;
    } else if (x.flags & kMinus) {
        pad = x.width - pad;
        x.width = 0;
    } else if (uint32_t(x.width) > 0x40) {
        x.width = 0x40 - pad + x.width;
    }
    uint16_t out[64];
    for (; limit > 0; --limit) {
        if (uint32_t(x.n0) >= 64) {
            const int32_t r = put_field(x, out);
            if (r < 0) return r;
            x.width = 0, x.n0 = 0;
        }
        out[x.n0] = 0;
        const int32_t n = multibyte_to_wide(&out[x.n0], s, 0x7FFFFFFF, state);
        if (n < 0) return -1;
        if (n == 0 && out[x.n0] == 0) break;
        ++x.n0, s += n;
    }
    if ((x.flags & kMinus) && pad > 0) x.width = pad + x.n0;
    const int32_t r = put_field(x, out);
    if (r == 0) x.width = 0, x.n0 = 0;
    return r;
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

// _WPutfld (0x1d8e0): one conversion
int32_t convert(Pft& x, SysvVaList& ap, uint16_t code, uint16_t* ac) {
    const auto sign = [&](bool minus) {
        if (minus) ac[x.n0++] = '-';
        else if (x.flags & kPlus) ac[x.n0++] = '+';
        else if (x.flags & kSpace) ac[x.n0++] = ' ';
    };
    const auto wide64 = [&] { return x.qual == 'j' || x.qual == 'l' || x.qual == 'q' || x.qual == 't' || x.qual == 'z'; };
    switch (code) {
    case '%': ac[x.n0++] = '%'; return 0;
    case 'a': case 'e': case 'f': case 'g': case 'A': case 'E': case 'F': case 'G':
        x.v = read_arg(x, [&] { return x.qual == 'L' ? va_long_double(ap) : va_double(ap); });
        sign(negative(x.v));
        x.s = ac + x.n0;
        float_text(x, code);
        return 0;
    case 'X': case 'o': case 'u': case 'x': {
        uint64_t v = read_arg(x, [&]() -> uint64_t { return wide64() ? va_word(ap) : va_int(ap); });
        if (x.qual == 'b') v &= 0xFF;
        else if (x.qual == 'h') v &= 0xFFFF;
        if ((x.flags & kNum) && v && (code | 0x20) == 'x') ac[x.n0++] = '0', ac[x.n0++] = code;
        x.s = ac + x.n0;
        integer_text(x, v, code);
        return 0;
    }
    case 'd': case 'i': {
        int64_t v = read_arg(x, [&] { return wide64() ? int64_t(va_word(ap)) : int64_t(int32_t(va_int(ap))); });
        if (x.qual == 'b') v = int8_t(v);
        else if (x.qual == 'h') v = int16_t(v);
        sign(v < 0);
        x.s = ac + x.n0;
        integer_text(x, uint64_t(v), code);
        return 0;
    }
    case 'c': {
        const uint32_t v = read_arg(x, [&] { return va_int(ap); });
        uint16_t wc = uint16_t(v);
        if (x.qual != 'l') {  // btowc (0x17d80)
            if (v == ~0u) return -1;
            const char byte = char(v);
            MbState mb{};
            if (multibyte_to_wide(&wc, &byte, 1, mb) < 0) return -1;
        }
        ac[x.n0++] = wc;
        return 0;
    }
    case 's': {
        const uint64_t at = read_arg(x, [&] { return va_word(ap); });
        if (x.qual != 'l') return put_multibyte(x, at ? reinterpret_cast<const char*>(at) : "(null)") < 0 ? -1 : 0;
        static uint16_t null_text[] = {'(', 'n', 'u', 'l', 'l', ')', 0};
        x.s = reinterpret_cast<uint16_t*>(at);
        int32_t limit = x.prec;
        if (!at) x.s = null_text, limit = -1;  // (whole, whatever the precision)
        x.n1 = 0;
        while ((limit < 0 || x.n1 < limit) && x.s[x.n1]) ++x.n1;
        return 0;
    }
    case 'p': {
        const uint64_t v = read_arg(x, [&] { return va_word(ap); });
        x.s = ac + x.n0;
        integer_text(x, v, 'x');
        return 0;
    }
    case 'n': {
        void* const to = reinterpret_cast<void*>(read_arg(x, [&] { return va_word(ap); }));
        if (!to) return report_constraint("wprintf: bad %n argument");
        const int64_t v = x.nchar;
        std::memcpy(to, &v, x.qual == 'b' ? 1 : x.qual == 'h' ? 2 : wide64() ? 8 : 4);
        return 0;
    }
    default:
        ac[x.n0++] = '%';
        if (code) ac[x.n0++] = code;
        return 0;
    }
}
bool among(uint16_t c, const char* set) {  // (wcschr: the terminator is found too)
    return c < 0x80 && std::strchr(set, int(c));
}

// _WPrintf (0x1d410)
int32_t format_wide(PutWide put, void* arg, const uint16_t* s, const SysvVaList* ap_in) {
    const X87Extended cw;
    Pft x{};
    x.put = put, x.arg = arg;
    SysvVaList ap = *ap_in;
    for (;;) {
        int32_t n = 0;
        while (s[n] && s[n] != '%') ++n;
        if (!put_text(x, s, n)) return -1;
        s += n;
        if (!*s) return x.nchar;
        ++s;
        // n$
        x.argno = 0;
        const uint16_t* p = s;
        do {
            if (!digit(*p)) break;
            x.argno = x.argno * 10 + *p++ - '0';
        } while (x.argno < 1000);
        if (*p == '$' && uint32_t(x.argno - 1) < 999) s = p + 1;
        else x.argno = 0;
        x.n0 = x.nz0 = x.n1 = x.nz1 = x.n2 = x.nz2 = 0;
        x.flags = 0;
        for (;; ++s) {
            const uint16_t f = *s == ' ' ? kSpace : *s == '+' ? kPlus : *s == '-' ? kMinus : *s == '#' ? kNum : *s == '0' ? kZero : 0;
            if (!f) break;
            x.flags |= f;
        }
        const auto number = [&s](bool ignored) {
            int32_t v = 0;
            for (; digit(*s); ++s)
                if (!ignored && v != 0x7FFFFFFF) v = int32_t(uint32_t(v) * 10 + *s - '0');
            return v;
        };
        if (*s == '*') {
            ++s;
            x.width = int32_t(va_int(ap));
            if (x.width < 0) x.width = int32_t(0 - uint32_t(x.width)), x.flags |= kMinus;
        } else {
            x.width = number(false);
        }
        x.prec = -1;
        if (*s == '.') {
            if (*++s == '*') {
                ++s;
                x.prec = int32_t(va_int(ap));
            } else {
                const bool ignored = *s == '-';  // (".-5" is a precision of 0)
                if (ignored) ++s;
                x.prec = number(ignored);
            }
        }
        // (a format ending here reads the character after its terminator, as printf's; B0214)
        x.qual = 0;
        if (among(*s, "hjltzL")) {
            x.qual = *s++;
            if (x.qual == 'l' && *s == 'l') x.qual = 'q', ++s;
            else if (x.qual == 'h' && *s == 'h') x.qual = 'b', ++s;
        }
        SysvVaList positional = ap;
        const bool numbered = x.argno > 0;
        if (numbered) --x.argno;
        uint16_t ac[88];
        const int32_t r = convert(x, numbered ? positional : ap, *s, ac);
        if (r != 0) return r;
        if (put_field(x, ac) < 0) return -1;
        ++s;
    }
}

struct Bounded {
    uint16_t* at;
    size_t left;
};
bool put_bounded(void* arg, const uint16_t* s, size_t n) {  // (0x16940)
    Bounded& b = *static_cast<Bounded*>(arg);
    const size_t k = n < b.left ? n : b.left;
    if (k) std::memcpy(b.at, s, k * 2), b.at += k, b.left -= k;
    return k == n;
}

}  // namespace

int32_t format_wide_bounded(uint16_t* out, size_t n, const uint16_t* fmt, const SysvVaList* ap) {
    Bounded b{n ? out : nullptr, n ? n - 1 : 0};
    const int32_t r = format_wide(&put_bounded, &b, fmt, ap);
    if (b.at) *b.at = 0;
    return r;
}

}  // namespace d1::pc_libc
