// The probe for verify_libc_strtod.py: native/src/pc_libc_strtod.cpp beside libc.prx's own strtod and _Stod.
// Each case is a numeral generated from a seed: white space (and bytes that are not), signs, decimal digit
// strings of every length with leading and trailing zeros, decimal points, exponents from none to huge, the
// shortest and longer forms of random doubles and of values halfway between two doubles, numbers near the
// subnormal and overflow limits, hex numerals with and without digits, points and binary exponents, the
// infinity and NaN forms (whole, cut short, with a sequence) and plain garbage, each followed by random text.
// _Stod gets a random power of ten as well. The result's bits, where the end pointer points and errno must
// agree. Before each libc.prx call the stack below is cleared: _Xp_getw reads a fourth place nothing writes
// (B0216), which the port holds at zero.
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

std::string digits(int n, bool hex = false) {
    std::string s;
    for (int i = 0; i < n; ++i) s += hex ? "0123456789abcdefABCDEF"[pick(22)] : char('0' + pick(10));
    return s;
}
double random_double() {
    for (;;) {
        uint64_t b = rnd();
        double d;
        std::memcpy(&d, &b, 8);
        if (std::isfinite(d)) return d;
    }
}
std::string numeral() {
    char buf[128];
    switch (pick(16)) {
    case 0: case 1: {
        // the shortest or a longer form of a random double
        static const char* const forms[] = {"%.17g", "%.16g", "%.20e", "%.30g", "%.40g", "%a", "%.25e", "%.15g"};
        std::snprintf(buf, sizeof buf, forms[pick(8)], random_double());
        return buf;
    }
    case 2: {
        // halfway between two doubles (and one digit to either side of it)
        const double d = random_double();
        const long double mid = ((long double)d + (long double)std::nextafter(d, INFINITY)) / 2;
        std::snprintf(buf, sizeof buf, pick(2) ? "%.25Le" : "%.20Le", mid);
        return buf;
    }
    case 3: {
        // near the limits: subnormals and overflow
        const int e = pick(2) ? -int(pick(40)) - 290 : int(pick(30)) + 290;
        return std::string(pick(2) ? "" : "0.") + digits(1 + int(pick(25))) + "e" + std::to_string(e);
    }
    case 4: case 5: case 6: {
        // a decimal numeral of random shape
        std::string s;
        if (pick(4) == 0) s += std::string(pick(4), '0');
        s += digits(int(pick(30)));
        if (pick(2)) s += "." + std::string(pick(3) == 0 ? pick(6) : 0, '0') + digits(int(pick(30)));
        if (pick(3) == 0) s += std::string(pick(8), '0');
        if (pick(2)) {
            s += pick(2) ? 'e' : 'E';
            static const char* const signs[] = {"", "+", "-", "--", "+-"};
            s += signs[pick(5)];
            switch (pick(5)) {
            case 0: break;
            case 1: s += digits(1 + int(pick(3))); break;
            case 2: s += std::to_string(pick(400)); break;
            case 3: s += digits(9 + int(pick(12))); break;
            default: s += std::string(pick(5), '0') + digits(1 + int(pick(2)));
            }
        }
        return s;
    }
    case 7: {
        // integers and exact values
        static const char* const fixed[] = {"0", "1", "-0", "0.5", "1e23", "9007199254740993", "4.9e-324",
                                            "2.2250738585072011e-308", "1.7976931348623157e308",
                                            "1.7976931348623159e308", "2.4703282292062327e-324", "123456789012345678",
                                            "1234567890123456789", "999999999999999999", "0.000000000000000000001"};
        return fixed[pick(15)];
    }
    case 8: case 9: {
        // hex
        std::string s = pick(2) ? "0x" : "0X";
        if (pick(4)) s += std::string(pick(3), '0') + digits(int(pick(18)), true);
        if (pick(2)) s += "." + digits(int(pick(18)), true);
        if (pick(2)) {
            s += pick(2) ? 'p' : 'P';
            static const char* const signs[] = {"", "+", "-"};
            s += signs[pick(3)];
            s += pick(5) ? std::to_string(pick(1200)) : digits(int(pick(12)));
        }
        return s;
    }
    case 10: {
        static const char* const words[] = {"inf", "INF", "infinity", "Infinity", "infinit", "in", "i", "nan",
                                            "NaN", "nan()", "nan(abc_123)", "nan(", "nan(x y)", "nan(0x7)", "na",
                                            "nanx", "INFINITYx", "iNfInItY"};
        return words[pick(18)];
    }
    case 11: {
        static const char* const junk[] = {"", ".", "e5", ".e1", "-", "+", "x", "0x", "0x.", "0x.p1", "0xg",
                                           "1e", "1e+", ".5e-", "00.", "0.", "1..2", "0x1p", "\x80", "1\x80"};
        return junk[pick(20)];
    }
    default: {
        std::snprintf(buf, sizeof buf, "%.*g", int(1 + pick(20)), random_double() * std::pow(10.0, double(int(pick(40)) - 20)));
        return buf;
    }
    }
}
std::string make_case() {
    std::string s;
    static const char* const spaces[] = {" ", "\t", "\n", "\v", "\f", "\r", "\xa0", "\x85", "  "};
    for (int i = int(pick(4) == 0 ? pick(3) : 0); i > 0; --i) s += spaces[pick(9)];
    static const char* const signs[] = {"", "", "", "-", "+", "-+", " "};
    s += signs[pick(7)];
    s += numeral();
    static const char* const tails[] = {"", "", "", "x", " 1", "e", ".", "5", "f", "p3", ",", "(", "\xff"};
    s += tails[pick(13)];
    return s;
}

