// The probe for verify_libc_printf.py: native/src/pc_libc_printf.cpp beside libc.prx's vsnprintf, both given
// the same va_list. Each case is generated here from a seed: a format (literal text, UTF-8 and invalid bytes,
// conversions with random flags, widths, precisions, '*', qualifiers, n$ positions, unknown letters, a format
// ending inside a conversion), and a System V va_list built by hand (register save area, overflow area, a
// random starting gp_offset / fp_offset), each argument placed where the read rules put it: valid pointers for
// %s, %ls and %n, random integers, doubles of every kind and raw 80-bit patterns. Both sides run on copies of
// the same memory; the output, the return value, what %n wrote and errno must be identical.
#include <cerrno>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#include "pc_libc_printf.h"

using d1::pc_libc::SysvVaList;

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

// strings the %s / %ls arguments point at (each followed by enough zeros to end a 16-bit string too)
const char* const kTexts[] = {"hello world", "", "x", "caf\xc3\xa9 \xe2\x82\xac", "bad \x80 byte", "%d %s",
                              "0123456789abcdefghijklmnopqrstuvwxyz0123456789abcdefghijklmnopqrstuvwxyz0123456789",
                              "A\0B", "\xed\xa0\x80 surrogate", "tab\there"};
struct Wide { uint16_t w[24]; };
const Wide kWides[] = {{{'w', 'i', 'd', 'e', 0}}, {{0}}, {{0xe9, 0x20ac, 0x7ff, 0x800, 'z', 0}}, {{0xd83d, 0xde00, 0}},
                       {{'0', '1', '2', '3', '4', '5', '6', '7', '8', '9', 'a', 'b', 'c', 'd', 'e', 'f', 'g', 'h', 0}}};
struct Text { char t[160]; };
Text g_texts[sizeof kTexts / sizeof *kTexts];

double random_double() {
    switch (pick(10)) {
    case 0: { uint64_t b = rnd(); double d; std::memcpy(&d, &b, 8); return d; }
    case 1: return double(int64_t(pick(2000001)) - 1000000) / 1000.0;
    case 2: return double(pick(1000000)) * 1e-6;
    case 3: return double(pick(200)) + 0.5;
    case 4: return 0.125 * double(int64_t(pick(64)) - 32);
    case 5: return std::ldexp(double(int64_t(rnd() >> 11)) / 9007199254740992.0, int(pick(2100)) - 1075);
    case 6: return std::pow(10.0, double(int(pick(620)) - 310)) * (pick(2) ? 1 : -1);
    case 7: { const double s[] = {0.0, -0.0, INFINITY, -INFINITY, NAN, -NAN, 5e-324, 2.2250738585072014e-308, 1.7976931348623157e308, 1.0, 0.1, 9.5, 0.95, 99.5, 1e22, 1e23}; return s[pick(16)]; }
    case 8: return double(int64_t(rnd() >> pick(64)));
    default: return double(pick(100000)) / double(1 + pick(1000));
    }
}

struct Case {
    std::string fmt;
    std::vector<uint8_t> overflow;  // 16-aligned in use
    uint8_t reg_save[176];
    uint32_t gp, fp;
    int64_t n_slot[8];
    size_t bufsize;
};

// a conversion's reads, as libc.prx makes them: 'g' an integer slot, 'f' a vector slot, 'L' a long double
struct Reader {
    Case& c;
    uint32_t gp, fp;
    size_t over = 0;
    void put_overflow(const void* v, size_t n, size_t align) {
        over = (over + align - 1) & ~(align - 1);
        if (c.overflow.size() < over + n) c.overflow.resize(over + n);
        std::memcpy(c.overflow.data() + over, v, n);
        over += n;
    }
    void word(uint64_t v) {
        if (gp <= 40) std::memcpy(c.reg_save + gp, &v, 8), gp += 8;
        else put_overflow(&v, 8, 1);
    }
    void dbl(double d) {
        if (fp <= 160) std::memcpy(c.reg_save + fp, &d, 8), fp += 16;
        else put_overflow(&d, 8, 1);
    }
    void ldbl() {
        uint8_t b[16] = {};
        if (pick(3)) { long double v = random_double() * (pick(2) ? 1.0L : 1.0000000001L); std::memcpy(b, &v, 10); }
        else {
            // any valid encoding (the integer bit set exactly when the exponent is not zero): x87 arithmetic
            // makes no other, and an invalid one (an unnormal) leaves _Ldtob with no digits, scanning stale
            // stack past them (B0215)
            uint64_t m = rnd() >> pick(64);
            uint16_t e = uint16_t(rnd());
            if ((e & 0x7FFF) == 0x7FFF) m |= uint64_t(1) << 63;
            else if (e & 0x7FFF) m |= uint64_t(1) << 63;
            else m &= ~(uint64_t(1) << 63);
            std::memcpy(b, &m, 8), std::memcpy(b + 8, &e, 2);
        }
        put_overflow(b, 16, 16);
    }
};

