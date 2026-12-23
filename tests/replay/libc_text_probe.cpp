// The probe for verify_libc_text.py: native/src/pc_libc_scanf.cpp, pc_libc_wprintf.cpp and pc_libc_text.cpp
// beside libc.prx's own sscanf, vswprintf, swprintf, gmtime, localtime, asctime, ctime, _Syserror_map and _Flt.
// Each case is generated here from a seed and run on both sides over copies of the same memory: what was
// written, the return value and errno must be identical.
#include <cerrno>
#include <cmath>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <string>
#include <vector>

#include "nid.h"
#include "pc_libc_text.h"

namespace d1 {
void* native_text_import(const std::string& nid, bool is_object);
void log(const char* fmt, ...) {
    va_list a;
    va_start(a, fmt);
    std::vfprintf(stderr, fmt, a);
    va_end(a);
}
}  // namespace d1

using namespace d1::pc_libc;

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
template <size_t N> const char* pick(const char* const (&list)[N]) { return list[pick(N)]; }
int g_libc_errno;
int32_t g_zone[2];
std::string g_report;

// ---------------------------------------------------------------- what libc.prx imports
int* libc_error() { return &g_libc_errno; }
int32_t libc_gettimezone(int32_t* zone) {
    zone[0] = g_zone[0], zone[1] = g_zone[1];
    return 0;
}
uint8_t g_tls[0x4000];
void* libc_tls(const uint64_t* index) { return g_tls + index[1]; }
int32_t libc_constraint(const char*) { return '\n'; }  // (in place of 0xf740, which writes to its own stderr)

double random_double() {
    switch (pick(9)) {
    case 0: { uint64_t b = rnd(); double d; std::memcpy(&d, &b, 8); return d; }
    case 1: return double(int64_t(pick(2000001)) - 1000000) / 1000.0;
    case 2: return double(pick(1000000)) * 1e-6;
    case 3: return double(pick(200)) + 0.5;
    case 4: return 0.125 * double(int64_t(pick(64)) - 32);
    case 5: return std::ldexp(double(int64_t(rnd() >> 11)) / 9007199254740992.0, int(pick(2100)) - 1075);
    case 6: return std::pow(10.0, double(int(pick(620)) - 310)) * (pick(2) ? 1 : -1);
    case 7: { const double s[] = {0.0, -0.0, INFINITY, -INFINITY, NAN, -NAN, 5e-324, 2.2250738585072014e-308, 1.7976931348623157e308, 1.0, 0.1, 9.5, 0.95, 99.5, 1e22, 1e23}; return s[pick(16)]; }
    default: return double(int64_t(rnd() >> pick(64)));
    }
}
long double random_long_double() {
    if (pick(3)) return random_double() * (pick(2) ? 1.0L : 1.0000000001L);
    // any valid encoding (the integer bit set exactly when the exponent is not zero; B0215)
    uint64_t m = rnd() >> pick(64);
    const uint16_t e = uint16_t(rnd());
    if (e & 0x7FFF) m |= uint64_t(1) << 63;
    else m &= ~(uint64_t(1) << 63);
    long double v = 0;
    std::memcpy(&v, &m, 8), std::memcpy(reinterpret_cast<char*>(&v) + 8, &e, 2);
    return v;
}

