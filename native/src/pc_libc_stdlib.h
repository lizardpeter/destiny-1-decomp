#pragma once
// C library functions and Dinkumware internals the executable calls, as native functions with libc.prx's
// behaviour where it is the library's own (checked against libc.prx's code: tests/replay/verify_libc_stdlib.py):
// rand / srand (its generator), strcasecmp (its ASCII folding and -1 / 0 / 1 result), the case tables
// _Getptolower / _Getptoupper hand out (their contents and layout), and the integer conversions (strtol,
// strtoll / _Stoll, strtoul / _Stoul, strtoull / _Stoull: the console's long is 64-bit). strtod and _Stod are
// not here: Dinkumware's _Stodx rounds long numerals differently from a correctly rounded host strtod
// (docs/native-platform-inventory.md), so they stay libc.prx's until _Stodx is ported.
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cerrno>
#include <cstdlib>

namespace d1::pc_libc {

// libc.prx 0x203b0 / 0x20440: a 64-bit linear congruential generator, one state for the process (1 at start)
inline std::atomic<uint64_t>& rand_state() {
    static std::atomic<uint64_t> state{1};
    return state;
}
inline int32_t rand_next() {
    const uint64_t s = rand_state().load(std::memory_order_relaxed) * 0x5851F42D4C957F2Dull + 1;
    rand_state().store(s, std::memory_order_relaxed);
    return int32_t((s >> 32) & 0x3FFFFFFF);
}
inline void rand_seed(uint32_t seed) { rand_state().store(seed, std::memory_order_relaxed); }

// The case tables (libc.prx 0x80620 / 0x80830): 16-bit entries for EOF (-1) and 0..255, the C locale's ASCII
// mapping, laid out as libc.prx lays them out: the lower-case table, seven zero entries, the upper-case
// table. A caller that indexes the upper-case table with a negative char (00f78600; B0212) reads the gap and
// the end of the lower-case table, as it does on the console.
struct CaseTables {
    int16_t lower[257];
    int16_t gap[7];
    int16_t upper[257];
};
static_assert(offsetof(CaseTables, upper) - offsetof(CaseTables, lower) == 0x210);
inline const CaseTables& case_tables() {
    static const CaseTables t = [] {
        CaseTables c{};
        c.lower[0] = c.upper[0] = -1;
        for (int i = 0; i < 256; ++i) {
            c.lower[i + 1] = int16_t(i >= 'A' && i <= 'Z' ? i + 32 : i);
            c.upper[i + 1] = int16_t(i >= 'a' && i <= 'z' ? i - 32 : i);
        }
        return c;
    }();
    return t;
}
inline const int16_t* lower_table() { return case_tables().lower + 1; }
inline const int16_t* upper_table() { return case_tables().upper + 1; }

// libc.prx 0x20450: bytes compared folded to lower case; -1, 0 or 1
inline int32_t compare_folded(const char* a, const char* b) {
    const int16_t* lower = lower_table();
    for (;; ++a, ++b) {
        const int16_t x = lower[uint8_t(*a)], y = lower[uint8_t(*b)];
        if (x != y) return x < y ? -1 : 1;
        if (!*a) return 0;
    }
}

// The integer conversions, as libc.prx's Dinkumware code does them (_Stoulx 0x1b340, _Stolx 0x1abd0; strtol,
// strtoll / _Stoll, strtoul / _Stoul and strtoull / _Stoull all reach these): not the host's, which differ by
// host and from these. Kept as libc.prx has them: the signed form reads its sign and then hands the rest to
// the unsigned form, which reads white space and a sign again ("--5" and "- 5" convert; B0213); a "0x" prefix
// with no hex digit after it converts nothing (the end is the start of the string).
inline bool c_space(uint8_t c) { return c == ' ' || (c >= '\t' && c <= '\r'); }
inline int digit_of(uint8_t c, int base) {  // (libc.prx: memchr of the lowered byte in its digit string)
    static constexpr char digits[] = "0123456789abcdefghijklmnopqrstuvwxyz";
    const int16_t l = lower_table()[c];
    for (int i = 0; i < base; ++i)
        if (digits[i] == l) return i;
    return -1;
}
inline uint64_t convert_unsigned(const char* s, char** end, int32_t base, int32_t* error) {
    // the most digits after leading zeros that cannot overflow, by base (libc.prx 0x80550)
    static constexpr int8_t max_digits[37] = {0, 0, 65, 41, 33, 28, 25, 23, 22, 21, 20, 19, 18, 18, 17, 17, 17, 16, 16,
                                              16, 15, 15, 15, 15, 14, 14, 14, 14, 14, 14, 14, 13, 13, 13, 13, 13, 13};
    if (error) *error = 0;
    const char* p = s;
    while (c_space(uint8_t(*p))) ++p;
    char sign = *p;
    if (sign == '+' || sign == '-') ++p;
    else sign = '+';
    if (base < 0 || base == 1 || base > 36) {
        if (end) *end = const_cast<char*>(s);
        return 0;
    }
    if (base > 0) {
        if (base == 16 && p[0] == '0' && (p[1] | 0x20) == 'x') p += 2;
    } else {
        base = 10;
        if (p[0] == '0') {
            base = 8;
            if ((p[1] | 0x20) == 'x') p += 2, base = 16;
        }
    }
    const char* digits = p;
    const char* significant = p;
    while (*significant == '0') ++significant;
    uint64_t value = 0, before = 0;
    int last = 0;
    const char* q = significant;
    for (int d; (d = digit_of(uint8_t(*q), base)) >= 0; ++q) before = value, value = value * uint64_t(base) + uint64_t(d), last = d;
    if (q == digits) {
        if (end) *end = const_cast<char*>(s);
        return 0;
    }
    const int64_t excess = int64_t(q - significant) - max_digits[base];
    if (excess > 0 || (excess == 0 && (value < value - uint64_t(last) || (value - uint64_t(last)) / uint64_t(base) != before))) {
        errno = ERANGE;
        value = UINT64_MAX, sign = '+';
        if (error) *error = 1;
    }
    if (end) *end = const_cast<char*>(q);
    return sign == '-' ? 0 - value : value;
}
inline int64_t convert_signed(const char* s, char** end, int32_t base, int32_t* error) {
    const char* p = s;
    while (c_space(uint8_t(*p))) ++p;
    char sign = *p;
    if (sign == '+' || sign == '-') ++p;
    else sign = '+';
    char* stop;
    const uint64_t v = convert_unsigned(p, &stop, base, error);
    if (end) *end = stop;
    if (stop == p) {
        if (end) *end = const_cast<char*>(s);
        return 0;
    }
    if ((sign == '+' && int64_t(v) < 0) || (sign == '-' && v > uint64_t(INT64_MAX) + 1)) {
        errno = ERANGE;
        if (error) *error = 1;
        return sign == '-' ? INT64_MIN : INT64_MAX;
    }
    return sign == '-' ? int64_t(0 - v) : int64_t(v);
}
inline int64_t to_long(const char* s, char** end, int32_t base) { return convert_signed(s, end, base, nullptr); }
inline uint64_t to_unsigned_long(const char* s, char** end, int32_t base) { return convert_unsigned(s, end, base, nullptr); }

}  // namespace d1::pc_libc

