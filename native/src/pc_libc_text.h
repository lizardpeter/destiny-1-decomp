#pragma once
// The rest of libc.prx's text and calendar functions the executable calls: the scanner (_Scanf), the wide
// formatter (_WPrintf; the console's wchar_t is 16 bits), and the calendar (localtime, gmtime, asctime, ctime),
// ported from libc.prx's machine code and checked against it (tests/replay/verify_libc_text.py). The imports
// themselves are bound in pc_libc_text.cpp.
#include <cstddef>
#include <cstdint>

#include "pc_libc_printf.h"

namespace d1::pc_libc {

// _Scanf (0x19e20) over a string, as sscanf (0x148b0) runs it: the conversions stored, or -1 when the input
// ends before the first one.
int32_t scan_text(const char* text, const char* fmt, const SysvVaList* ap);

// vswprintf (0x168d0): at most n - 1 characters and a NUL (none when n is 0); the length, or -1 on an error
// and when the text does not fit (what fits is written).
int32_t format_wide_bounded(uint16_t* out, size_t n, const uint16_t* fmt, const SysvVaList* ap);

// The console's struct tm: nine 32-bit fields.
struct ConsoleTm {
    int32_t sec, min, hour, mday, mon, year, wday, yday, isdst;
};
static_assert(sizeof(ConsoleTm) == 0x24);

// The time zone as the console's kernel gives it to libc.prx (sceKernelGettimezone): minutes east of UTC, and
// the minutes daylight saving adds, both as they are now.
struct ZoneMinutes {
    int32_t standard, daylight;
};
ZoneMinutes pc_time_zone();  // the PC's own

// _Ttotm (0x1c790): seconds since 1970 broken down.
void break_down_time(ConsoleTm* out, int64_t seconds, int32_t isdst);
// localtime (0x12a20): the zone's offset of now added, whatever the time's own season.
void local_time(ConsoleTm* out, int64_t seconds, ZoneMinutes zone);
// asctime's text (0xaa90: strftime "%c\n" in the C locale) into its 26-byte buffer.
void time_text(char out[26], const ConsoleTm& tm);
// std::_Syserror_map (0x5c780): the text of a console errno value, nullptr when it has none.
const char* error_text(int32_t error);

}  // namespace d1::pc_libc
