// The executable's text and calendar imports of libc.prx (pc_libc_text.h): sscanf, swprintf, vswprintf, localtime,
// gmtime, ctime, asctime, std::_Syserror_map and the float limits object _Flt.
#include "pc_libc_text.h"

#include <cstring>
#include <ctime>
#include <string>
#include <unordered_map>

#include "port.h"
#include "nid.h"
#include "os.h"
#if defined(_WIN32)
#include <windows.h>
#endif

namespace d1 {
namespace pc_libc {
namespace {

// _Daysto (0x1c730): days from the start of 1900 to the start of a year's month, less 365 a year. The table is
// cumulative days by month, for a common and a leap year (every fourth but 1900 itself).
constexpr int16_t kDays[2][12] = {{0, 31, 59, 90, 120, 151, 181, 212, 243, 273, 304, 334},
                                  {0, 31, 60, 91, 121, 152, 182, 213, 244, 274, 305, 335}};
const int16_t* month_days(int32_t year) { return kDays[(year & 3) == 0 && year != 0]; }
int32_t leap_days(int32_t year) {
    return year > 0 ? (year - 1) / 4 : year <= -4 ? int32_t(4u - uint32_t(year)) / 4 + 1 : 0;
}

// the field of a list like ":AM:PM" (its first character the separator) by index: "" past the last (0x246f0)
std::string list_field(const char* s, int32_t index) {
    const char sep = *s++;
    for (;; --index) {
        const char* const end = std::strchr(s, sep);
        const size_t n = end ? size_t(end - s) : std::strlen(s);
        if (index <= 0) return std::string(s, n);
        if (!end) return "";
        s = end + 1;
    }
}
char decimal(int32_t v, int32_t place) { return char('0' + v / place % 10); }

}  // namespace

ZoneMinutes pc_time_zone() {
#if defined(_WIN32)
    TIME_ZONE_INFORMATION zone{};
    const DWORD season = GetTimeZoneInformation(&zone);
    if (season == TIME_ZONE_ID_INVALID) {
        log("time zone: GetTimeZoneInformation failed (%lu): UTC", GetLastError());
        return {0, 0};
    }
    // (Windows' biases are minutes west)
    const int32_t standard = -int32_t(zone.Bias + zone.StandardBias);
    return {standard, season == TIME_ZONE_ID_DAYLIGHT ? -int32_t(zone.Bias + zone.DaylightBias) - standard : 0};
#else
    tzset();
    const time_t now = std::time(nullptr);
    tm here{};
    if (!localtime_r(&now, &here)) {
        log("time zone: localtime_r failed: UTC");
        return {0, 0};
    }
    const int32_t offset = int32_t(here.tm_gmtoff / 60);
    if (here.tm_isdst <= 0) return {offset, 0};
    // daylight saving: what it adds is the difference to the nearest standard time, within a year either way
    for (int month = 1; month <= 12; ++month) {
        for (const int side : {1, -1}) {
            const time_t then = now + side * month * time_t(30 * 86400);
            tm other{};
            if (localtime_r(&then, &other) && other.tm_isdst == 0) {
                const int32_t standard = int32_t(other.tm_gmtoff / 60);
                if (standard != offset) return {standard, offset - standard};
            }
        }
    }
    return {offset - 60, 60};
#endif
}

void break_down_time(ConsoleTm* out, int64_t seconds, int32_t isdst) {
    // (from the start of 1900, unsigned as libc.prx counts: a time before it wraps)
    const uint64_t s = uint64_t(seconds) + 2208988800u, day = s / 86400;
    out->isdst = isdst;
    out->wday = int32_t((day + 1) % 7);
    int32_t year = int32_t(s / (365 * 86400));
    int64_t days = int64_t(day) - 365 * int64_t(year);
    while (days < leap_days(year)) --year, days += 365;
    days -= leap_days(year);
    out->year = year;
    out->yday = int32_t(days);
    const int16_t* const months = month_days(year);
    int32_t month = 11;
    while (days < months[month]) --month;
    out->mon = month;
    out->mday = int32_t(days) - months[month] + 1;
    const uint32_t rest = uint32_t(s % 86400);
    out->hour = int32_t(rest / 3600);
    out->min = int32_t(rest / 60 % 60);
    out->sec = int32_t(rest % 60);
}

void local_time(ConsoleTm* out, int64_t seconds, ZoneMinutes zone) {
    break_down_time(out, seconds + int64_t(zone.standard + zone.daylight) * 60, zone.daylight != 0);
}

void time_text(char out[26], const ConsoleTm& tm) {
    static const char kDayNames[] =
        ":Sun:Sunday:Mon:Monday:Tue:Tuesday:Wed:Wednesday:Thu:Thursday:Fri:Friday:Sat:Saturday";
    static const char kMonthNames[] =
        ":Jan:January:Feb:February:Mar:March:Apr:April:May:May:Jun:June:Jul:July:Aug:August:Sep:September"
        ":Oct:October:Nov:November:Dec:December";
    const auto two = [](int32_t v) {  // (a negative field reads as 0, one above 99 by its last two digits)
        if (v < 0) v = 0;
        return std::string{decimal(v, 10), decimal(v, 1)};
    };
    std::string day = two(tm.mday);
    if (day[0] == '0') day[0] = ' ';
    int32_t year = int32_t(uint32_t(tm.year) + 1900);
    if (year < 0) year = 0;
    // "%a %b %e %H:%M:%S %Y\n": a piece that does not fit ends the text there, unterminated (0x1bbc0)
    const std::string pieces[] = {list_field(kDayNames, int32_t(uint32_t(tm.wday) * 2)), " ",
                                  list_field(kMonthNames, int32_t(uint32_t(tm.mon) * 2)), " ", day, " ",
                                  two(tm.hour), ":", two(tm.min), ":", two(tm.sec), " ",
                                  {decimal(year, 1000), decimal(year, 100), decimal(year, 10), decimal(year, 1)}, "\n"};
    size_t left = 26;
    for (const std::string& piece : pieces) {
        if (piece.size() > left) return;
        std::memcpy(out + (26 - left), piece.data(), piece.size());
        left -= piece.size();
    }
    if (left) out[26 - left] = 0;
}

const char* error_text(int32_t error) {
    static constexpr struct { int32_t code; const char* text; } kTexts[] = {  // (0xb81e0; the first match counts)
    {47, "address family not supported"}, {48, "address in use"}, {49, "address not available"},
    {56, "already connected"}, {7, "argument list too long"}, {33, "argument out of domain"}, {14, "bad address"},
    {9, "bad file descriptor"}, {89, "bad message"}, {32, "broken pipe"}, {53, "connection aborted"},
    {37, "connection already in progress"}, {61, "connection refused"}, {54, "connection reset"},
    {18, "cross device link"}, {39, "destination address required"}, {16, "device or resource busy"},
    {66, "directory not empty"}, {8, "executable format error"}, {17, "file exists"}, {27, "file too large"},
    {63, "filename too long"}, {78, "function not supported"}, {65, "host unreachable"}, {82, "identifier removed"},
    {86, "illegal byte sequence"}, {25, "inappropriate io control operation"}, {4, "interrupted"},
    {22, "invalid argument"}, {29, "invalid seek"}, {5, "io error"}, {21, "is a directory"}, {40, "message size"},
    {50, "network down"}, {52, "network reset"}, {51, "network unreachable"}, {55, "no buffer space"},
    {10, "no child process"}, {91, "no link"}, {77, "no lock available"}, {1040, "no message available"},
    {83, "no message"}, {42, "no protocol option"}, {28, "no space on device"}, {1050, "no stream resources"},
    {6, "no such device or address"}, {19, "no such device"}, {2, "no such file or directory"},
    {3, "no such process"}, {20, "not a directory"}, {38, "not a socket"}, {1051, "not a stream"},
    {57, "not connected"}, {12, "not enough memory"}, {45, "not supported"}, {85, "operation canceled"},
    {36, "operation in progress"}, {1, "operation not permitted"}, {45, "operation not supported"},
    {35, "operation would block"}, {1064, "owner dead"}, {13, "permission denied"}, {92, "protocol error"},
    {43, "protocol not supported"}, {30, "read only file system"}, {11, "resource deadlock would occur"},
    {35, "resource unavailable try again"}, {34, "result out of range"}, {1056, "state not recoverable"},
    {1074, "stream timeout"}, {26, "text file busy"}, {60, "timed out"}, {23, "too many files open in system"},
    {24, "too many files open"}, {31, "too many links"}, {62, "too many symbolic link levels"},
    {84, "value too large"}, {41, "wrong protocol type"},
    };
    for (const auto& e : kTexts)
        if (e.code == error) return e.text;
    return nullptr;
}

}  // namespace pc_libc

namespace {
using namespace pc_libc;

// The results' buffers are libc.prx's: one struct tm and one text a thread, shared by the functions.
thread_local ConsoleTm t_time;
thread_local char t_text[26];

ConsoleTm* gmtime_import(const int64_t* t) {
    break_down_time(&t_time, *t, 0);
    return &t_time;
}
ConsoleTm* localtime_import(const int64_t* t) {
    local_time(&t_time, *t, pc_time_zone());
    return &t_time;
}
char* asctime_import(const ConsoleTm* tm) {
    time_text(t_text, *tm);
    return t_text;
}
char* ctime_import(const int64_t* t) { return asctime_import(localtime_import(t)); }

// The variadic imports are entered with the game's own System V call: every argument register is a parameter,
// read back as a va_list of that call (as in pc_libc_imports.cpp).
struct RegisterSave {
    uint64_t gp[6];
    struct { double v; uint64_t pad; } fp[8];
};
static_assert(sizeof(RegisterSave) == 176);
// sscanf (0x148b0): (text, fmt, ...), pointers only
D1_SYSV int32_t sscanf_import(const char* text, const char* fmt, uint64_t a2, uint64_t a3, uint64_t a4, uint64_t a5) {
    RegisterSave r{{0, 0, a2, a3, a4, a5}, {}};
    const SysvVaList ap{16, 48, static_cast<uint8_t*>(__builtin_frame_address(0)) + 16, reinterpret_cast<uint8_t*>(&r)};
    return scan_text(text, fmt, &ap);
}
// swprintf (0x150e0): (out, n, fmt, ...)
D1_SYSV int32_t swprintf_import(uint16_t* out, size_t n, const uint16_t* fmt, uint64_t a3, uint64_t a4, uint64_t a5,
                                double x0, double x1, double x2, double x3, double x4, double x5, double x6, double x7) {
    RegisterSave r{{0, 0, 0, a3, a4, a5}, {{x0, 0}, {x1, 0}, {x2, 0}, {x3, 0}, {x4, 0}, {x5, 0}, {x6, 0}, {x7, 0}}};
    const SysvVaList ap{24, 48, static_cast<uint8_t*>(__builtin_frame_address(0)) + 16, reinterpret_cast<uint8_t*>(&r)};
    return format_wide_bounded(out, n, fmt, &ap);
}

// _Flt (0x80100): what std::numeric_limits<float> reads, infinity aside. The executable reads the epsilon
// (+0x20) and the largest value (+0x30).
struct FloatLimits {
    int32_t digits10 = 6, digits2 = 24, max_exponent10 = 38, max_exponent2 = 128, min_exponent10 = -37,
            min_exponent2 = -125;
    alignas(16) float epsilon = 0x1p-23f;
    alignas(16) float largest = 0x1.fffffep127f;
    alignas(16) float smallest = 0x1p-126f;
};
static_assert(sizeof(FloatLimits) == 0x50 && offsetof(FloatLimits, epsilon) == 0x20 &&
              offsetof(FloatLimits, largest) == 0x30 && offsetof(FloatLimits, smallest) == 0x40);
FloatLimits g_float_limits;
}  // namespace

// The address of a text or calendar import, nullptr when it is not one of these.
void* native_text_import(const std::string& nid, bool is_object) {
    if (is_object) return nid == nid_of("_Flt") ? &g_float_limits : nullptr;
    static const std::unordered_map<std::string, void*> entries{
        {nid_of("sscanf"), reinterpret_cast<void*>(&sscanf_import)},
        {nid_of("swprintf"), reinterpret_cast<void*>(&swprintf_import)},
        {nid_of("vswprintf"), guest_entry<&format_wide_bounded>()},
        {nid_of("localtime"), guest_entry<&localtime_import>()},
        {nid_of("gmtime"), guest_entry<&gmtime_import>()},
        {nid_of("ctime"), guest_entry<&ctime_import>()},
        {nid_of("asctime"), guest_entry<&asctime_import>()},
        {nid_of("_ZSt13_Syserror_mapi"), guest_entry<&error_text>()},
    };
    const auto it = entries.find(nid);
    return it == entries.end() ? nullptr : it->second;
}

}  // namespace d1
