// Reconstruction calls for verify_clock_calendar.py.
#include "d1/image.h"

namespace d1::engine {
D1_GAME_ABI uint64_t clock_cached_frequency();
D1_GAME_ABI int64_t clock_cached_ticks_per_ms();
D1_GAME_ABI void clock_origin_initialize();
D1_GAME_ABI void clock_format_now(int32_t, char*, int32_t);
D1_GAME_ABI uint64_t clock_elapsed_ms_extended();
D1_GAME_ABI uint64_t clock_read_counter();
D1_GAME_ABI char* clock_format_timestamp(const int64_t*, int32_t, int32_t, char*, int32_t);
D1_GAME_ABI char* clock_format_calendar(const void*, int32_t, char*, int32_t);
D1_GAME_ABI int32_t clock_compare_timestamps(const int64_t*, const int64_t*);
D1_GAME_ABI bool clock_calendar_fields(const int64_t*, int32_t, void*);
}  // namespace d1::engine

extern "C" {
uint64_t recon_frequency() {
    return d1::engine::clock_cached_frequency();
}
int64_t recon_per_ms() {
    return d1::engine::clock_cached_ticks_per_ms();
}
void recon_init() {
    d1::engine::clock_origin_initialize();
}
void recon_now(int32_t mode, char* dest, int32_t capacity) {
    d1::engine::clock_format_now(mode, dest, capacity);
}
uint64_t recon_elapsed() {
    return d1::engine::clock_elapsed_ms_extended();
}
uint64_t recon_read() {
    return d1::engine::clock_read_counter();
}
char* recon_stamp(const int64_t* timestamp, int32_t utc, int32_t mode, char* dest, int32_t capacity) {
    return d1::engine::clock_format_timestamp(timestamp, utc, mode, dest, capacity);
}
char* recon_format(const void* fields, int32_t mode, char* dest, int32_t capacity) {
    return d1::engine::clock_format_calendar(fields, mode, dest, capacity);
}
int32_t recon_compare(const int64_t* timestamp, const int64_t* other) {
    return d1::engine::clock_compare_timestamps(timestamp, other);
}
bool recon_calendar(const int64_t* timestamp, int32_t utc, void* fields) {
    return d1::engine::clock_calendar_fields(timestamp, utc, fields);
}
}

#include <cstdarg>
#include <cstring>

namespace d1 {
// On the Linux replay host the original reads fs:[0]. Only its relative slot is changed by the
// test, so both sides address a separate test word and never touch the host's thread fields.
void* guest_thread_pointer() { return __builtin_thread_pointer(); }
}  // namespace d1

extern "C" void* probe_thread() { return d1::guest_thread_pointer(); }

// Capture the precise format pointer and its arguments. Do not depend on host date formats.
static uint64_t values[11];
extern "C" void clear_format_log() { std::memset(values, 0, sizeof(values)); }
extern "C" const uint64_t* format_log() { return values; }

extern "C" void capture_format(char* dest, int64_t capacity, const char* format, ...) {
    const auto va = uint64_t(format) - d1::kImageBase;
    ++values[0];
    values[1] = uint64_t(dest);
    values[2] = uint64_t(capacity);
    values[3] = va;
    int n = 0;
    switch (va) {
        case 0x0160fffc: n = 3; break;
        case 0x0160fa8e:
        case 0x01610009:
        case 0x0160faae: n = 6; break;
        case 0x0160fac3:
        case 0x01610025: n = 7; break;
    }
    va_list args;
    va_start(args, format);
    for (int i = 0; i < n; ++i) values[4 + i] = uint64_t(va_arg(args, int));
    if (va == 0x0160faae) values[10] = uint64_t(va_arg(args, const char*)) - d1::kImageBase;
    va_end(args);
    if (capacity > 0) dest[0] = char(n);
}
