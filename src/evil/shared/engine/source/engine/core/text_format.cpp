// Text formatting helpers. Names inferred from argument use in ps4-0133.
#include <bit>
#include "d1/image.h"

namespace d1::engine {
namespace {
D1_GAME_ABI int32_t wide_format_list(uint16_t* out, int32_t capacity, const uint16_t* format, void* args) {
    const int64_t last = std::bit_cast<int32_t>(uint32_t(capacity) - 1);
    using Format = D1_GAME_ABI int32_t(uint16_t*, uint64_t, const uint16_t*, void*);
    const int32_t result = game_function<Format>(0x012aabe0)(out, uint64_t(last), format, args);
    out[last] = 0;  // B0349: no check for capacity zero.
    return result;
}
D1_FAITHFUL(000660e0, wide_format_list);

D1_GAME_ABI char* format_grouped_integer(char* out, uint64_t, int64_t value) {
    if (value < 0) {
        *out++ = '-';
        // B0350: wrapping negation leaves INT64_MIN negative.
        value = std::bit_cast<int64_t>(uint64_t(0) - uint64_t(value));
    }
    int digits = 1;
    for (int64_t n = value; n >= 10; n /= 10) ++digits;
    char* const end = out + digits + (digits - 1) / 3;
    *end = 0;
    char* pos = end;
    int group = 0;
    while (pos != out) {
        if (group == 3) {
            *--pos = ',';
            group = 0;
        }
        *--pos = char('0' + value % 10);
        ++group;
        value /= 10;
    }
    return end;
}
D1_FAITHFUL(000795e0, format_grouped_integer);

D1_GAME_ABI uint8_t* wide_to_ascii_buffer(const uint16_t* src, uint8_t* dest, int32_t capacity) {
    using Convert = D1_GAME_ABI void(const uint16_t*, uint8_t*, int32_t, int32_t*);
    game_function<Convert>(0x000661f0)(src, dest, capacity, nullptr);
    return dest;
}
D1_FAITHFUL(000796f0, wide_to_ascii_buffer);
}  // namespace
}  // namespace d1::engine
