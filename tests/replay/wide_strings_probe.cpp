// Reconstruction calls for verify_wide_strings.py.
#include "d1/image.h"

namespace d1::engine {
D1_GAME_ABI int32_t wide_compare(const uint16_t*, const uint16_t*);
D1_GAME_ABI uint64_t wide_length(const uint16_t*);
D1_GAME_ABI uint64_t wide_length_bounded(const uint16_t*, uint64_t);
D1_GAME_ABI uint64_t wide_length_bounded_i32(const uint16_t*, int32_t);
D1_GAME_ABI uint16_t* wide_append(uint16_t*, const uint16_t*, int32_t);
D1_GAME_ABI int32_t wide_compare_through(const uint16_t*, const uint16_t*, int32_t);
D1_GAME_ABI uint16_t* wide_copy_units(uint16_t*, const uint16_t*, int32_t);
D1_GAME_ABI uint16_t* wide_copy(uint16_t*, const uint16_t*, int32_t);
D1_GAME_ABI const uint16_t* wide_find(const uint16_t*, const uint16_t*);
D1_GAME_ABI uint16_t* wide_lower_through(uint16_t*, int32_t);
D1_GAME_ABI uint16_t wide_lower(uint16_t);
D1_GAME_ABI uint16_t* wide_upper_through(uint16_t*, int32_t);
D1_GAME_ABI uint16_t wide_upper(uint16_t);
D1_GAME_ABI int32_t wide_compare_folded(const uint16_t*, const uint16_t*);
D1_GAME_ABI int32_t wide_compare_folded_through(const uint16_t*, const uint16_t*, int32_t);
}  // namespace d1::engine

extern "C" {
int32_t recon_compare(const uint16_t* a, const uint16_t* b) {
    return d1::engine::wide_compare(a, b);
}
uint64_t recon_length(const uint16_t* src) {
    return d1::engine::wide_length(src);
}
uint64_t recon_bounded(const uint16_t* src, uint64_t limit) {
    return d1::engine::wide_length_bounded(src, limit);
}
uint64_t recon_bounded32(const uint16_t* src, int32_t limit) {
    return d1::engine::wide_length_bounded_i32(src, limit);
}
uint16_t* recon_append(uint16_t* dest, const uint16_t* src, int32_t capacity) {
    return d1::engine::wide_append(dest, src, capacity);
}
int32_t recon_through(const uint16_t* a, const uint16_t* b, int32_t last) {
    return d1::engine::wide_compare_through(a, b, last);
}
uint16_t* recon_copy_units(uint16_t* dest, const uint16_t* src, int32_t count) {
    return d1::engine::wide_copy_units(dest, src, count);
}
uint16_t* recon_copy(uint16_t* dest, const uint16_t* src, int32_t capacity) {
    return d1::engine::wide_copy(dest, src, capacity);
}
const uint16_t* recon_find(const uint16_t* a, const uint16_t* b) {
    return d1::engine::wide_find(a, b);
}
uint16_t* recon_lower_text(uint16_t* dest, int32_t last) {
    return d1::engine::wide_lower_through(dest, last);
}
uint16_t recon_lower(uint16_t unit) {
    return d1::engine::wide_lower(unit);
}
uint16_t* recon_upper_text(uint16_t* dest, int32_t last) {
    return d1::engine::wide_upper_through(dest, last);
}
uint16_t recon_upper(uint16_t unit) {
    return d1::engine::wide_upper(unit);
}
int32_t recon_folded(const uint16_t* a, const uint16_t* b) {
    return d1::engine::wide_compare_folded(a, b);
}
int32_t recon_folded_through(const uint16_t* a, const uint16_t* b, int32_t last) {
    return d1::engine::wide_compare_folded_through(a, b, last);
}
}