// ---------------------------------------------------------------- sscanf
std::string digits(size_t n, bool hex) {
    std::string s;
    const uint64_t style = pick(6);
    while (s.size() < n) s += style == 0 ? '0' : style == 1 ? '9' : hex ? "0123456789abcdefABCDEF"[pick(22)] : char('0' + pick(10));
    return s;
}
std::string integer_text() {
    static const char* const signs[] = {"", "", "", "", "-", "+", "--", "+-", "- "};
    static const char* const bases[] = {"", "", "", "0", "00", "0x", "0X", "0x0", "0xg", "x"};
    return std::string(pick(signs)) + pick(bases) + digits(pick(4) ? pick(8) : pick(44), pick(3) == 0);
}
std::string float_text() {
    static const char* const signs[] = {"", "", "", "-", "+", "-+"};
    std::string s = pick(signs);
    char buf[80];
    switch (pick(9)) {
    case 0: std::snprintf(buf, sizeof buf, "%.*g", int(1 + pick(22)), random_double()); return s + buf;
    case 1: std::snprintf(buf, sizeof buf, "%.*Lg", int(1 + pick(24)), random_long_double()); return s + buf;
    case 2: std::snprintf(buf, sizeof buf, "%a", random_double()); return s + buf;
    case 3: std::snprintf(buf, sizeof buf, "%La", random_long_double()); return s + buf;
    case 4: std::snprintf(buf, sizeof buf, "%.*g", int(1 + pick(12)), double(float(random_double())) * std::pow(2.0, -double(pick(60)))); return s + buf;
    case 5: {
        static const char* const words[] = {"inf", "INF", "infinity", "Infinity", "infinit", "infinix", "in", "i",
                                            "nan", "NaN", "nan()", "nan(abc_123)", "nan(", "nan(x y)", "na", "nanx",
                                            "iNfInItY", "", ".", "e5", ".e1", "0x", "0x.", "0x.p1", "0xg", "1e", "1e+",
                                            "00.", "0.", "1..2", "0x1p", "1\x80", "1e-0045", "0e0000000099"};
        return s + pick(words);
    }
    default: {
        const bool hex = pick(3) == 0;
        if (hex) s += pick(2) ? "0x" : "0X";
        if (pick(4)) s += std::string(pick(4) ? 0 : pick(60), '0') + digits(pick(5) ? pick(24) : pick(70), hex);
        if (pick(3)) s += "." + std::string(pick(4) ? 0 : pick(60), '0') + digits(pick(5) ? pick(24) : pick(70), hex);
        if (pick(2)) {
            static const char* const exps[] = {"", "+", "-", "-", "+0", "-00", "x"};
            s += hex ? (pick(2) ? 'p' : 'P') : (pick(2) ? 'e' : 'E');
            s += pick(exps);
            s += pick(3) ? std::to_string(pick(60)) : pick(4) ? std::to_string(pick(17000)) : digits(pick(12), false);
        }
        return s;
    }
    }
}
struct ScanCase {
    std::string text, fmt;
    std::vector<uint64_t> args;  // a slot's number + 1, or a size with the top bit set
};
constexpr int kArgs = 12;
constexpr size_t kSlot = 1536;
void make_scan(ScanCase& c, bool nulls) {
    c.text.clear(), c.fmt.clear(), c.args.clear();
    static const char* const gaps[] = {"", "", "", "", " ", "  ", "\t\n", ",", ":", "x", "\xc3\xa9", "/", "\xa0", "%"};
    static const char* const words[] = {"hello", "a", "caf\xc3\xa9", "\xe2\x82\xac", "x-y", "]b", "^a-z", "0123456789",
                                        "AbCdEf", "\xff\xfe", "\x80", "long_word_of_more_than_sixteen", "", "z z"};
    static const char* const sets[] = {"[a-z]", "[^a-z]", "[abc]", "[^ ]", "[]ab]", "[^]a]", "[a-zA-Z0-9]", "[-a]",
                                       "[a-]", "[z-a]", "[0-9.]", "[^\n]", "[a-c-e]", "[a", "[]", "[\x80-\xff]", "[^,:/]", "[x-y-z]", "[_a-z]", "[^xa-c5]"};
    static const char* const quals[] = {"", "", "", "h", "hh", "l", "l", "ll", "j", "z", "t", "L", "q"};
    const int count = 1 + int(pick(4));
    for (int i = 0; i < count; ++i) {
        // (now and then the text and the format part ways)
        const std::string gap = pick(gaps);
        if (pick(12)) c.text += gap;
        else c.text += pick(gaps);
        if (gap == "%") c.fmt += "%%";
        else if (pick(12)) c.fmt += gap;
        c.fmt += '%';
        const bool suppress = pick(8) == 0;
        if (suppress) c.fmt += '*';
        const uint64_t width = pick(3) ? 0 : pick(4) ? 1 + pick(12) : pick(70);
        if (width || pick(20) == 0) c.fmt += std::to_string(width);
        static const char kinds[] = "ddiiuoxXpeEfgGaAeffsssScc[[[[n%Cy";
        const char kind = kinds[pick(sizeof kinds - 1)];
        const bool text = std::strchr("sSc[", kind);
        const std::string qual = pick(quals);
        // (a wide conversion whose precision runs out reads the next character again until its width does: with
        // no width, two thousand million times)
        const bool endless = text && !width && (qual == "l" || kind == 'S');
        switch (endless ? 20 : pick(text ? 4 : 12)) {
        case 0: c.fmt += "." + std::to_string(pick(20)); break;
        // (read from the first argument on, whatever the conversions have read: an address, or one of the sizes
        // after the last)
        case 1: if (!nulls) c.fmt += ".*"; break;
        case 2: if (pick(6) == 0) c.fmt += pick(2) ? "." : ".99999999999999999999999"; break;
        default: break;
        }
        c.fmt += qual;
        if (kind == '[') {
            const std::string set = pick(sets);
            c.fmt += set;
            if (set == "[a" || set == "[]") i = count;  // (one with no end takes in the conversions after it)
        } else {
            c.fmt += kind;
        }
        if (!suppress && !std::strchr("%Cy", kind)) c.args.push_back(nulls && pick(2) ? 0 : 1 + pick(6));
        if (pick(6) == 0) c.text += pick(2) ? " " : "\t ";
        switch (kind) {
        case 's': case 'S': case 'c': case '[': c.text += pick(words); break;
        case 'n': break;
        case '%': c.text += pick(5) ? "%" : "x"; break;
        case 'd': case 'i': case 'u': case 'o': case 'x': case 'X': case 'p': c.text += integer_text(); break;
        default: c.text += float_text(); break;
        }
    }
    if (pick(8) == 0) c.fmt += pick(gaps);
    if (pick(60) == 0) c.fmt += pick(2) ? "%" : "%*5";
    c.args.push_back(1 + pick(6));  // (for a format ending inside a conversion)
    while (c.args.size() < kArgs) c.args.push_back(uint64_t(1) << 63 | (1 + pick(20)));
    if (pick(20) == 0) c.text.resize(pick(c.text.size() + 1));
}
struct ScanResult { int32_t ret; int err; std::vector<uint8_t> slots; };
using Sscanf = int32_t (*)(const char*, const char*, ...);
ScanResult run_scan(const ScanCase& c, Sscanf f, bool native) {
    std::string fmt = c.fmt;
    fmt.push_back(0), fmt.push_back('d'), fmt.push_back(0);
    alignas(16) static uint8_t slots[8][kSlot];
    std::memset(slots, 0x5a, sizeof slots);
    uint64_t a[kArgs];
    for (int i = 0; i < kArgs; ++i) {
        const uint64_t v = c.args[size_t(i)];
        a[i] = v >> 63 ? v & ~(uint64_t(1) << 63) : v ? uint64_t(slots[v - 1]) : 0;
    }
    g_libc_errno = errno = 0;
    ScanResult r;
    r.ret = f(c.text.c_str(), fmt.data(), a[0], a[1], a[2], a[3], a[4], a[5], a[6], a[7], a[8], a[9], a[10], a[11]);
    r.err = native ? errno : g_libc_errno;
    r.slots.assign(&slots[0][0], &slots[0][0] + sizeof slots);
    return r;
}