uint64_t random_int() {
    switch (pick(5)) {
    case 0: return rnd();
    case 1: return uint64_t(int64_t(pick(2001)) - 1000);
    case 2: return pick(10);
    case 3: return uint64_t(int64_t(int32_t(rnd())));
    default: return rnd() >> pick(64);
    }
}

void make_case(Case& c, bool positional) {
    c.fmt.clear();
    c.overflow.assign(16, 0);
    for (auto& b : c.reg_save) b = uint8_t(rnd());
    c.gp = uint32_t(pick(8)) * 8;  // 0..56: 48 and above read the overflow area at once
    c.fp = 48 + uint32_t(pick(9)) * 16;
    Reader r{c, c.gp, c.fp};
    r.over = 0;
    std::memset(c.n_slot, 0, sizeof c.n_slot);
    const int count = 1 + int(pick(4));
    // n$ reads a slot by position whatever kind the conversion that filled it was: a %L there would read an
    // integer's bits as a long double (an unnormal, B0215), so a positional case is long doubles throughout or
    // has none
    const bool all_ld = positional && pick(4) == 0;
    static const char* const lits[] = {"", "", "a", "x=", " | ", "caf\xc3\xa9", "\xe2\x82\xac", "100%% ", "\xc3", "\x80z", "\xf0\x9f\x98\x80", "\xf8!"};
    for (int i = 0; i < count; ++i) {
        if (pick(4) == 0) c.fmt += lits[pick(12)];
        c.fmt += '%';
        if (positional) c.fmt += std::to_string(1 + pick(4)) + "$";
        static const char flags[] = "-+ #0";
        for (int f = 0; f < 5; ++f) if (pick(6) == 0) c.fmt += flags[f];
        bool star_w = false, star_p = false;
        switch (pick(5)) {
        case 0: c.fmt += std::to_string(pick(30)); break;
        case 1: if (!positional) { c.fmt += '*'; star_w = true; } break;
        default: break;
        }
        switch (pick(6)) {
        case 0: c.fmt += "." + std::to_string(pick(40)); break;
        case 1: c.fmt += "."; break;
        case 2: if (!positional) { c.fmt += ".*"; star_p = true; } break;
        case 3: c.fmt += ".-" + std::to_string(pick(9)); break;
        default: break;
        }
        static const char* const quals[] = {"", "", "", "h", "hh", "l", "ll", "j", "z", "t", "L"};
        const char* q = quals[pick(11)];
        static const char convs[] = "diouxXcspeEfgGaA%%nSCyb";
        char conv = convs[pick(sizeof convs - 1)];
        if (positional && (conv == 's' || conv == 'S' || conv == 'n' || conv == 'p' || (conv == 'c' && q[0] == 'l'))) conv = 'd';
        if (all_ld) {
            static const char floats[] = "eEfgGaA";
            conv = floats[pick(7)], q = "L";
        } else if (positional && q[0] == 'L') {
            q = "";
        }
        c.fmt += q;
        c.fmt += conv;
        if (star_w) r.word(uint64_t(int64_t(int32_t(int(pick(60)) - 30))));
        if (star_p) r.word(uint64_t(int64_t(int32_t(int(pick(50)) - 10))));
        const bool wide64 = !std::strcmp(q, "l") || !std::strcmp(q, "ll") || !std::strcmp(q, "j") || !std::strcmp(q, "z") || !std::strcmp(q, "t");
        (void)wide64;
        const int reads = positional ? 4 : 1;  // (n$ reads past the ones before it: give each a value of its kind)
        for (int k = 0; k < reads; ++k) {
            switch (conv) {
            case 'e': case 'E': case 'f': case 'g': case 'G': case 'a': case 'A':
                if (q[0] == 'L') r.ldbl(); else r.dbl(random_double());
                break;
            case 's':
                if (q[0] == 'l') r.word(pick(8) ? uint64_t(&kWides[pick(5)]) : 0);
                else r.word(pick(10) ? uint64_t(g_texts[pick(10)].t) : 0);
                break;
            case 'S': r.word(pick(8) ? uint64_t(&kWides[pick(5)]) : 0); break;
            case 'n': r.word(uint64_t(&c.n_slot[pick(8)])); break;
            case 'p': r.word(pick(4) ? rnd() : 0); break;
            case '%': case 'y': case 'b': case 'C': break;
            default: r.word(random_int()); break;
            }
        }
    }
    if (pick(6) == 0) c.fmt += lits[pick(12)];
    if (pick(40) == 0) c.fmt += pick(2) ? "%" : "%-0";  // (a format ending inside a conversion)
    c.bufsize = pick(5) == 0 ? pick(8) : 512;
}