using Strtod = double (*)(const char*, char**);
using Stod = double (*)(const char*, char**, int64_t);

__attribute__((noinline)) void scrub() {
    volatile char area[16384];
    for (size_t i = 0; i < sizeof area; ++i) area[i] = 0;
}
uint64_t bits(double d) {
    uint64_t b;
    std::memcpy(&b, &d, 8);
    return b;
}
std::string g_report;
}  // namespace

extern "C" {
int* probe_libc_error() { return &g_libc_errno; }
uint64_t probe_libc_error_fn() { return uint64_t(&probe_libc_error); }
const char* probe_report() { return g_report.c_str(); }

// 0 when every case agrees, else the failing case's number + 1 (report set)
uint64_t probe_run(uint64_t strtod_addr, uint64_t stod_addr, uint64_t seed, uint64_t count) {
    auto lstrtod = reinterpret_cast<Strtod>(strtod_addr);
    auto lstod = reinterpret_cast<Stod>(stod_addr);
    for (uint64_t c = 0; c < count; ++c) {
        g_seed = seed * 0x9E3779B97F4A7C15ull + c;
        const std::string text = make_case();
        const bool scaled = pick(3) == 0;
        int64_t pten = 0;
        if (scaled) {
            switch (pick(4)) {
            case 0: pten = int64_t(pick(41)) - 20; break;
            case 1: pten = int64_t(pick(801)) - 400; break;
            case 2: pten = 0; break;
            default: pten = int64_t(rnd() % 200001) - 100000;
            }
        }
        // the text with a known byte after its end
        std::string buf = text;
        buf.push_back('\0');
        buf.push_back('7');
        buf.push_back('\0');
        char* le = nullptr;
        char* ne = nullptr;
        g_libc_errno = 0, errno = 0;
        scrub();
        const double a = scaled ? lstod(buf.data(), &le, pten) : lstrtod(buf.data(), &le);
        const int ea = g_libc_errno;
        const double b = scaled ? d1::pc_libc::read_double_scaled(buf.data(), &ne, pten)
                                : d1::pc_libc::read_double(buf.data(), &ne);
        const int eb = errno;
        if (bits(a) != bits(b) || le != ne || ea != eb) {
            char line[256];
            std::snprintf(line, sizeof line, "\n libc   %016llx (%.17g) end +%td errno %d\n native %016llx (%.17g) end +%td errno %d",
                          (unsigned long long)bits(a), a, le - buf.data(), ea, (unsigned long long)bits(b), b,
                          ne - buf.data(), eb);
            g_report = (scaled ? "_Stod(\"" : "strtod(\"") + text + "\"" +
                       (scaled ? ", " + std::to_string(pten) : std::string()) + ")" + line;
            return c + 1;
        }
    }
    return 0;
}
}
