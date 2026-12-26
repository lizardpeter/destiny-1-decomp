// Reconstruction calls for verify_ascii_strings.py.
#include "d1/image.h"

namespace d1::engine {
D1_GAME_ABI bool ascii_is_upper(int32_t);
D1_GAME_ABI bool ascii_is_digit(int32_t);
D1_GAME_ABI bool ascii_is_space(uint8_t);
D1_GAME_ABI bool ascii_is_printable(int32_t);
D1_GAME_ABI int32_t ascii_to_lower(int32_t);
D1_GAME_ABI int32_t ascii_compare_folded(const char*, const char*);
D1_GAME_ABI int32_t ascii_compare_folded_n(const char*, const char*, uint64_t);
D1_GAME_ABI const char* ascii_find_folded(const char*, const char*);
D1_GAME_ABI char* ascii_copy(char*, const char*, int64_t);
D1_GAME_ABI int64_t ascii_length_bounded(const char*, int64_t);
D1_GAME_ABI char* ascii_copy_n(char*, const char*, int64_t, int64_t);
D1_GAME_ABI char* ascii_append(char*, const char*, int64_t);
D1_GAME_ABI char* ascii_append_n(char*, const char*, int64_t, int64_t);
D1_GAME_ABI int64_t ascii_length_bounded_i32(const char*, int32_t);
D1_GAME_ABI uint64_t ascii_common_prefix(const char*, const char*);
}  // namespace d1::engine

extern "C" {
bool recon_upper(int32_t v) {
    return d1::engine::ascii_is_upper(v);
}
bool recon_digit(int32_t v) {
    return d1::engine::ascii_is_digit(v);
}
bool recon_space(uint8_t v) {
    return d1::engine::ascii_is_space(v);
}
bool recon_print(int32_t v) {
    return d1::engine::ascii_is_printable(v);
}
int32_t recon_lower(int32_t v) {
    return d1::engine::ascii_to_lower(v);
}
int32_t recon_compare(const char* a, const char* b) {
    return d1::engine::ascii_compare_folded(a, b);
}
int32_t recon_compare_n(const char* a, const char* b, uint64_t count) {
    return d1::engine::ascii_compare_folded_n(a, b, count);
}
const char* recon_find(const char* a, const char* b) {
    return d1::engine::ascii_find_folded(a, b);
}
char* recon_copy(char* dest, const char* src, int64_t capacity) {
    return d1::engine::ascii_copy(dest, src, capacity);
}
int64_t recon_length(const char* src, int64_t limit) {
    return d1::engine::ascii_length_bounded(src, limit);
}
char* recon_copy_n(char* dest, const char* src, int64_t capacity, int64_t limit) {
    return d1::engine::ascii_copy_n(dest, src, capacity, limit);
}
char* recon_append(char* dest, const char* src, int64_t capacity) {
    return d1::engine::ascii_append(dest, src, capacity);
}
char* recon_append_n(char* dest, const char* src, int64_t capacity, int64_t limit) {
    return d1::engine::ascii_append_n(dest, src, capacity, limit);
}
int64_t recon_length32(const char* src, int32_t limit) {
    return d1::engine::ascii_length_bounded_i32(src, limit);
}
uint64_t recon_prefix(const char* a, const char* b) {
    return d1::engine::ascii_common_prefix(a, b);
}
}
