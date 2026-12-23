// The text and calendar imports (src/pc_libc_text.cpp and what it uses), entered through the System V calls the
// game makes: results libc.prx gives (tests/replay/verify_libc_text.py compares them with its code), and the PC's
// time zone as the source of localtime.
#include <cerrno>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <string>
#include <thread>

#include "nid.h"
#include "os.h"
#include "pc_libc_text.h"

namespace d1 {
void* native_text_import(const std::string& nid, bool is_object);
void log(const char* fmt, ...) {
    va_list a;
    va_start(a, fmt);
    std::vfprintf(stderr, fmt, a);
    va_end(a);
}
}  // namespace d1

#define CHECK(c) do { if (!(c)) { std::fprintf(stderr, "failed: %s (line %d)\n", #c, __LINE__); return 1; } } while (0)

using d1::pc_libc::ConsoleTm;
using Sscanf = D1_SYSV int32_t (*)(const char*, const char*, void*, void*, void*, void*, void*, void*);
using Swprintf = D1_SYSV int32_t (*)(uint16_t*, size_t, const uint16_t*, uint64_t, uint64_t, uint64_t, double, double,
                                     double, double, double, double, double, double, uint64_t, double);
using Vswprintf = D1_SYSV int32_t (*)(uint16_t*, size_t, const uint16_t*, const d1::pc_libc::SysvVaList*);
using BreakDown = D1_SYSV ConsoleTm* (*)(const int64_t*);
using TimeText = D1_SYSV char* (*)(const int64_t*);
using TmText = D1_SYSV char* (*)(const ConsoleTm*);
using ErrorText = D1_SYSV const char* (*)(int32_t);

template <class F> F import(const char* name) { return reinterpret_cast<F>(d1::native_text_import(d1::nid_of(name), false)); }
const uint16_t* wide(const char16_t* s) { return reinterpret_cast<const uint16_t*>(s); }
bool same(const uint16_t* a, const char16_t* b) { return std::u16string(reinterpret_cast<const char16_t*>(a)) == b; }

int main() {
    const auto scan = import<Sscanf>("sscanf");
    const auto print = import<Swprintf>("swprintf");
    const auto print_list = import<Vswprintf>("vswprintf");
    const auto gm = import<BreakDown>("gmtime"), local = import<BreakDown>("localtime");
    const auto time_text = import<TimeText>("ctime");
    const auto tm_text = import<TmText>("asctime");
    const auto error_text = import<ErrorText>("_ZSt13_Syserror_mapi");
    CHECK(scan && print && print_list && gm && local && time_text && tm_text && error_text);
    CHECK(!import<void*>("strlen") && !import<void*>("_Flt") && !d1::native_text_import(d1::nid_of("sscanf"), true));

    // sscanf: the executable's own format (002e474f), then the engine's reach
    uint16_t port = 0x5a5a;
    CHECK(scan("3074", "%hu", &port, nullptr, nullptr, nullptr, nullptr, nullptr) == 1 && port == 3074);
    CHECK(scan("70000", "%hu", &port, nullptr, nullptr, nullptr, nullptr, nullptr) == 1 && port == uint16_t(70000));
    CHECK(scan("", "%hu", &port, nullptr, nullptr, nullptr, nullptr, nullptr) == -1);
    CHECK(scan("x", "%hu", &port, nullptr, nullptr, nullptr, nullptr, nullptr) == 0);
    int32_t i = 0, count = 0;
    float f = 0;
    double d = 0;
    char word[16], set[16];
    CHECK(scan(" -0x1F 2.5 1e-3,hello-world!", "%i %f%lf,%5s-%[a-z]%n", &i, &f, &d, word, set, &count) == 5);
    CHECK(i == -31 && f == 2.5f && d == 1e-3 && !std::strcmp(word, "hello") && !std::strcmp(set, "world") && count == 27);

    // swprintf and vswprintf: 16-bit text, arguments in registers and on the stack, text that does not fit
    uint16_t out[64];
    CHECK(print(out, 64, wide(u"%d/%s/%ls %.2f %05x %g"), uint64_t(-7), reinterpret_cast<uint64_t>("caf\xc3\xa9"),
                reinterpret_cast<uint64_t>(u"\u20ac"), 1.255, 1e10, 0, 0, 0, 0, 0, 0, 0xab, 0) == 26);
    CHECK(same(out, u"-7/caf\u00e9/\u20ac 1.25 000ab 1e+10"));
    CHECK(print(out, 4, wide(u"%d"), 123456, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0) == -1 && same(out, u"123"));
    uint64_t gp[6] = {0, 0, 0, 42, 0, 0};
    const d1::pc_libc::SysvVaList ap{24, 48, nullptr, reinterpret_cast<uint8_t*>(gp)};
    CHECK(print_list(out, 64, wide(u"[%4llu]"), &ap) == 6 && same(out, u"[  42]"));

    // the calendar: the last second of a leap day, the console's constant offset of now, one buffer a thread
    int64_t t = 951868799;
    const ConsoleTm* g = gm(&t);
    CHECK(g->sec == 59 && g->min == 59 && g->hour == 23 && g->mday == 29 && g->mon == 1 && g->year == 100 &&
          g->wday == 2 && g->yday == 59 && g->isdst == 0);
    CHECK(!std::strcmp(tm_text(g), "Tue Feb 29 23:59:59 2000\n"));
    CHECK(local(&t) == g);
    const ConsoleTm* other = nullptr;
    std::thread([&] { other = gm(&t); }).join();
    CHECK(other != g);
    ConsoleTm tm;
    local_time(&tm, 0, {-300, 60});
    CHECK(tm.hour == 20 && tm.mday == 31 && tm.mon == 11 && tm.year == 69 && tm.isdst == 1);
    local_time(&tm, 0, {330, 0});
    CHECK(tm.hour == 5 && tm.min == 30 && tm.isdst == 0);

    // the zone is the PC's: at this moment localtime is the PC's own clock
    time_t now = std::time(nullptr);
    const struct tm here = *std::localtime(&now);
    t = now;
    g = local(&t);
    CHECK(g->hour == here.tm_hour && g->min == here.tm_min && g->mday == here.tm_mday && g->mon == here.tm_mon &&
          g->year == here.tm_year && g->isdst == (here.tm_isdst > 0));
    CHECK(std::strlen(time_text(&t)) == 25 && time_text(&t)[24] == '\n');
#if !defined(_WIN32)
    struct { const char* name; int32_t total; int32_t daylight; } zones[] = {
        {"UTC0", 0, 0}, {"IST-5:30", 330, 0}, {"XXX5YYY4,0/0,J365/25", -240, 60}, {"XXX-10YYY-10:30,0/0,J365/25", 630, 30}};
    for (const auto& zone : zones) {
        setenv("TZ", zone.name, 1);
        const d1::pc_libc::ZoneMinutes z = d1::pc_libc::pc_time_zone();
        CHECK(z.standard + z.daylight == zone.total && (z.daylight != 0) == (zone.daylight != 0));
    }
#endif

    CHECK(!std::strcmp(error_text(2), "no such file or directory") && !std::strcmp(error_text(35), "operation would block"));
    CHECK(!error_text(0) && !error_text(-1) && !error_text(1000));
    const auto* limits = static_cast<const uint8_t*>(d1::native_text_import(d1::nid_of("_Flt"), true));
    float epsilon, largest;
    std::memcpy(&epsilon, limits + 0x20, 4), std::memcpy(&largest, limits + 0x30, 4);
    CHECK(epsilon == 1.1920929e-7f && largest == 3.4028235e38f);
    std::puts("pc_libc_text: ok");
    return 0;
}
