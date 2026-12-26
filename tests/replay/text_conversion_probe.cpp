// Reconstruction calls for verify_text_conversion.py.
#include "d1/image.h"

namespace d1::engine {
D1_GAME_ABI void wide_to_ascii(const uint16_t*, uint8_t*, int32_t, int32_t*);
D1_GAME_ABI void wide_to_utf8(const uint16_t*, uint8_t*, int32_t, int32_t*);
D1_GAME_ABI void utf8_to_wide(const uint8_t*, uint16_t*, int32_t, int32_t*);
D1_GAME_ABI void ascii_to_wide(const uint8_t*, uint16_t*, int32_t, int32_t*);
}  // namespace d1::engine

extern "C" {
void recon_narrow(const uint16_t* src, uint8_t* dest, int32_t capacity, int32_t* count) {
    d1::engine::wide_to_ascii(src, dest, capacity, count);
}
void recon_encode(const uint16_t* src, uint8_t* dest, int32_t capacity, int32_t* count) {
    d1::engine::wide_to_utf8(src, dest, capacity, count);
}
void recon_decode(const uint8_t* src, uint16_t* dest, int32_t capacity, int32_t* count) {
    d1::engine::utf8_to_wide(src, dest, capacity, count);
}
void recon_widen(const uint8_t* src, uint16_t* dest, int32_t capacity, int32_t* count) {
    d1::engine::ascii_to_wide(src, dest, capacity, count);
}
}