namespace d1::pc_libc {

// qsort as libc.prx's (0x135f0 / 0x13610): Dinkumware's introsort over bytes, kept call for call (which
// elements are compared, in which order, and how equal elements move), since the order it leaves equal
// elements in is the console's. The comparator is the game's (System V). Quicksort with a fat pivot (median
// of three, of nine above 41 elements), the smaller part sorted first, 1.5 log2 n divisions allowed before a
// heap sort; 32 elements or fewer by insertion.
using GuestCompare = int32_t(__attribute__((sysv_abi))*)(const void*, const void*);
namespace sort_detail {
inline void swap(uint8_t* a, uint8_t* b, size_t size) {
    for (size_t i = 0; i < size; ++i) {
        const uint8_t t = a[i];
        a[i] = b[i], b[i] = t;
    }
}
// a <- c, c <- b, b <- a (libc.prx 0x14080)
inline void cycle(uint8_t* a, uint8_t* b, uint8_t* c, size_t size) {
    for (size_t i = 0; i < size; ++i) {
        const uint8_t t = a[i];
        a[i] = c[i], c[i] = b[i], b[i] = t;
    }
}
inline void med3(uint8_t* f, uint8_t* m, uint8_t* l, size_t size, GuestCompare cmp) {
    if (cmp(m, f) < 0) swap(f, m, size);
    if (cmp(l, m) < 0) swap(m, l, size);
    if (cmp(m, f) < 0) swap(f, m, size);
}
// libc.prx 0x14190: the hole at `hole` sifted down by swaps to the bottom, then the moved element up again
inline void adjust_heap(uint8_t* base, size_t hole, size_t bottom, size_t size, GuestCompare cmp) {
    const size_t top = hole;
    size_t child = 2 * hole + 2;
    if (child > bottom) return;
    uint8_t* at = base + hole * size;
    size_t idx = hole;
    do {
        size_t pick = child;
        if (child == bottom || cmp(base + child * size, base + (child - 1) * size) < 0) pick = child - 1;
        uint8_t* p = base + pick * size;
        swap(at, p, size);
        at = p, idx = pick, child = 2 * idx + 2;
    } while (child <= bottom);
    while (idx > top) {
        const size_t parent = (idx - 1) / 2;
        uint8_t* pp = base + parent * size;
        if (cmp(at, pp) <= 0) break;
        swap(pp, at, size);
        at = pp, idx = parent;
    }
}
inline void rotate_right(uint8_t* from, uint8_t* to, size_t size) {  // [from, to + size): the last element first
    uint8_t buf[256];
    for (size_t left = size; left;) {
        const size_t n = left < 256 ? left : 256;
        __builtin_memcpy(buf, to + size - n, n);
        __builtin_memmove(from + n, from, size_t(to - from) + size - n);
        __builtin_memcpy(from, buf, n);
        left -= n;
    }
}
inline void finish(uint8_t* base, size_t n, size_t size, GuestCompare cmp) {
    if (n > 32) {  // the divisions ran out: heap sort
        for (size_t i = n / 2; i-- > 0;) adjust_heap(base, i, n, size, cmp);
        for (uint8_t* last = base + (n - 1) * size; n > 1; last -= size) {
            swap(base, last, size);
            adjust_heap(base, 0, --n, size, cmp);
        }
        return;
    }
    if (n < 2) return;
    uint8_t* prev = base;
    for (size_t k = n - 1; k; --k, prev += size) {
        uint8_t* cur = prev + size;
        if (cmp(cur, base) < 0) {
            rotate_right(base, cur, size);
            continue;
        }
        uint8_t* at = prev;
        while (cmp(cur, at) < 0) at -= size;
        if (at != prev) rotate_right(at + size, cur, size);
    }
}
inline void sort(uint8_t* first, size_t n, size_t ideal, size_t size, GuestCompare cmp) {
    while (n > 32 && ideal) {
        uint8_t* const end = first + n * size;
        uint8_t* const last = end - size;
        const size_t half = n / 2;
        uint8_t* const mid = first + half * size;
        if (n - 1 > 40) {
            const size_t step = ((n - 1) >> 3) + 1, s = step * size;
            med3(first, first + s, first + 2 * s, size, cmp);
            med3(mid - s, mid, mid + s, size, cmp);
            med3(last - 2 * s, last - s, last, size, cmp);
            med3(first + s, mid, last - s, size, cmp);
        } else {
            med3(first, mid, last, size, cmp);
        }
        uint8_t* pfirst = mid;
        while (first < pfirst && cmp(pfirst - size, pfirst) == 0) pfirst -= size;
        uint8_t* plast = mid + size;
        while (plast < end && cmp(plast, pfirst) == 0) plast += size;
        uint8_t *gfirst = plast, *glast = pfirst;
        for (;;) {
            for (; gfirst < end; gfirst += size) {
                const int32_t c = cmp(pfirst, gfirst);
                if (c < 0) continue;
                if (c > 0) break;
                swap(plast, gfirst, size), plast += size;
            }
            for (; first < glast; glast -= size) {
                const int32_t c = cmp(glast - size, pfirst);
                if (c < 0) continue;
                if (c > 0) break;
                pfirst -= size, swap(pfirst, glast - size, size);
            }
            if (glast == first && gfirst == end) break;
            if (glast == first) {  // no room below: the pivot moves up
                if (plast == gfirst) swap(gfirst, pfirst, size);
                else cycle(gfirst, pfirst, plast, size);
                plast += size, pfirst += size, gfirst += size;
            } else if (gfirst == end) {  // no room above: the pivot moves down
                glast -= size;
                if (pfirst == glast + size) swap(pfirst - size, plast - size, size);
                else cycle(glast, plast - size, pfirst - size, size);
                pfirst -= size, plast -= size;
            } else {
                glast -= size;
                swap(gfirst, glast, size);
                gfirst += size;
            }
        }
        ideal = (ideal >> 1) + (ideal >> 2);
        const size_t left = size_t(pfirst - first) / size, right = size_t(end - plast) / size;
        if (left > right) {
            sort(plast, right, ideal, size, cmp);
            n = left;
        } else {
            sort(first, left, ideal, size, cmp);
            first = plast, n = right;
        }
    }
    finish(first, n, size, cmp);
}
}  // namespace sort_detail
inline void sort_array(void* base, size_t n, size_t size, GuestCompare cmp) {
    if (!base || !cmp) return;
    sort_detail::sort(static_cast<uint8_t*>(base), n, n, size, cmp);
}

}  // namespace d1::pc_libc
