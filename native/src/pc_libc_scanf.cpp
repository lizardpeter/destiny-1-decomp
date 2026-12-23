// libc.prx's formatted input, ported function by function from its machine code (pc_libc_text.h). Names are
// Dinkumware's; each function names the libc.prx address it reproduces. Its own behaviour is kept: a literal
// byte above 0x7f in the format never matches (the format is read as signed char, the input as unsigned), a
// multibyte character never converts with %lc / %ls / %l[ (the bytes are converted again from the first, with
// the state of the last attempt), %C matches nothing, and an input that ends in a literal gives 0, not EOF, and "%.*s" takes its size and its address
// from the same argument.
#include <cerrno>
#include <climits>
#include <cstring>
#include <initializer_list>

#include "pc_libc_format.h"
#include "pc_libc_stdlib.h"
#include "pc_libc_strtod.h"
#include "pc_libc_text.h"

namespace d1::pc_libc {
namespace {

// The C locale's character classes of an int character (libc.prx's _Getpctype table: none above 0x7f, nor
// for -1)
bool space(int32_t c) { return c == ' ' || (c >= '\t' && c <= '\r'); }
bool digit(int32_t c) { return c >= '0' && c <= '9'; }
bool alnum(int32_t c) { return digit(c) || ((c | 0x20) >= 'a' && (c | 0x20) <= 'z' && c < 0x80); }
constexpr char kDigits[] = "0123456789abcdefABCDEF";
bool among(int32_t c, const char* set, size_t n) { return std::memchr(set, c, n) != nullptr; }

// ---------------------------------------------------------------- numerals
// _LXp_getw (0x2d290) for three places. The place after them is read too, as a sticky bit; `after` says
// whether it is non-zero.
long double xp_get3(long double* p, bool after) {
    const long double a = p[0];
    if (a == 0) return a;
    const long double b = p[1];
    if (b == 0) return a;
    if (p[2] == 0) return a + b;
    const long double s = a + b;
    if (after) {
        uint64_t mantissa;
        std::memcpy(&mantissa, &p[2], 8);
        mantissa |= 1;
        std::memcpy(&p[2], &mantissa, 8);
    }
    const long double c = p[2];
    if (s - a == b) return s + c;
    return a + (b + c);
}

// _LDtento (0x24a70): the extended value times 10^n; errno ERANGE when that is zero or infinite
long double ten_to(long double* x, int64_t n, bool after) {
    if (n == 0 || x[0] == 0) return xp_get3(x, after);
    long double power[3], copy[3], scratch[6];
    if (n > 0) {
        xp_set(power, 3, 10.0L);
    } else {
        // 0.1 in three places (0x80e60)
        static const uint64_t kMantissa[3] = {0xCCCCCCC800000000, 0x9999999900000000, 0x9999999900000000};
        static const uint16_t kExponent[3] = {0x3FFB, 0x3FDE, 0x3FBE};
        for (int i = 0; i < 3; ++i) {
            power[i] = 0;
            std::memcpy(&power[i], &kMantissa[i], 8);
            std::memcpy(reinterpret_cast<char*>(&power[i]) + 8, &kExponent[i], 2);
        }
        n = -n;
    }
    for (;;) {
        if (n & 1) xp_mul_ext(x, 3, power, 3, scratch);
        n >>= 1;
        if (n == 0) break;
        std::memcpy(copy, power, sizeof copy);
        xp_mul_ext(power, 3, copy, 3, scratch);
    }
    const long double r = xp_get3(x, after);
    if (r == 0 || r == __builtin_infl() || r == -__builtin_infl()) errno = 34;  // (the console's ERANGE)
    return r;
}

// _Stold (0x1b000 / _Stoldx 0x1acf0): text read as a long double, times 10^pten (decimal numerals)
long double read_long_double(const char* s0, int64_t pten) {
    const uint8_t* const start = reinterpret_cast<const uint8_t*>(s0);
    const uint8_t* s = start;
    const uint32_t code = numeral_prefix(&s, nullptr);
    // (libc.prx's stack: the digits follow the three places, so the fourth place _Xp_getw reads is lo[0] and
    // the low half word of lo[1]; as an 80-bit value that is zero only when both are)
    int64_t lo[4] = {};
    long double x[3], power[3], place[3], scratch[6];
    const auto build = [&](int chunks, long double chunk) {
        xp_set(power, 3, chunk);
        if (chunks == 0) {
            xp_set(x, 3, 0);
            return;
        }
        xp_set(x, 3, (long double)lo[1]);
        for (int i = 1; i < chunks; ++i) {
            xp_mul_ext(x, 3, power, 3, scratch);
            xp_set(place, 3, (long double)lo[i + 1]);
            for (int k = 0; k < 3 && place[k] != 0; ++k) xp_add(x, 3, place[k]);  // _Xp_addx (0x2db30)
        }
    };
    const auto after = [&] { return lo[0] != 0 || (lo[1] & 0x7FFF) != 0; };
    long double v;
    switch (code & ~8u) {
    case 1:
        build(read_digits_decimal(start, s, nullptr, lo, 3), 1e9L);
        v = ten_to(x, pten + lo[0], after());
        break;
    case 2:
        build(read_digits_hex(start, s, nullptr, lo, 3), 268435456.0L);
        v = ten_to(x, pten, after());
        scale_long_double(&v, lo[0]);
        break;
    case 3: v = __builtin_infl(); break;
    case 4: v = __builtin_nanl(""); break;
    default: v = 0;
    }
    return (code & 8) ? -v : v;
}

// _FDscale (0x20f70): x times 2^lexp, a subnormal result rounded to nearest even
float scale_float(float x, int64_t lexp) {
    uint32_t b;
    std::memcpy(&b, &x, 4);
    const uint32_t sign = b & 0x80000000u;
    uint32_t frac = b & 0x7FFFFF;
    int32_t e = int32_t(b >> 23 & 0xFF);
    if (e == 0xFF) return x;
    const auto make = [&](uint32_t bits) {
        bits |= sign;
        std::memcpy(&x, &bits, 4);
        return x;
    };
    if (e == 0) {  // _FDnorm (0x27de0)
        if (!frac) return x;
        for (e = 1; !(frac & 0x800000); --e) frac <<= 1;
        frac &= 0x7FFFFF;
    }
    if (lexp > 0 && 0xFF - int64_t(e) <= lexp) return make(0x7F800000);
    if (-int64_t(e) < lexp) return make(uint32_t(e + int32_t(lexp)) << 23 | frac);
    const int64_t shift = 1 - int64_t(e) - lexp;
    if (shift > 24) return make(0);
    const uint32_t m = frac | 0x800000, rest = m & ((1u << shift) - 1), half = 1u << (shift - 1);
    uint32_t q = m >> shift;
    if (rest > half || (rest == half && (q & 1))) ++q;
    return make(q);
}

// ---------------------------------------------------------------- the input (0x14980, sscanf's own function)
struct Scan {
    const char* text;
    SysvVaList ap;     // where the results go
    SysvVaList sizes;  // the arguments of ".*"
    const char* s;    // the format, at the conversion letter
    int32_t nchar;    // characters read
    int32_t left;     // of the field width
    int32_t width;
    uint64_t size;    // the precision: how much %s, %c and %[ may store
    bool suppress;    // '*'
    char qual;
    bool stored;

