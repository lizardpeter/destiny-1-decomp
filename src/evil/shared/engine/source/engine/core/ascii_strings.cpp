// Narrow string utilities (proposed path and names, records/names.tsv).
#include <cstring>

#include "d1/image.h"

namespace d1::engine {
namespace {
bool upper(int32_t c) { return c >= 'A' && c <= 'Z'; }
int32_t fold(int32_t c) { return upper(c) ? c + ('a' - 'A') : c; }

// A terminator precedes every nonzero byte. Nonzero bytes are sign-extended before comparison.
int32_t compare(const char* a, const char* b, uint64_t count) {
    for (; count; --count, ++a, ++b) {
        const int32_t x = fold(int8_t(*a));
        const int32_t y = fold(int8_t(*b));
        if (!x) return y ? -1 : 0;
        if (!y) return 1;
        if (x != y) return x > y ? 1 : -1;
    }
    return 0;
}

int64_t bounded_length(const char* text, int64_t limit) {
    int64_t n = 0;
    while (n < limit && text[n]) ++n;
    return n;
}

void copy_chars(char* dest, const char* src, uint64_t count) {
    using Copy = D1_GAME_ABI char*(char*, const char*, uint64_t);
    game_function<Copy>(0x012aabc0)(dest, src, count);  // strncpy
}

void terminate(char* dest, int64_t length, int64_t capacity) {
    if (length < capacity) std::memset(dest + length, 0, capacity - length);
    else dest[capacity - 1] = 0;
}

// The unlimited variants take a positive capacity and, for append, a terminated destination.
char* copy_all(char* dest, const char* src, int64_t capacity, int64_t used) {
    const int64_t length = bounded_length(src, capacity);
    copy_chars(dest + used, src, uint64_t(capacity) - 1 - uint64_t(used));
    terminate(dest, used + length, capacity);
    return dest;
}

char* copy_part(char* dest, const char* src, int64_t capacity, int64_t limit, int64_t used) {
    int64_t count = bounded_length(src, capacity);
    const int64_t available = int64_t(uint64_t(capacity) - 1 - uint64_t(used));
    if (count > available) count = available;
    if (count > limit) count = limit;
    // In particular, an empty source leaves even a non-empty destination intact (B0300).
    if (count > 0) {
        copy_chars(dest + used, src, count);
        terminate(dest, used + count, capacity);
    }
    return dest;
}
}  // namespace

D1_GAME_ABI bool ascii_is_upper(int32_t v) { return upper(v); }
D1_FAITHFUL(00064db0, ascii_is_upper);

D1_GAME_ABI bool ascii_is_digit(int32_t v) { return v >= '0' && v <= '9'; }
D1_FAITHFUL(00064dc0, ascii_is_digit);

D1_GAME_ABI bool ascii_is_space(uint8_t v) { return v == ' ' || (v >= 9 && v <= 13); }
D1_FAITHFUL(00064df0, ascii_is_space);

D1_GAME_ABI bool ascii_is_printable(int32_t v) { return v >= ' ' && v <= '~'; }
D1_FAITHFUL(00064e10, ascii_is_printable);

D1_GAME_ABI int32_t ascii_to_lower(int32_t v) { return fold(v); }
D1_FAITHFUL(00064e20, ascii_to_lower);

D1_GAME_ABI int32_t ascii_compare_folded(const char* a, const char* b) {
    return compare(a, b, UINT64_MAX);
}
D1_FAITHFUL(00064e90, ascii_compare_folded);

D1_GAME_ABI int32_t ascii_compare_folded_n(const char* a, const char* b, uint64_t count) {
    return compare(a, b, count);
}
D1_FAITHFUL(00064f00, ascii_compare_folded_n);

D1_GAME_ABI const char* ascii_find_folded(const char* text, const char* needle) {
    if (!*needle) return text;
    const auto tail = game_function<D1_GAME_ABI uint64_t(const char*)>(0x012aa810)(needle + 1);
    const auto first = fold(int8_t(*needle));
    for (; *text; ++text) {
        if (fold(int8_t(*text)) == first && !compare(text + 1, needle + 1, tail)) return text;
    }
    return nullptr;
}
D1_FAITHFUL(00064f60, ascii_find_folded);

D1_GAME_ABI char* ascii_copy(char* dest, const char* src, int64_t capacity) {
    return copy_all(dest, src, capacity, 0);
}
D1_FAITHFUL(00065030, ascii_copy);

D1_GAME_ABI int64_t ascii_length_bounded(const char* src, int64_t limit) {
    return bounded_length(src, limit);
}
D1_FAITHFUL(000650a0, ascii_length_bounded);

D1_GAME_ABI char* ascii_copy_n(char* dest, const char* src, int64_t capacity, int64_t limit) {
    return copy_part(dest, src, capacity, limit, 0);
}
D1_FAITHFUL(000650c0, ascii_copy_n);

D1_GAME_ABI char* ascii_append(char* dest, const char* src, int64_t capacity) {
    return copy_all(dest, src, capacity, bounded_length(dest, capacity));
}
D1_FAITHFUL(00065140, ascii_append);

D1_GAME_ABI char* ascii_append_n(char* dest, const char* src, int64_t capacity, int64_t limit) {
    return copy_part(dest, src, capacity, limit, bounded_length(dest, capacity));
}
D1_FAITHFUL(000651e0, ascii_append_n);

D1_GAME_ABI int64_t ascii_length_bounded_i32(const char* src, int32_t limit) {
    return bounded_length(src, limit);
}
D1_FAITHFUL(00065290, ascii_length_bounded_i32);

D1_GAME_ABI uint64_t ascii_common_prefix(const char* a, const char* b) {
    uint64_t length = 0;
    while (a[length] && a[length] == b[length]) ++length;
    return length;
}
D1_FAITHFUL(00065530, ascii_common_prefix);

}  // namespace d1::engine
