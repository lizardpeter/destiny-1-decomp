// Byte and 16-bit text conversions. Each API has a different count convention.
// Proposed names and file (records/names.tsv).
#include "d1/image.h"

namespace d1::engine {

D1_GAME_ABI void wide_to_ascii(const uint16_t* src, uint8_t* dest, int32_t capacity, int32_t* count) {
    int32_t written = 0;
    while (written < capacity) {
        const uint16_t c = src[written];
        dest[written] = written == capacity - 1 ? 0 : c < 0x80 ? uint8_t(c) : uint8_t('?');
        ++written;
        if (!c) break;
    }
    if (count) *count = written;  // includes the terminator
}
D1_FAITHFUL(000661f0, wide_to_ascii);

D1_GAME_ABI void wide_to_utf8(const uint16_t* src, uint8_t* dest, int32_t capacity, int32_t* count) {
    int32_t written = 0;
    uint32_t consumed = 0;
    const auto emit = [&](uint8_t c) {
        if (written < capacity) dest[written++] = c;
    };
    // Surrogates are encoded individually. Truncation can retain part of a sequence (B0307).
    for (; *src; ++src, ++consumed) {
        const uint16_t c = *src;
        if (c < 0x80) {
            emit(uint8_t(c));
        } else {
            if (c < 0x800) {
                emit(uint8_t(0xc0 | (c >> 6)));
            } else {
                emit(uint8_t(0xe0 | (c >> 12)));
                emit(uint8_t(0x80 | ((c >> 6) & 0x3f)));
            }
            emit(uint8_t(0x80 | (c & 0x3f)));
        }
    }
    if (capacity > 0) dest[written < capacity ? written : written - 1] = 0;
    if (count) *count = int32_t(consumed);
}
D1_FAITHFUL(00066250, wide_to_utf8);

namespace {
// Invalid lead or continuation: drop just the lead and try the next byte.
// The original checks the byte pattern only (B0308).
int decode_unit(const uint8_t* src, uint32_t& value) {
    const auto lead = src[0];
    int width;
    if (lead < 0x80) {
        value = lead;
        return 1;
    } else if ((lead & 0xe0) == 0xc0) {
        width = 2;
        value = lead & 0x1f;
    } else if ((lead & 0xf0) == 0xe0) {
        width = 3;
        value = lead & 0xf;
    } else if ((lead & 0xf8) == 0xf0) {
        width = 4;
        value = lead & 7;
    } else {
        return 0;
    }
    for (int i = 1; i < width; ++i) {
        if ((src[i] & 0xc0) != 0x80) return 0;
        value = (value << 6) | (src[i] & 0x3f);
    }
    return width;
}
}  // namespace

D1_GAME_ABI void utf8_to_wide(const uint8_t* src, uint16_t* dest, int32_t capacity, int32_t* count) {
    int32_t written = 0;
    uint32_t consumed = 0;
    while (*src) {
        uint32_t value;
        const int width = decode_unit(src, value);
        if (width && written < capacity) dest[written++] = value <= 0xffff ? uint16_t(value) : uint16_t('?');
        const int step = width ? width : 1;
        src += step;
        consumed += step;
    }
    if (capacity > 0) dest[written < capacity ? written : written - 1] = 0;
    if (count) *count = int32_t(consumed);
}
D1_FAITHFUL(000663a0, utf8_to_wide);

D1_GAME_ABI void ascii_to_wide(const uint8_t* src, uint16_t* dest, int32_t capacity, int32_t* count) {
    int32_t i = 0;
    while (i < capacity) {
        dest[i] = i == capacity - 1 ? 0 : src[i] >= 0x80 ? 0x25a1 : src[i];
        if (!src[i]) break;
        ++i;
    }
    if (count) *count = i;
}
D1_FAITHFUL(00066650, ascii_to_wide);

}  // namespace d1::engine
