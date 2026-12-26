// Calendar conversion, formatting and elapsed time. Proposed file and names (records/names.tsv).
#include <cstddef>
#include <cstring>

#include "engine/platform/clock.h"

namespace d1::engine {
namespace {
constexpr uint64_t kOriginReady = 0x01a23864, kOriginMs = 0x01a23868, kElapsedOffset = 0x01a1f170;
struct Calendar {
    int16_t year, month, day, hour, minute, second, millisecond;
};
static_assert(sizeof(Calendar) == 14 && offsetof(Calendar, hour) == 6 && offsetof(Calendar, millisecond) == 12);

// The prefix of the console C library's tm used by 00089c60.
struct TimeFields {
    int32_t second, minute, hour, day, month, year;
};
static_assert(offsetof(TimeFields, day) == 12 && offsetof(TimeFields, year) == 20);

const char* literal(uint64_t va) { return &image_global<char>(va); }
uint32_t now_ms() { return uint32_t(game_function<D1_GAME_ABI uint64_t()>(0x000697a0)()); }

using Format = D1_GAME_ABI void(char*, int64_t, const char*, ...);
Format* format() { return game_function<Format>(0x000652e0); }

bool fields(const int64_t* stamp, int32_t utc, Calendar* out) {
    return game_function<D1_GAME_ABI bool(const int64_t*, int32_t, void*)>(0x00089c60)(stamp, utc, out);
}
void copy_fallback(char* out, int32_t size, uint64_t va) {
    game_function<D1_GAME_ABI char*(char*, const char*, int64_t)>(0x00065030)(out, literal(va), size);
}
}  // namespace

D1_GAME_ABI uint64_t clock_cached_frequency() {
    return image_global<uint64_t>(kTscFrequency);
}
D1_FAITHFUL(00068e90, clock_cached_frequency);

D1_GAME_ABI int64_t clock_cached_ticks_per_ms() {
    return image_global<int64_t>(kTscFrequency) / 1000;
}
D1_FAITHFUL(00068ea0, clock_cached_ticks_per_ms);

D1_GAME_ABI void clock_origin_initialize() {
    auto& ready = image_global<uint8_t>(kOriginReady);
    if (ready) return;
    image_global<uint32_t>(kOriginMs) = now_ms();
    ready = 1;
}
D1_FAITHFUL(00069310, clock_origin_initialize);

D1_GAME_ABI void clock_format_now(int32_t mode, char* dest, int32_t capacity) {
    int64_t us;
    game_function<D1_GAME_ABI void(int64_t*)>(0x00089bf0)(&us);
    Calendar t;
    if (!fields(&us, 0, &t)) {
        copy_fallback(dest, capacity, 0x012ad038);
    } else if (mode == 2) {
        const bool pm = t.hour >= 12;
        const int hour = pm ? t.hour - 12 : t.hour;
        format()(dest, capacity, literal(0x0160faae), t.month, t.day, t.year,
                 hour ? hour : 12, t.minute, t.second, literal(pm ? 0x0160faab : 0x0160faa8));
    } else if (mode == 1) {
        format()(dest, capacity, literal(0x0160fa8e), t.month, t.day, t.year % 100, t.hour, t.minute, t.second);
    } else {
        format()(dest, capacity, literal(0x0160fac3), t.month, t.day, t.year % 100,
                 t.hour, t.minute, t.second, t.millisecond);
    }
}
D1_FAITHFUL(00069340, clock_format_now);

D1_GAME_ABI uint64_t clock_elapsed_ms_extended() {
    const uint32_t elapsed = now_ms() - image_global<uint32_t>(kOriginMs);
    const auto base = reinterpret_cast<uintptr_t>(guest_thread_pointer());
    const auto address = base + image_global<uint64_t>(kElapsedOffset);
    auto& previous = *reinterpret_cast<uint64_t*>(address);
    const uint64_t wraps = (previous >> 32) + (elapsed < uint32_t(previous));
    previous = (wraps << 32) | elapsed;
    return previous;
}
D1_FAITHFUL(000694d0, clock_elapsed_ms_extended);

// 00069780 is a separate entry thunk used by input_update.
D1_GAME_ABI uint64_t clock_read_counter() {
    return game_function<D1_GAME_ABI uint64_t()>(0x00068e80)();
}
D1_FAITHFUL(00069780, clock_read_counter);

D1_GAME_ABI char* clock_format_timestamp(const int64_t* timestamp, int32_t utc, int32_t mode,
                                         char* dest, int32_t capacity) {
    Calendar t;
    if (fields(timestamp, utc, &t)) {
        using Print = D1_GAME_ABI char*(const void*, int32_t, char*, int32_t);
        game_function<Print>(0x00089970)(&t, mode, dest, capacity);
    } else {
        copy_fallback(dest, capacity, 0x0160fff1);
    }
    return dest;
}
D1_FAITHFUL(000898f0, clock_format_timestamp);

D1_GAME_ABI char* clock_format_calendar(const void* fields_in, int32_t mode, char* dest, int32_t capacity) {
    const auto& t = *static_cast<const Calendar*>(fields_in);
    if (mode == 0) {
        format()(dest, capacity, literal(0x0160fffc), t.month, t.day, t.year);
    } else if (mode == 1) {
        format()(dest, capacity, literal(0x01610009), t.month, t.day, t.year, t.hour, t.minute, t.second);
    } else {
        format()(dest, capacity, literal(0x01610025), t.month, t.day, t.year,
                 t.hour, t.minute, t.second, t.millisecond);
    }
    return dest;
}
D1_FAITHFUL(00089970, clock_format_calendar);

D1_GAME_ABI int32_t clock_compare_timestamps(const int64_t* timestamp, const int64_t* other) {
    return *timestamp == *other ? 0 : *timestamp < *other ? -1 : 1;
}
D1_FAITHFUL(00089bb0, clock_compare_timestamps);

D1_GAME_ABI bool clock_calendar_fields(const int64_t* timestamp, int32_t utc, void* fields_out) {
    const int64_t us = *timestamp;
    const int64_t seconds = us / 1000000;
    using Convert = D1_GAME_ABI const TimeFields*(const int64_t*);
    const auto* tm = game_function<Convert>(utc ? 0x012aab80 : 0x012aade0)(&seconds);
    if (!tm) return false;
    // The original truncates toward zero, leaving negative milliseconds before the epoch (B0314).
    auto& out = *static_cast<Calendar*>(fields_out);
    out.year = int16_t(uint32_t(tm->year) + 1900u);
    out.month = int16_t(uint32_t(tm->month) + 1u);
    out.day = int16_t(tm->day);
    out.hour = int16_t(tm->hour);
    out.minute = int16_t(tm->minute);
    out.second = int16_t(tm->second);
    out.millisecond = int16_t((us % 1000000) / 1000);
    return true;
}
D1_FAITHFUL(00089c60, clock_calendar_fields);

}  // namespace d1::engine