    int32_t read() { return *text ? uint8_t(*text++) : -1; }
    int32_t get() {
        ++nchar;
        return read();
    }
    int32_t get_field() {  // within the field width; -1 past it
        ++nchar;
        return left-- > 0 ? read() : -1;
    }
    void unget(int32_t c) {
        --nchar;
        if (c != -1) --text;
    }
    void start_field() { left = width > 0 ? width - 1 : INT_MAX - 1; }  // (the first character is read by get)
};
constexpr int32_t kNone = 0, kEof = -1, kDone = 1;
bool wide_qualifier(char q) { return q == 'j' || q == 'l' || q == 'q' || q == 't' || q == 'z'; }

// _Getint (0x23860)
int32_t get_integer(Scan& x) {
    char ac[33];
    char* p = ac;
    x.start_field();
    int32_t c = x.get();
    if (c == '+' || c == '-') *p++ = char(c), c = x.get_field();
    const char letter = *x.s;
    const bool any = letter == 'i', hex = letter == 'x' || letter == 'X' || letter == 'p';
    int32_t base = hex ? 16 : letter == 'o' ? 8 : any ? 0 : 10;
    bool seen = false;
    if (c == '0') {
        c = x.get_field();
        if ((c & ~0x20) == 'X' && (any || hex)) {
            base = 16;
            c = x.get_field();
        } else {
            if (any) base = 8;
            seen = true;
        }
    }
    const size_t digits = base == 0 || base == 10 ? 10 : base == 8 ? 8 : 22;
    for (; c == '0'; c = x.get_field()) seen = true;
    if (seen) *p++ = '0';
    for (; c != -1 && among(c, kDigits, digits); c = x.get_field()) {
        if (p < ac + 31) *p++ = char(c);
        seen = true;
    }
    x.unget(c);
    if (!seen) return p == ac && c == -1 ? kEof : kNone;
    *p = 0;
    if (x.suppress) return kDone;
    const uint64_t v = letter == 'd' || letter == 'i' ? uint64_t(convert_signed(ac, nullptr, base, nullptr))
                                                      : convert_unsigned(ac, nullptr, base, nullptr);
    x.stored = true;
    void* const to = reinterpret_cast<void*>(va_word(x.ap));
    if (!to) return report_constraint("scanf_s: bad integer argument");
    if (letter == 'p' || wide_qualifier(x.qual)) std::memcpy(to, &v, 8);
    else if (x.qual == 'b') std::memcpy(to, &v, 1);
    else if (x.qual == 'h') std::memcpy(to, &v, 2);
    else std::memcpy(to, &v, 4);
    return kDone;
}

// _Getfloat (0x22be0)
int32_t get_float(Scan& x) {
    constexpr int32_t kMaxDigits = 48;
    char ac[96];
    char* p = ac;
    int32_t base = 10;    // 22: a hex numeral; 0: a word
    int32_t dropped = 0;  // the power of ten (16) the digits left out stand for
    bool seen = false;
    const auto failed = [&](int32_t c) { return p == ac && c == -1 ? kEof : kNone; };
    const auto is = [](int32_t c, char lower) { return (c | 0x20) == lower; };
    x.start_field();
    int32_t c = x.get();
    if (c == '+' || c == '-') *p++ = char(c), c = x.get_field();
    if ((c & ~0x20) == 'I') {
        *p++ = 'i';
        for (const char l : {'n', 'f'}) {
            c = x.get_field();
            if (!is(c, l)) {
                x.unget(c);
                return kNone;
            }
            *p++ = l;
        }
        c = x.get_field();
        if (!is(c, 'i')) {
            x.unget(c);
        } else {
            for (const char l : {'n', 'i', 't', 'y'}) {
                c = x.get_field();
                if (!is(c, l)) {
                    x.unget(c);
                    return kNone;
                }
            }
        }
        base = 0;
    } else if ((c & ~0x20) == 'N') {
        *p++ = 'n';
        for (const char l : {'a', 'n'}) {
            c = x.get_field();
            if (!is(c, l)) {
                x.unget(c);
                return kNone;
            }
            *p++ = l;
        }
        c = x.get_field();
        if (c == '(') {
            do c = x.get_field();
            while (alnum(c) || c == '_');
            if (c != ')') {
                x.unget(c);
                return kNone;
            }
        } else {
            x.unget(c);
        }
        base = 0;
    } else {
        bool zero = false;
        if (c == '0') {
            c = x.get_field();
            if (is(c, 'x')) {
                *p++ = '0', *p++ = 'x';
                base = 22;
                c = x.get_field();
            } else {
                zero = true;
            }
            for (; c == '0'; c = x.get_field()) zero = true;
        }
        if (zero) *p++ = '0', seen = true;
        int32_t n = 0;
        for (; c != -1 && among(c, kDigits, size_t(base)); c = x.get_field()) {
            if (n < kMaxDigits) *p++ = char(c), ++n;
            else ++dropped;
            seen = true;
        }
        if (c == '.') *p++ = '.', c = x.get_field();  // (the C locale's decimal point)
        if (n == 0) {
            for (; c == '0'; c = x.get_field()) --dropped, seen = true;
            if (dropped < 0) *p++ = '0', ++dropped;
        }
        for (; c != -1 && among(c, kDigits, size_t(base)); c = x.get_field()) {
            if (n < kMaxDigits) *p++ = char(c), ++n;
            seen = true;
        }
        if (seen && (c & ~0x20) == (base == 10 ? 'E' : 'P')) {
            *p++ = char(c);
            c = x.get_field();
            if (c == '+' || c == '-') *p++ = char(c), c = x.get_field();
            if (c == '0') {
                do c = x.get_field();
                while (c == '0');
                *p++ = '0';
            }
            for (int32_t k = 0; digit(c); c = x.get_field())
                if (k < 8) *p++ = char(c), ++k;
        }
        x.unget(c);
        if (!seen) return failed(c);
    }
    *p = 0;
    if (x.suppress) return kDone;
    long double v;
    if (base <= 10) {
        v = read_long_double(ac, dropped);
    } else {
        v = read_long_double(ac, 0);
        scale_long_double(&v, int32_t(uint32_t(dropped) << 2));
    }
    x.stored = true;
    void* const to = reinterpret_cast<void*>(va_word(x.ap));
    if (!to) return report_constraint("scanf_s: bad floating-point argument");
    if (x.qual == 'L') {
        std::memcpy(to, &v, 10);
        return kDone;
    }
    // (narrowed with its exponent apart, then scaled: a subnormal is rounded twice)
    int16_t exp;
    const bool finite = unscale_long_double(&exp, &v) < 0;
    if (x.qual == 'l') {
        double d = double(v);
        if (finite) scale_double(&d, exp);
        std::memcpy(to, &d, 8);
    } else {
        float f = float(v);
        if (finite) f = scale_float(f, exp);
        std::memcpy(to, &f, 4);
    }
    return kDone;
}

// a scan set ([) holds c: `ranges` when it has a '-' that is neither first nor last
bool in_set(const char* set, int32_t n, bool ranges, uint8_t c) {
    if (ranges) {
        while (n > 2) {
            if (set[1] == '-') {
                if (uint8_t(set[0]) <= c && c <= uint8_t(set[2])) return true;
                n -= 3, set += 3;
            } else {
                if (uint8_t(set[0]) == c) return true;
                --n, ++set;
            }
        }
    }
    return std::memchr(set, c, size_t(n)) != nullptr;
}

// _Getstr (0x240f0): %c (kind 0), %s (1), %[ (-1)
int32_t get_text(Scan& x, int32_t kind) {
    const char* set = nullptr;
    int32_t set_size = 0;
    bool negated = false, ranges = false;
    if (kind < 0) {
        set = ++x.s;
        if (*set == '^') negated = true, x.s = ++set;
        const char* const end = std::strchr(*set == ']' ? set + 1 : set, ']');
        if (!end) return kNone;
        x.s = end;
        set_size = int32_t(end - set);
        ranges = set_size >= 3 && std::memchr(set + 1, '-', size_t(set_size - 2));
    }
    x.left = x.width > 0 ? x.width : kind ? INT_MAX : 1;
    const bool wide = x.qual == 'l';
    char* to = nullptr;
    if (!x.suppress) {
        to = reinterpret_cast<char*>(va_word(x.ap));
        if (!to)
            return report_constraint(wide ? "scanf_s: bad %lc, %ls, or %l[ argument"
                                          : "scanf_s: bad %c, %s, or %[ argument");
    }
    int state = 0;  // 2: a character converted; bit 0: one read that could not be
    MbState mb{};
    char bytes[7] = {};
    int32_t n = 0;  // of a multibyte character
    int32_t c;
    for (;;) {
        c = x.get_field();
        if (c == -1) {
            x.unget(c);
            break;
        }
        if ((kind > 0 && space(c)) || (kind < 0 && in_set(set, set_size, ranges, uint8_t(c)) == negated)) {
            x.unget(c);
            break;
        }
        if (!wide) {
            state = 2;
            if (x.suppress) continue;
            if (x.size == 0) {
                state = 1;
                x.unget(c);
                break;
            }
            *to++ = char(c);
            x.stored = true;
            --x.size;
            continue;
        }
        bytes[n] = char(c);
        int32_t read = n + 1;
        uint16_t wc;
        int32_t used = multibyte_to_wide(&wc, bytes, read, mb);
        if (used == -2) state |= 1;
        if (used == -1 || (used == -2 && read >= 6)) {
            for (; read > 0; --read) {  // (a byte 0xff reads as EOF here: it is counted but not put back)
                --x.nchar;
                if (bytes[read - 1] != -1) --x.text;
            }
            return state == 0 ? kEof : kNone;
        }
        if (used == -2) {
            n = read;
            continue;
        }
        for (; read > used; --read) {
            --x.nchar;
            if (bytes[read - 1] != -1) --x.text;
        }
        if (!x.suppress) {
            if (x.size == 0) {
                state = 1, n = read;
                continue;
            }
            std::memcpy(to, &wc, 2);
            to += 2;
            x.stored = true;
            --x.size;
        }
        --x.width;
        n = 0, state = 2;
    }
    if (kind != 0 && state == 2) {
        if (x.suppress) return kDone;
        if (x.size == 0) return kNone;
        std::memset(to, 0, wide ? 2 : 1);
        return kDone;
    }
    if (state == 2) return kDone;
    return c == -1 || (state & 1) ? kEof : kNone;
}

// _Getfld (0x228c0): one conversion; more than 0 to go on
int32_t get_conversion(Scan& x) {
    x.stored = false;
    switch (*x.s) {
    case '%': {
        const int32_t c = x.get();
        if (c == '%') return kDone;
        x.unget(c);
        return c == -1 ? kEof : kNone;
    }
    case 'a': case 'e': case 'f': case 'g': case 'A': case 'E': case 'F': case 'G': return get_float(x);
    case 'd': case 'i': case 'o': case 'u': case 'x': case 'X': case 'p': return get_integer(x);
    case 'c': return get_text(x, 0);
    case 'S': x.qual = 'l'; [[fallthrough]];
    case 's': return get_text(x, 1);
    case '[': return get_text(x, -1);
    case 'n': {
        if (x.suppress) return kDone;
        void* const to = reinterpret_cast<void*>(va_word(x.ap));
        if (!to) return report_constraint("scanf_s: bad %n argument");
        const int64_t v = x.nchar;
        std::memcpy(to, &v, x.qual == 'b' ? 1 : x.qual == 'h' ? 2 : wide_qualifier(x.qual) ? 8 : 4);
        return kDone;
    }
    default: return kNone;
    }
}

}  // namespace

int32_t scan_text(const char* text, const char* fmt, const SysvVaList* ap) {
    const X87Extended cw;
    Scan x{};
    // (a ".*" is read from the caller's list, the conversions' addresses from a copy made at the start: the first
    // size is the first argument, which is the first address too: a bug of libc.prx kept here)
    x.text = text, x.ap = x.sizes = *ap, x.s = fmt;
    MbState mb{};
    int32_t converted = -1;
    const auto skip_space = [&x] {
        int32_t c;
        do c = x.get();
        while (space(c));
        x.unget(c);
    };
    for (;;) {
        for (;;) {
            uint16_t wc = 0;
            int32_t n = multibyte_to_wide(&wc, x.s, 0x7FFFFFFF, mb);
            if (n < 1) n = *x.s != 0;
            if (space(wc)) {
                skip_space();
            } else {
                for (int32_t i = 0; i < n - (wc == '%'); ++i) {
                    const int32_t c = x.get();
                    if (c != int8_t(x.s[i])) {
                        x.unget(c);
                        return converted < 0 ? 0 : converted;
                    }
                }
            }
            x.s += n;
            if (wc == '%') break;
            if (wc == 0) return converted < 0 ? 0 : converted;
        }
        x.suppress = *x.s == '*';
        if (x.suppress) ++x.s;
        x.width = 0;
        for (; digit(uint8_t(*x.s)); ++x.s)
            if (x.width != INT_MAX) x.width = int32_t(uint32_t(x.width) * 10 + uint8_t(*x.s) - '0');
        x.size = UINT64_MAX;
        if (*x.s == '.') {
            if (*++x.s == '*') {
                x.size = va_word(x.sizes);
                ++x.s;
            } else {
                x.size = 0;
                for (; digit(uint8_t(*x.s)); ++x.s) {
                    const uint64_t c = uint8_t(*x.s);
                    x.size = x.size > 0x19999999999999C9 - c ? UINT64_MAX : x.size * 10 + c - '0';
                }
            }
        }
        // (strchr finds the terminator too: a format ending here reads the byte after it, as printf's; B0214)
        x.qual = 0;
        if (std::strchr("hjltzL", *x.s)) {
            x.qual = *x.s++;
            if (x.qual == 'l' && *x.s == 'l') x.qual = 'q', ++x.s;
            else if (x.qual == 'h' && *x.s == 'h') x.qual = 'b', ++x.s;
        }
        if (!std::strchr("cCn[", *x.s)) skip_space();
        const int32_t r = get_conversion(x);
        if (r <= 0) return converted < 0 ? r : converted;
        if (converted < 0) converted = 0;
        converted += x.stored;
        ++x.s;
    }
}

}  // namespace d1::pc_libc