// ---------------------------------------------------------------- vswprintf
const char* const kTexts[] = {"hello world", "", "x", "caf\xc3\xa9 \xe2\x82\xac", "bad \x80 byte", "%d %s",
                              "0123456789abcdefghijklmnopqrstuvwxyz0123456789abcdefghijklmnopqrstuvwxyz0123456789",
                              "ends mid \xe2\x82", "\xed\xa0\x80 surrogate", "tab\there"};
struct Wide { uint16_t w[24]; };
const Wide kWides[] = {{{'w', 'i', 'd', 'e', 0}}, {{0}}, {{0xe9, 0x20ac, 0x7ff, 0x800, 'z', 0}}, {{0xd83d, 0xde00, 0}},
                       {{'0', '1', '2', '3', '4', '5', '6', '7', '8', '9', 'a', 'b', 'c', 'd', 'e', 'f', 'g', 'h', 0}}};
struct PrintCase {
    std::u16string fmt;
    std::vector<uint8_t> overflow;
    uint8_t reg_save[176];
    uint32_t gp, fp;
    int64_t n_slot[8];
    size_t size;
};
struct Arguments {  // placed where the read rules look for them
    PrintCase& c;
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
        const long double v = random_long_double();
        uint8_t b[16] = {};
        std::memcpy(b, &v, 10);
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
void make_print(PrintCase& c, bool positional) {
    std::u16string& f = c.fmt;
    f.clear();
    const auto add = [&f](const std::string& s) { f.append(s.begin(), s.end()); };
    c.overflow.assign(16, 0);
    for (auto& b : c.reg_save) b = uint8_t(rnd());
    c.gp = uint32_t(pick(8)) * 8;
    c.fp = 48 + uint32_t(pick(9)) * 16;
    Arguments r{c, c.gp, c.fp};
    const bool all_ld = positional && pick(4) == 0;  // (n$ reads by position whatever the kind: see libc_printf_probe.cpp)
    static const char16_t* const lits[] = {u"", u"", u"a", u"x=", u" | ", u"caf\u00e9", u"\u20ac", u"100%% ", u"\xd83d", u"\xffff!"};
    const int count = 1 + int(pick(4));
    for (int i = 0; i < count; ++i) {
        if (pick(4) == 0) f += lits[pick(10)];
        f += u'%';
        if (positional) add(std::to_string(1 + pick(4)) + "$");
        for (const char flag : std::string("-+ #0")) if (pick(6) == 0) f += char16_t(flag);
        bool star_w = false, star_p = false;
        switch (pick(5)) {
        case 0: add(std::to_string(pick(pick(6) ? 30 : 150))); break;
        case 1: if (!positional) f += u'*', star_w = true; break;
        default: break;
        }
        switch (pick(6)) {
        case 0: add("." + std::to_string(pick(40))); break;
        case 1: f += u'.'; break;
        case 2: if (!positional) add(".*"), star_p = true; break;
        case 3: add(".-" + std::to_string(pick(9))); break;
        default: break;
        }
        static const char* const quals[] = {"", "", "", "h", "hh", "l", "ll", "j", "z", "t", "L"};
        std::string q = pick(quals);
        static const char16_t convs[] = u"diouxXcsspeEfFgGaA%%nSCyb\u0164\u0441";  // (the last two: low bytes 'd', 'A')
        char16_t conv = convs[pick(sizeof convs / 2 - 1)];
        if (positional && (conv == 's' || conv == 'n' || conv == 'p')) conv = 'd';
        if (all_ld) conv = u"eEfgGaA"[pick(7)], q = "L";
        else if (positional && q == "L") q = "";
        add(q);
        f += conv;
        if (star_w) r.word(uint64_t(int64_t(int32_t(int(pick(60)) - 30))));
        if (star_p) r.word(uint64_t(int64_t(int32_t(int(pick(50)) - 10))));
        for (int k = positional ? 4 : 1; k > 0; --k) {
            switch (conv) {
            case 'e': case 'E': case 'f': case 'F': case 'g': case 'G': case 'a': case 'A':
                if (q == "L") r.ldbl(); else r.dbl(random_double());
                break;
            case 's':
                if (q == "l") r.word(pick(8) ? uint64_t(&kWides[pick(5)]) : 0);
                else r.word(pick(10) ? uint64_t(kTexts[pick(10)]) : 0);
                break;
            case 'n': r.word(uint64_t(&c.n_slot[pick(8)])); break;
            case 'c': r.word(pick(3) ? 0x20 + pick(0x60) : random_int()); break;
            case '%': case 'y': case 'b': case 'S': case 'C': case 0x164: case 0x441: break;
            default: r.word(random_int()); break;
            }
        }
    }
    if (pick(6) == 0) f += lits[pick(10)];
    if (pick(40) == 0) add(pick(2) ? "%" : "%-0");
    c.size = pick(5) == 0 ? pick(24) : 800;
}
struct PrintResult { std::u16string out; int32_t ret; int64_t n_slot[8]; int err; };
using Vswprintf = int32_t (*)(uint16_t*, size_t, const uint16_t*, const SysvVaList*);
PrintResult run_print(PrintCase& c, Vswprintf f, bool native) {
    std::u16string fmt = c.fmt;
    fmt.push_back(0), fmt.push_back('d'), fmt.push_back(0);
    std::vector<uint8_t> over(c.overflow.size() + 64);
    uint8_t* base = reinterpret_cast<uint8_t*>((uintptr_t(over.data()) + 15) & ~uintptr_t(15));
    std::memcpy(base, c.overflow.data(), c.overflow.size());
    const SysvVaList ap{c.gp, c.fp, base, c.reg_save};
    std::memset(c.n_slot, 0, sizeof c.n_slot);
    static uint16_t buf[900];
    std::memset(buf, 0x5a, sizeof buf);
    g_libc_errno = errno = 0;
    PrintResult r;
    r.ret = f(buf, c.size, reinterpret_cast<const uint16_t*>(fmt.data()), &ap);
    r.err = native ? errno : g_libc_errno;
    r.out.assign(buf, buf + 900);
    std::memcpy(r.n_slot, c.n_slot, sizeof r.n_slot);
    return r;
}

std::string shown(const std::u16string& s) {
    std::string t;
    char b[8];
    for (const char16_t c : s) {
        if (!c) break;
        if (c >= ' ' && c < 0x7f) t += char(c);
        else std::snprintf(b, sizeof b, "\\u%04x", unsigned(c)), t += b;
    }
    return t;
}
std::string shown(const std::string& s) {
    std::string t;
    char b[8];
    for (const char c : s) {
        if (c >= ' ' && c < 0x7f) t += c;
        else std::snprintf(b, sizeof b, "\\x%02x", unsigned(uint8_t(c))), t += b;
    }
    return t;
}
template <class F> F entry(const char* name) { return reinterpret_cast<F>(d1::native_text_import(d1::nid_of(name), false)); }
}  // namespace

