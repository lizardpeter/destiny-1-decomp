// MSB-first bitstream. Proposed names and layout from 00072200..00073430.
#include <bit>
#include <cstddef>
#include <cstring>
#include "d1/image.h"

namespace d1::engine {
namespace {
struct BitCursor {
    uint32_t transferred;   // bits fetched from / flushed to the buffer
    uint32_t position;      // bits requested by the caller
    uint64_t window;
    uint32_t used;
    uint8_t unknown_14[4];
    uint8_t* next;
};
struct Bitstream {
    uint8_t* data;
    uint8_t* end;
    uint32_t bytes;
    int32_t alignment;
    uint32_t mode;
    uint8_t error;
    uint8_t unknown_1d[3];
    BitCursor cursor;
    uint32_t depth;
    uint8_t unknown_44[4];
    BitCursor saved[4];
    uint32_t counters[2];
    uint8_t unknown_d0;
};
static_assert(offsetof(BitCursor, position) == 4 && offsetof(BitCursor, window) == 8);
static_assert(offsetof(BitCursor, used) == 0x10 && offsetof(BitCursor, next) == 0x18);
static_assert(sizeof(BitCursor) == 0x20);
static_assert(offsetof(Bitstream, end) == 8 && offsetof(Bitstream, bytes) == 0x10);
static_assert(offsetof(Bitstream, alignment) == 0x14 && offsetof(Bitstream, mode) == 0x18);
static_assert(offsetof(Bitstream, error) == 0x1c && offsetof(Bitstream, cursor) == 0x20);
static_assert(offsetof(Bitstream, depth) == 0x40 && offsetof(Bitstream, saved) == 0x48);
static_assert(offsetof(Bitstream, counters) == 0xc8 && offsetof(Bitstream, unknown_d0) == 0xd0);

int32_t signed_bits(uint32_t x) { return std::bit_cast<int32_t>(x); }

uint64_t fetch(Bitstream& s) {
    auto& c = s.cursor;
    uint64_t word = 0;
    if (uintptr_t(c.next) + 8 <= uintptr_t(s.end)) {
        std::memcpy(&word, c.next, sizeof(word));
        c.next += 8;
        c.transferred += 64;
        return __builtin_bswap64(word);
    }
    // The unfilled low bytes of the final word read as zero.
    unsigned shift = 64;
    while (uintptr_t(c.next) < uintptr_t(s.end)) {
        shift -= 8;
        word |= uint64_t(*c.next++) << shift;
    }
    c.transferred += 64 - shift;
    return word;
}

void store(Bitstream& s, uint64_t word) {
    auto& next = s.cursor.next;
    if (uintptr_t(next) + 8 <= uintptr_t(s.end)) {
        word = __builtin_bswap64(word);
        std::memcpy(next, &word, sizeof(word));
        next += 8;
        return;
    }
    while (uintptr_t(next) < uintptr_t(s.end)) {
        *next++ = uint8_t(word >> 56);
        word <<= 8;
    }
}

void begin(Bitstream& s, uint32_t mode) {
    s.mode = mode;
    s.cursor.transferred = s.cursor.position = 0;
    s.depth = 0;
    s.error = 0;
    s.cursor.next = s.data;
    s.cursor.window = 0;
    s.cursor.used = 0;
    if (mode == 1) s.counters[0] = s.counters[1] = 0;
    if (mode == 3 || mode == 4) s.cursor.window = fetch(s);
}

uint64_t read(Bitstream& s, uint32_t width, bool narrow) {
    auto& c = s.cursor;
    const auto old = c.window;
    const uint32_t left = 64 - c.used;
    c.position += width;
    // B0304: the shift count on x86 is masked to six bits, even for a zero-bit read.
    const uint64_t result = old >> ((64 - width) & 63);
    if (signed_bits(left) >= signed_bits(width)) {
        c.window = (narrow || width <= 63) ? old << (width & 63) : 0;
        c.used += width;
        return result;
    }
    const uint64_t refill = fetch(s);
    c.used = width - left;
    c.window = c.used <= 63 ? refill << c.used : 0;
    return result | (refill >> ((64 - c.used) & 63));
}

void spill(Bitstream& s, uint64_t value, uint32_t width) {
    auto& c = s.cursor;
    const uint32_t room = 64 - c.used;
    uint64_t output = c.window;
    c.position += width;
    c.used = width - room;
    c.window = value;
    if (c.used <= 63) output = (output << (room & 63)) | (value >> c.used);
    store(s, output);
    c.transferred += 64;
}
}  // namespace

D1_GAME_ABI bool bitstream_would_overflow(const Bitstream* s, uint32_t width) {
    return signed_bits(s->cursor.position + width) > signed_bits(s->bytes << 3);
}
D1_FAITHFUL(00072200, bitstream_would_overflow);

D1_GAME_ABI bool bitstream_failed(const Bitstream* s) {
    return s->error || signed_bits(s->cursor.position) > signed_bits(s->bytes << 3);
}
D1_FAITHFUL(00072210, bitstream_failed);

D1_GAME_ABI uint8_t* bitstream_data(const Bitstream* s, uint32_t* bytes) {
    *bytes = s->bytes;
    return s->data;
}
D1_FAITHFUL(00072230, bitstream_data);

D1_GAME_ABI void bitstream_init(Bitstream* s, uint8_t* data, int32_t length) {
    s->data = data;
    s->end = reinterpret_cast<uint8_t*>(uintptr_t(data) + intptr_t(length));
    s->bytes = uint32_t(length);
    s->unknown_d0 = 1;
    begin(*s, 0);
}
D1_FAITHFUL(00072240, bitstream_init);

D1_GAME_ABI void bitstream_begin(Bitstream* s, uint32_t mode) { begin(*s, mode); }
D1_FAITHFUL(00072290, bitstream_begin);

D1_GAME_ABI void bitstream_pop(Bitstream* s, bool restore) {
    --s->depth;
    if (restore) s->cursor = s->saved[s->depth];
}
D1_FAITHFUL(00072350, bitstream_pop);

D1_GAME_ABI void bitstream_begin_write(Bitstream* s, int32_t alignment) {
    s->alignment = alignment;
    begin(*s, 1);
}
D1_FAITHFUL(000723b0, bitstream_begin_write);

D1_GAME_ABI void bitstream_begin_read(Bitstream* s) { begin(*s, 3); }
D1_FAITHFUL(00072400, bitstream_begin_read);

D1_GAME_ABI bool bitstream_begin_mode4(Bitstream* s) {
    begin(*s, 4);
    return true;
}
D1_FAITHFUL(000724b0, bitstream_begin_mode4);

D1_GAME_ABI uint32_t bitstream_finish_write(Bitstream* s, uint32_t* padding) {
    auto& c = s->cursor;
    if (c.used) {
        if (c.used != 64) c.window <<= (64 - c.used) & 63;
        store(*s, c.window);
        c.transferred += c.used;
        c.window = 0;
        c.used = 0;
    }
    // The end pointer uses the unaligned byte count. Only bytes is rounded up.
    const auto bytes = signed_bits(c.transferred + 7) / 8;
    s->bytes = uint32_t(bytes);
    s->end = reinterpret_cast<uint8_t*>(uintptr_t(s->data) + intptr_t(bytes));
    const auto remainder = bytes % s->alignment;
    if (remainder) s->bytes += uint32_t(s->alignment) - uint32_t(remainder);
    s->mode = 2;
    if (padding) *padding = (s->bytes << 3) - c.transferred;
    return uint32_t(bytes / s->alignment);
}
D1_FAITHFUL(00072560, bitstream_finish_write);

D1_GAME_ABI void bitstream_end_read(Bitstream* s) { s->mode = 5; }
D1_FAITHFUL(00072650, bitstream_end_read);

D1_GAME_ABI void bitstream_discard_window(Bitstream* s) {
    s->cursor.transferred = s->bytes << 3;
    s->cursor.window = 0;
    s->cursor.used = 0;
}
D1_FAITHFUL(00072680, bitstream_discard_window);

D1_GAME_ABI uint64_t bitstream_read_narrow(Bitstream* s, uint32_t width) { return read(*s, width, true); }
D1_FAITHFUL(00072c70, bitstream_read_narrow);

D1_GAME_ABI void bitstream_write(Bitstream* s, uint64_t value, uint32_t width) {
    auto& c = s->cursor;
    if (signed_bits(64 - c.used) < signed_bits(width)) {
        spill(*s, value, width);
        return;
    }
    c.position += width;
    c.window = (width < 64 ? c.window << width : 0) | value;
    c.used += width;
}
D1_FAITHFUL(00073000, bitstream_write);

D1_GAME_ABI uint64_t bitstream_read(Bitstream* s, uint32_t width) { return read(*s, width, false); }
D1_FAITHFUL(00073170, bitstream_read);

D1_GAME_ABI uint32_t bitstream_position(const Bitstream* s) { return s->cursor.position; }
D1_FAITHFUL(000732a0, bitstream_position);

D1_GAME_ABI void bitstream_spill(Bitstream* s, uint64_t value, uint32_t width) { spill(*s, value, width); }
D1_FAITHFUL(000733a0, bitstream_spill);

D1_GAME_ABI bool bitstream_read_bit(Bitstream* s) { return read(*s, 1, false) != 0; }
D1_FAITHFUL(00073430, bitstream_read_bit);

// Block operations. Full words are transferred in big-endian order. At a partial
// byte boundary only the high bits participate and the rest of a read is zeroed.
D1_GAME_ABI void bitstream_write_buffer(Bitstream* s, const uint8_t* src, uint32_t bits) {
    auto& c = s->cursor;
    while (bits >= 64) {
        uint64_t value;
        std::memcpy(&value, src, sizeof(value));
        value = __builtin_bswap64(value);
        if (c.used) {
            spill(*s, value, 64);
        } else {
            c.position += 64;
            c.used = 64;
            c.window = value;
        }
        src += 8;
        bits -= 64;
    }
    if (bits == 0) return;
    uint64_t tail = 0;
    for (uint32_t i = 0; i < bits / 8; ++i) tail = (tail << 8) | *src++;
    if (const unsigned n = bits & 7) tail = (tail << n) | (*src >> (8 - n));
    if (64 - c.used < bits) {
        spill(*s, tail, bits);
    } else {
        c.position += bits;
        c.used += bits;
        c.window = (c.window << bits) | tail;
    }
}
D1_FAITHFUL(00072e30, bitstream_write_buffer);

D1_GAME_ABI void bitstream_read_buffer(Bitstream* s, uint8_t* dest, uint32_t bits) {
    using Read = D1_GAME_ABI uint64_t(Bitstream*, uint32_t);
    while (bits >= 64) {
        const auto value = __builtin_bswap64(game_function<Read>(0x00073170)(s, 64));
        std::memcpy(dest, &value, sizeof(value));
        dest += 8;
        bits -= 64;
    }
    if (bits == 0) return;
    auto tail = game_function<Read>(0x00073170)(s, bits) << (64 - bits);
    for (unsigned i = 0; i < (bits + 7) / 8; ++i) {
        *dest++ = uint8_t(tail >> 56);
        tail <<= 8;
    }
}
D1_FAITHFUL(000730b0, bitstream_read_buffer);

D1_GAME_ABI void bitstream_append(Bitstream* s, const Bitstream* src) {
    using Write = D1_GAME_ABI void(Bitstream*, const uint8_t*, uint32_t);
    game_function<Write>(0x00072e30)(s, src->data, src->cursor.transferred);
    s->counters[0] += src->counters[0];
    s->counters[1] += src->counters[1];
}
D1_FAITHFUL(00073260, bitstream_append);

D1_GAME_ABI void bitstream_skip(Bitstream* s, int32_t bits) {
    using Read = D1_GAME_ABI uint64_t(Bitstream*, uint32_t);
    // The scratch bytes never leave the stack. Keep the call boundaries, since
    // they determine the window's exact state after an exhausted read.
    while (bits > 0) {
        const auto n = bits > 32 ? 32 : bits;
        game_function<Read>(0x00073170)(s, uint32_t(n));
        bits -= n;
    }
}
D1_FAITHFUL(000732b0, bitstream_skip);
}  // namespace d1::engine