struct Result { std::string out; int32_t ret; int64_t n_slot[8]; int err; };
using LibcVsnprintf = int32_t (*)(char*, size_t, const char*, SysvVaList*);

Result run_side(Case& c, LibcVsnprintf libc, bool native) {
    // the format with a known byte after its end (a conversion can read it), the arguments as built
    std::vector<char> fmt(c.fmt.begin(), c.fmt.end());
    fmt.push_back(0), fmt.push_back('d'), fmt.push_back(0);
    std::vector<uint8_t> over(c.overflow.size() + 64);
    uint8_t* base = reinterpret_cast<uint8_t*>((uintptr_t(over.data()) + 15) & ~uintptr_t(15));
    std::memcpy(base, c.overflow.data(), c.overflow.size());
    uint8_t regs[176];
    std::memcpy(regs, c.reg_save, sizeof regs);
    SysvVaList ap{c.gp, c.fp, base, regs};
    std::memset(c.n_slot, 0, sizeof c.n_slot);
    char buf[600];
    std::memset(buf, 0x5a, sizeof buf);
    g_libc_errno = 0, errno = 0;
    Result r;
    r.ret = native ? d1::pc_libc::format_bounded(buf, c.bufsize, fmt.data(), &ap) : libc(buf, c.bufsize, fmt.data(), &ap);
    r.err = native ? errno : g_libc_errno;
    r.out.assign(buf, sizeof buf);
    std::memcpy(r.n_slot, c.n_slot, sizeof r.n_slot);
    return r;
}
std::string g_report;
}  // namespace

extern "C" {
int* probe_libc_error() { return &g_libc_errno; }
uint64_t probe_libc_error_fn() { return uint64_t(&probe_libc_error); }
const char* probe_report() { return g_report.c_str(); }

// cases [first, first + count) of a run; 0 when all identical, else the failing case's number + 1 (report set)
uint64_t probe_run(uint64_t libc_vsnprintf, uint64_t seed, uint64_t count, int positional) {
    for (size_t i = 0; i < sizeof kTexts / sizeof *kTexts; ++i) {
        std::memset(g_texts[i].t, 0, sizeof g_texts[i].t);
        std::memcpy(g_texts[i].t, kTexts[i], std::strlen(kTexts[i]) + (i == 7 ? 3 : 0));
    }
    auto libc = reinterpret_cast<LibcVsnprintf>(libc_vsnprintf);
    Case c;
    for (uint64_t i = 0; i < count; ++i) {
        g_seed = seed * 0x9E3779B97F4A7C15ull + i;
        make_case(c, positional != 0);
        const Result a = run_side(c, libc, false), b = run_side(c, libc, true);
        if (a.out != b.out || a.ret != b.ret || std::memcmp(a.n_slot, b.n_slot, sizeof a.n_slot) || a.err != b.err) {
            const size_t na = a.out.find('\x5a') == std::string::npos ? 0 : a.out.find('\x5a');
            g_report = "format [" + c.fmt + "] size " + std::to_string(c.bufsize) + " gp " + std::to_string(c.gp) +
                       " fp " + std::to_string(c.fp) + "\n libc   " + std::to_string(a.ret) + " errno " +
                       std::to_string(a.err) + " [" + std::string(a.out.c_str()) + "]\n native " +
                       std::to_string(b.ret) + " errno " + std::to_string(b.err) + " [" + std::string(b.out.c_str()) + "]";
            (void)na;
            return i + 1;
        }
    }
    return 0;
}
}
