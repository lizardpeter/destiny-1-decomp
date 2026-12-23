// The probe for verify_crash_report.py: engine/platform/crash_report.cpp and the enhanced overrides (P0120). Every callee is
// a stand-in that logs what it is given; the report's header and the name kept of it are compared after each run.
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>

#include "engine/platform/crash_report.h"
#include "os.h"
#include "pc_network.h"
#include "pc_socket.h"

using namespace d1;
using namespace d1::engine::platform;
#define ABI D1_GAME_ABI

namespace {
uint64_t g_seed;
uint64_t next() { return g_seed = g_seed * 6364136223846793005ull + 1442695040888963407ull, g_seed >> 11; }
std::string g_log, g_first;
void vput(const char* f, __builtin_va_list a) {
    char b[1024];
    std::vsnprintf(b, sizeof b, f, a);
    g_log += b, g_log += '\n';
}
void put(const char* f, ...) {
    va_list a;
    va_start(a, f), vput(f, a), va_end(a);
}
using ull = unsigned long long;
ReportHeader g_header;
Crash g_crash;
bool g_online, g_clock_fails;
uint32_t g_ip;
int64_t g_now;
char g_time[0x40];
int32_t g_parts[9];

#define FORMAT(to, room, f) \
    va_list a; \
    va_start(a, f), std::vsnprintf(to, room, f, a), va_end(a)
ABI int32_t s_print(char* to, uint64_t room, const char* f, ...) {
    put("print into %llx", ull(room));
    FORMAT(to, room, f);
    return put("  '%s'", to), 0;
}
template <int Room>
ABI int32_t s_print_in(char* to, const char* f, ...) {
    FORMAT(to, Room, f);
    return put("print %x '%s'", Room, to), 0;
}
ABI void s_say_log(int32_t channel, const char* f, ...) {
    char b[0x200];
    FORMAT(b, sizeof b, f);
    put("log %d '%s'", channel, b);
}
ABI void s_print_file(void* file, const char* f, ...) {
    char b[0x200];
    FORMAT(b, sizeof b, f);
    put("file %02x '%s'", *static_cast<uint8_t*>(file), b);
}
ABI void s_copy(char* to, const char* from, uint32_t room) {
    if (room == 0) return;
    if (to == &image_global<char>(kReportName)) put("name in %x", room);
    std::memset(to, 0, 1), std::strncat(to, from, room - 1);
}
ABI void s_append(char* to, const char* from, uint32_t room) {
    put("append '%s' %x", from, room);
    const size_t n = std::strlen(to);
    if (n + 1 < room) std::strncat(to, from, room - 1 - n);
}
ABI uint64_t s_file_time() { return put("now"), next() * 0x10001; }
ABI uint32_t s_rand() { return put("rand"), uint32_t(next()); }
uint8_t g_machine[6];
ABI const uint8_t* s_machine() { return put("machine"), g_machine; }
template <int I>
ABI int32_t s_number() { return put("number %d", I), int32_t(next() % 1000000); }
ABI void s_user(char* to, uint32_t room) { put("user %x", room), std::snprintf(to, 0x40, "orb@p%llu@m", ull(next() % 100)); }
ABI int64_t s_time(int64_t* p) { return put("time %d", p == nullptr), g_now; }
ABI char* s_ctime(const int64_t* p) { return put("ctime %d", *p == g_now), next() % 12 ? g_time : nullptr; }
ABI const int32_t* s_gmtime(const int64_t* p) { return put("gmtime %d", *p == g_now), g_parts; }
ABI uint64_t s_strlen(const char* p) { return std::strlen(p); }
template <int I>
ABI const char* s_text() {
    static char t[0x20];
    return put("text %d", I), std::snprintf(t, sizeof t, "text%d-%llu", I, ull(next() % 10)), t;
}
ABI uint8_t s_untracked() { return put("untracked"), uint8_t(next() % 3); }
ABI int32_t s_info(int32_t code, char* info) {
    put("address %d", code);
    std::memset(info, 0x55, 0x100);
    if (!g_online && next() % 2) return int32_t(0x80412104);
    if (!g_online) return info[0] = 0;
    return std::snprintf(info, 0x100, "%u.%u.%u.%u", g_ip >> 24, g_ip >> 16 & 255, g_ip >> 8 & 255, g_ip & 255), 0;
}
ABI int32_t s_clock(int64_t* t) { return put("clock"), t[0] = g_now, t[1] = int64_t(next() % 1000000), g_clock_fails ? int32_t(0x80020016) : 0; }
ABI void s_path(uint8_t* p) { put("path"), std::memset(p, 0x11, 0x108); }
ABI void s_file(uint8_t* f) {
    put("file"), std::memset(f, 0x22, 0x120);
    const uint32_t v = 0x1234;
    std::memcpy(f + 4, &v, 4);
}
ABI void s_folder(uint8_t* p, const uint8_t* from) { put("folder %d %x", from == g_crash.folder, p[0x107]), p[0] = 0x12; }
ABI void s_leaf(uint8_t* p, const char* name) { put("leaf %x '%s'", p[0], name), p[0] = 0x13; }
ABI void s_file_at(uint8_t* f, const uint8_t* p) { put("file at %x %x", f[0x11f], p[0]), f[0] = 0x23, f[4] = uint8_t(next()); }
ABI bool s_open(uint8_t* f, uint32_t how, uint32_t v) { return put("open %x %x %x", f[0], how, v), next() % 4 != 0; }
ABI const char* s_name() { return put("name"), "eboot"; }
ABI void s_close(uint8_t* f) { put("close %x", f[0]), f[0] = 0x24; }
ABI void s_forget(uint8_t* f) { put("forget %x", f[0]); }
ABI void s_give(void* files, const uint8_t* p) { put("give %d %x", files == &g_header, p[0]); }
ABI void s_say(Progress*, int32_t percent, const char* t) { put("say %d '%s'", percent, t); }

const struct { uint32_t va; void* fn; } kPatches[] = {
    {0x69720, (void*)s_file_time}, {0x12aaa20, (void*)s_rand}, {0x68540, (void*)s_machine}, {0x652e0, (void*)s_print}, {0x59260, (void*)s_number<1>},
    {0x59280, (void*)s_number<2>}, {0x1009850, (void*)s_number<3>}, {0x10080a0, (void*)s_print_in<0x100>}, {0x1009860, (void*)s_print_in<8>},
    {0x1007fc0, (void*)s_print_in<8>}, {0x65030, (void*)s_copy}, {0x65140, (void*)s_append}, {0x683f0, (void*)s_user}, {0x12aaa00, (void*)s_time},
    {0x12aab70, (void*)s_ctime}, {0x12aab80, (void*)s_gmtime}, {0x652b0, (void*)s_strlen}, {0x59220, (void*)s_text<1>}, {0x59170, (void*)s_text<2>},
    {0x591f0, (void*)s_text<3>}, {0x59190, (void*)s_text<4>}, {0x592a0, (void*)s_untracked}, {0x5a6f0, (void*)s_say_log}, {0x12aaf90, (void*)s_info},
    {0x12aaca0, (void*)s_clock}, {0x87ad0, (void*)s_path}, {0x8a7e0, (void*)s_file}, {0x87ed0, (void*)s_folder}, {0x88400, (void*)s_leaf},
    {0x8a9a0, (void*)s_file_at}, {0x8ac30, (void*)s_open}, {0x8b890, (void*)s_print_file}, {0x597a0, (void*)s_name}, {0x8aa70, (void*)s_close},
    {0x8aa60, (void*)s_forget}, {0xc1d60, (void*)s_give}};

void run(int which, uint64_t seed, void* f) {
    g_seed = seed * 0x9E3779B97F4A7C15ull + uint64_t(which);
    for (int i = 0; i < 8; ++i) next();
    g_log.clear();
    g_online = next() % 3, g_clock_fails = which == 1 && next() % 6 == 0, g_ip = uint32_t(next()), g_now = int64_t(next() % 0x100000000);
    std::memset(static_cast<void*>(&g_header), 0x77, sizeof g_header);
    std::memset(&g_crash, 0, sizeof g_crash);
    g_crash.kind = next() % 12 ? uint32_t(next() % 7) : uint32_t(next()), g_crash.stop = next() % 9 ? uint32_t(next() % 5) : uint32_t(next());
    for (int i = 0; i < 0x90; ++i) g_crash.text[i] = char('a' + next() % 26);
    for (uint8_t& b : g_machine) b = uint8_t(next());
    std::memset(&image_global<char>(kReportName), 0x33, 0x400);
    static const char* const kDays[] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat", "Xyz", "Sxx", "Txx", "Mxx", "Wxx", "Fxx"};
    static const char* const kMonths[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
    std::string month = kMonths[next() % 12];
    if (next() % 4 == 0) month[next() % 3] = kMonths[next() % 12][next() % 3];
    std::snprintf(g_time, sizeof g_time, "%s %s %2d %02d:%02d:%02d %d\n%s", kDays[next() % (next() % 3 ? 7 : 13)], month.c_str(), int(1 + next() % 31), int(next() % 24),
                  int(next() % 60), int(next() % 60), int(2000 + next() % 40), next() % 15 ? "" : "x");
    if (next() % 8 == 0) g_time[3] = 'z';
    for (int32_t& p : g_parts) p = int32_t(next());
    g_parts[5] = next() % 20 ? int32_t(100 + next() % 40) : int32_t(next());
    const Progress::Calls calls{nullptr, s_say};
    Progress progress{&calls};
    if (which == 0) reinterpret_cast<ABI void (*)(ReportHeader*, const Crash*)>(f)(&g_header, &g_crash);
    else reinterpret_cast<ABI void (*)(void*, const Crash*, Progress*, void*)>(f)(nullptr, &g_crash, &progress, &g_header);
    if (which) return;
    put("id %s, %d", g_header.id, g_header.count);
    for (int i = 0; i < 32 && g_header.count == 16; ++i) put("  %s = %.128s", i < 16 ? g_header.keys[i] : "", g_header.values[i]);
    put("name %.1023s time %s first %llx", &image_global<char>(kReportName), g_time, ull(g_header.unknown_00));
}
}  // namespace

namespace d1 {
namespace os { int64_t realtime_us() { return put("clock"), g_now * 1000000 + int64_t(next() % 1000000); } }
namespace pc {
bool network_on() { return put("address 14"), g_online; }
uint32_t network_address() { return g_ip; }
int address_write(uint32_t ip, char* to, int room) { return std::snprintf(to, size_t(room), "%u.%u.%u.%u", ip >> 24, ip >> 16 & 255, ip >> 8 & 255, ip & 255); }
}  // namespace pc
namespace engine::platform {
ABI void report_header_fill_enhanced(ReportHeader*, const Crash*);
ABI void core_dump_info_write_enhanced(void*, const Crash*, Progress*, void*);
}  // namespace engine::platform
}  // namespace d1

extern "C" {
uint32_t probe_patch(int i, uint64_t* fn) {
    if (i >= int(sizeof kPatches / sizeof *kPatches)) return 0;
    return *fn = reinterpret_cast<uint64_t>(kPatches[i].fn), kPatches[i].va;
}
int probe_case(uint64_t original, int which, int side, uint64_t seed) {
    static void* const ours[] = {(void*)report_header_fill, (void*)core_dump_info_write, (void*)report_header_fill_enhanced, (void*)core_dump_info_write_enhanced};
    run(which, seed, reinterpret_cast<void*>(original)), g_first = g_log;
    const bool offline_or_failed = which ? g_clock_fails : !g_online;
    run(which, seed, ours[which + 2 * side]);
    // (without a network the console's call answers in one of two ways; the PC's clock doesn't fail)
    if (side == 1 && offline_or_failed) return 0;
    return g_first != g_log;
}
const char* probe_log(int first) { return (first ? g_first : g_log).c_str(); }
}