extern "C" {
// what the test writes into libc.prx's import slots, by number
uint64_t probe_import(int which) {
    switch (which) {
    case 0: return uint64_t(&libc_error);
    case 1: return uint64_t(&libc_tls);
    case 2: return uint64_t(&libc_gettimezone);
    default: return uint64_t(&libc_constraint);
    }
}
const char* probe_report() { return g_report.c_str(); }

// each returns 0 when all cases are identical, else the failing case's number + 1
uint64_t probe_scan(uint64_t libc, uint64_t seed, uint64_t count, int nulls, uint64_t* stored) {
    const auto native = entry<Sscanf>("sscanf");
    ScanCase c;
    for (uint64_t i = 0; i < count; ++i) {
        g_seed = seed * 0x9E3779B97F4A7C15ull + i;
        make_scan(c, nulls != 0);
        const ScanResult a = run_scan(c, reinterpret_cast<Sscanf>(libc), false), b = run_scan(c, native, true);
        if (a.ret > 0) *stored += uint64_t(a.ret);
        if (a.ret != b.ret || a.err != b.err || a.slots != b.slots) {
            g_report = "text [" + shown(c.text) + "] format [" + shown(c.fmt) + "]\n libc   " + std::to_string(a.ret) +
                       " errno " + std::to_string(a.err) + "\n native " + std::to_string(b.ret) + " errno " + std::to_string(b.err);
            char at[96];
            for (size_t k = 0; k < a.slots.size(); ++k)
                if (a.slots[k] != b.slots[k]) {
                    std::snprintf(at, sizeof at, "\n slot %zu byte %zu: %02x / %02x", k / kSlot, k % kSlot, a.slots[k], b.slots[k]);
                    g_report += at;
                    break;
                }
            return i + 1;
        }
    }
    return 0;
}

uint64_t probe_print(uint64_t libc, uint64_t seed, uint64_t count, int positional) {
    PrintCase c;
    for (uint64_t i = 0; i < count; ++i) {
        g_seed = seed * 0x9E3779B97F4A7C15ull + i;
        make_print(c, positional != 0);
        const PrintResult a = run_print(c, reinterpret_cast<Vswprintf>(libc), false), b = run_print(c, entry<Vswprintf>("vswprintf"), true);
        if (a.out != b.out || a.ret != b.ret || std::memcmp(a.n_slot, b.n_slot, sizeof a.n_slot) || a.err != b.err) {
            g_report = "format [" + shown(c.fmt) + "] size " + std::to_string(c.size) + "\n libc   " + std::to_string(a.ret) +
                       " errno " + std::to_string(a.err) + " [" + shown(a.out) + "]\n native " + std::to_string(b.ret) +
                       " errno " + std::to_string(b.err) + " [" + shown(b.out) + "]";
            return i + 1;
        }
    }
    return 0;
}

// swprintf entered as the game enters it: integers, strings and doubles in registers and on the stack
uint64_t probe_swprintf(uint64_t libc, uint64_t seed, uint64_t count) {
    using Swprintf = int32_t (*)(uint16_t*, size_t, const uint16_t*, ...);
    const Swprintf f[2] = {reinterpret_cast<Swprintf>(libc), entry<Swprintf>("swprintf")};
    const auto* fmt = reinterpret_cast<const uint16_t*>(
        u"%d %f %ls|%llu %.2f %g %e %s %.1f %x %5.3f %g %g %.0f %d %Lf %f");
    for (uint64_t i = 0; i < count; ++i) {
        g_seed = seed * 0x9E3779B97F4A7C15ull + i;
        const int d0 = int(rnd()), d1 = int(rnd());
        const unsigned long long u = rnd();
        double x[10];
        for (double& v : x) v = random_double();
        const long double l = random_long_double();
        const size_t n = pick(4) ? 2000 : pick(120);
        static uint16_t out[2][2000];
        int32_t r[2];
        for (int k = 0; k < 2; ++k) {
            std::memset(out[k], 0x5a, sizeof out[k]);
            r[k] = f[k](out[k], n, fmt, d0, x[0], &kWides[i % 5], u, x[1], x[2], x[3], kTexts[i % 4], x[4],
                        unsigned(d1), x[5], x[6], x[7], x[8], d1, l, x[9]);
        }
        if (r[0] != r[1] || std::memcmp(out[0], out[1], sizeof out[0])) {
            g_report = "swprintf " + std::to_string(r[0]) + " / " + std::to_string(r[1]);
            return i + 1;
        }
    }
    return 0;
}

uint64_t probe_time(uint64_t gm, uint64_t local, uint64_t asc, uint64_t c_time, uint64_t seed, uint64_t count) {
    using Break = const ConsoleTm* (*)(const int64_t*);
    using Text = char* (*)(const ConsoleTm*);
    using TimeText = char* (*)(const int64_t*);
    const auto same = [](const void* a, const void* b, size_t n) { return !std::memcmp(a, b, n); };
    const auto native_gm = entry<Break>("gmtime"), native_local = entry<Break>("localtime");
    const auto native_asc = entry<Text>("asctime");
    const auto native_ctime = entry<TimeText>("ctime");
    static const char* const zones[] = {"UTC0", "EST5EDT4,M3.2.0,M11.1.0", "IST-5:30", "NZST-12NZDT-13,M9.5.0,M4.1.0", "NST3:30NDT2:30,M3.2.0,M11.1.0", "<+14>-14"};
    for (uint64_t i = 0; i < count; ++i) {
        g_seed = seed * 0x9E3779B97F4A7C15ull + i;
        int64_t t;
        switch (pick(6)) {
        case 0: t = int64_t(pick(4102444800)); break;                          // 1970 .. 2099
        case 1: t = int64_t(pick(5000)) * 86400 * 73 - 2208988800 + int64_t(pick(5)) - 2; break;  // by midnight
        case 2: t = int64_t(rnd() >> 24) - (int64_t(1) << 39); break;
        case 3: t = -int64_t(pick(2208988800 + 100000)); break;                // to 1900 and before
        case 4: t = int64_t(rnd()) >> pick(64); break;                         // anything
        default: t = 1764000000 + int64_t(pick(100000000)); break;
        }
        const auto fail = [&](const char* what) {
            g_report = std::string(what) + " at " + std::to_string(t) + " zone " + std::to_string(g_zone[0]) + " " + std::to_string(g_zone[1]);
            return i + 1;
        };
        if (!same(reinterpret_cast<Break>(gm)(&t), native_gm(&t), sizeof(ConsoleTm))) return fail("gmtime");
        g_zone[0] = (int(pick(105)) - 48) * 15, g_zone[1] = pick(2) ? 0 : pick(4) ? 60 : int(pick(7)) * 15 - 30;
        ConsoleTm tm;
        local_time(&tm, t, {g_zone[0], g_zone[1]});
        if (!same(reinterpret_cast<Break>(local)(&t), &tm, sizeof tm)) return fail("localtime");
        // the text, over the same earlier contents: fields in range, and now and then not
        if (pick(4) == 0) {
            int32_t* const f = &tm.sec;
            for (int k = int(pick(4)); k >= 0; --k) f[pick(9)] = pick(2) ? int32_t(pick(400)) - 100 : int32_t(rnd());
        }
        char* const libc_text = reinterpret_cast<Text>(asc)(&tm);
        char* const native_text = native_asc(&tm);
        std::memset(libc_text, 0x5a, 26), std::memset(native_text, 0x5a, 26);
        reinterpret_cast<Text>(asc)(&tm), native_asc(&tm);
        if (!same(libc_text, native_text, 26)) {
            g_report = "asctime [" + shown(std::string(libc_text, 26)) + "] / [" + shown(std::string(native_text, 26)) + "]";
            return i + 1;
        }
        if (i % 16) continue;
        // the PC's zone handed to libc.prx: localtime and ctime agree through the imports; and at the present
        // moment with the PC's own clock
        setenv("TZ", zones[pick(6)], 1);
        const ZoneMinutes zone = pc_time_zone();
        g_zone[0] = zone.standard, g_zone[1] = zone.daylight;
        if (!same(reinterpret_cast<Break>(local)(&t), native_local(&t), sizeof tm)) return fail("localtime (import)");
        if (std::strcmp(reinterpret_cast<TimeText>(c_time)(&t), native_ctime(&t))) return fail("ctime");
        time_t now = std::time(nullptr);
        struct tm here;
        localtime_r(&now, &here);
        t = now;
        const ConsoleTm* const g = native_local(&t);
        if (g->min != here.tm_min || g->hour != here.tm_hour || g->mday != here.tm_mday || g->mon != here.tm_mon ||
            g->year != here.tm_year || g->yday != here.tm_yday || g->wday != here.tm_wday || g->isdst != (here.tm_isdst > 0))
            return fail("the PC's clock");
    }
    return 0;
}

// _Syserror_map over every small code, and _Flt's bytes
uint64_t probe_constants(uint64_t syserror, uint64_t flt) {
    using Error = const char* (*)(int32_t);
    const auto native = entry<Error>("_ZSt13_Syserror_mapi");
    for (int32_t e = -3000; e < 5000; ++e) {
        const char *a = reinterpret_cast<Error>(syserror)(e), *b = native(e);
        if (!a != !b || (a && std::strcmp(a, b))) {
            g_report = "error " + std::to_string(e) + ": " + (a ? a : "none") + " / " + (b ? b : "none");
            return 1;
        }
    }
    if (std::memcmp(reinterpret_cast<const void*>(flt), d1::native_text_import(d1::nid_of("_Flt"), true), 0x50)) {
        g_report = "_Flt";
        return 1;
    }
    return 0;
}
}
