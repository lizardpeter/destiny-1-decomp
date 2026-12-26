// 16-bit text functions. The case tables are the engine's, independent of the host locale.
// Proposed path and names (records/names.tsv).
#include "d1/image.h"

namespace d1::engine {
namespace {
using CaseFn = D1_GAME_ABI uint16_t(uint16_t);
constexpr uint64_t kLower = 0x00065b80, kUpper = 0x00065cc0;

uint64_t length(const uint16_t* text, uint64_t limit = UINT64_MAX) {
    uint64_t i = 0;
    while (i < limit && text[i]) ++i;
    return i;
}

int32_t compare(const uint16_t* a, const uint16_t* b, int64_t last, bool folded) {
    for (int64_t i = 0; i <= last; ++i) {
        const auto x = folded ? game_function<CaseFn>(kLower)(a[i]) : a[i];
        const auto y = folded ? game_function<CaseFn>(kLower)(b[i]) : b[i];
        if (x != y) return x < y ? -1 : 1;
        if (!x) return 0;
    }
    return 0;
}

uint16_t* copy_units(uint16_t* dest, const uint16_t* src, int32_t count) {
    for (int32_t i = 0; i < count; ++i) {
        const auto c = src[i];
        dest[i] = c;
        if (!c) break;
    }
    return dest;
}

uint16_t* change_case(uint16_t* text, int32_t last, uint64_t function) {
    for (int64_t i = 0; i <= last && text[i]; ++i) text[i] = game_function<CaseFn>(function)(text[i]);
    return text;
}
}  // namespace

D1_GAME_ABI int32_t wide_compare(const uint16_t* a, const uint16_t* b) {
    return compare(a, b, INT64_MAX, false);
}
D1_FAITHFUL(00065800, wide_compare);

D1_GAME_ABI uint64_t wide_length(const uint16_t* src) {
    return length(src);
}
D1_FAITHFUL(00065850, wide_length);

D1_GAME_ABI uint64_t wide_length_bounded(const uint16_t* src, uint64_t limit) {
    return length(src, limit);
}
D1_FAITHFUL(00065880, wide_length_bounded);

D1_GAME_ABI uint64_t wide_length_bounded_i32(const uint16_t* src, int32_t limit) {
    // MOVSXD followed by an unsigned compare: a negative limit acts as a very large bound.
    return length(src, uint64_t(int64_t(limit)));
}
D1_FAITHFUL(000658b0, wide_length_bounded_i32);

D1_GAME_ABI uint16_t* wide_append(uint16_t* dest, const uint16_t* src, int32_t capacity) {
    const uint64_t used = length(dest);
    int32_t remaining = int32_t(uint32_t(capacity) - uint32_t(used));
    uint16_t* out = dest + used;
    while (*src && remaining > 1) {
        *out++ = *src++;
        --remaining;
    }
    *out = 0;
    return dest;
}
D1_FAITHFUL(00065910, wide_append);

D1_GAME_ABI int32_t wide_compare_through(const uint16_t* a, const uint16_t* b, int32_t last) {
    return compare(a, b, last, false);
}
D1_FAITHFUL(00065980, wide_compare_through);

D1_GAME_ABI uint16_t* wide_copy_units(uint16_t* dest, const uint16_t* src, int32_t count) {
    return copy_units(dest, src, count);
}
D1_FAITHFUL(000659d0, wide_copy_units);

D1_GAME_ABI uint16_t* wide_copy(uint16_t* dest, const uint16_t* src, int32_t capacity) {
    // A positive capacity includes the last slot, written even if an earlier zero was copied.
    copy_units(dest, src, capacity - 1);
    dest[capacity - 1] = 0;
    return dest;
}
D1_FAITHFUL(00065a00, wide_copy);

D1_GAME_ABI const uint16_t* wide_find(const uint16_t* text, const uint16_t* needle) {
    if (!*needle) return text;
    const auto bytes = length(needle) * sizeof(uint16_t);
    using Compare = D1_GAME_ABI int32_t(const void*, const void*, uint64_t);
    for (; *text; ++text) {
        if (*text == *needle && !game_function<Compare>(0x012aa820)(text, needle, bytes)) return text;
    }
    return nullptr;
}
D1_FAITHFUL(00065a70, wide_find);

D1_GAME_ABI uint16_t* wide_lower_through(uint16_t* text, int32_t last) {
    return change_case(text, last, kLower);
}
D1_FAITHFUL(00065b20, wide_lower_through);

D1_GAME_ABI uint16_t wide_lower(uint16_t c) {
    // The ranges include the multiplication and division signs (B0305).
    if ((c >= 'A' && c <= 'Z') || (c >= 0xc0 && c <= 0xde) || (c >= 0x391 && c <= 0x3a9)) return c + 0x20;
    if (!(c & 1) && ((c >= 0x100 && c <= 0x136) || (c >= 0x14a && c <= 0x176) ||
                     (c >= 0x1a0 && c <= 0x1fe))) return c + 1;
    if ((c & 1) && ((c >= 0x139 && c <= 0x147) || (c >= 0x179 && c <= 0x17d))) return c + 1;
    if (c == 0x178) return 0xff;
    if (c == 0x18f) return 0x259;
    if (c == 0xe051) return 0xdf;
    return c;
}
D1_FAITHFUL(00065b80, wide_lower);

D1_GAME_ABI uint16_t* wide_upper_through(uint16_t* text, int32_t last) {
    return change_case(text, last, kUpper);
}
D1_FAITHFUL(00065c60, wide_upper_through);

D1_GAME_ABI uint16_t wide_upper(uint16_t c) {
    if ((c >= 'a' && c <= 'z') || (c >= 0xe0 && c <= 0xfe) || (c >= 0x3b1 && c <= 0x3c9)) return c - 0x20;
    if ((c & 1) && ((c >= 0x101 && c <= 0x137) || (c >= 0x14b && c <= 0x177) ||
                    (c >= 0x1a1 && c <= 0x1ff))) return c - 1;
    // The original starts at 0x140 even though the matching lowercase rule starts at 0x139 (B0305).
    if (!(c & 1) && ((c >= 0x140 && c <= 0x148) || (c >= 0x17a && c <= 0x17e))) return c - 1;
    if (c == 0xff) return 0x178;
    if (c == 0x259) return 0x18f;
    if (c == 0xdf) return 0xe051;
    return c;
}
D1_FAITHFUL(00065cc0, wide_upper);

D1_GAME_ABI int32_t wide_compare_folded(const uint16_t* a, const uint16_t* b) {
    return compare(a, b, INT64_MAX, true);
}
D1_FAITHFUL(00065da0, wide_compare_folded);

D1_GAME_ABI int32_t wide_compare_folded_through(const uint16_t* a, const uint16_t* b, int32_t last) {
    return compare(a, b, last, true);
}
D1_FAITHFUL(00065e30, wide_compare_folded_through);

}  // namespace d1::engine
