// The files of a crash report that ask the console something: the header, with who, when and what (0009c3d0), and
// core_dump_info.txt (000c0820). The game makes a report when it stops itself (009489d0). Names and layouts are made up
// (records/names.tsv).
#pragma once
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <initializer_list>

#include "d1/image.h"

namespace d1::engine::platform {

struct Crash {
    uint32_t kind;       // 0..5
    uint32_t stop;       // +0x04, of kind 3
    uint8_t unknown_08[0x218];
    char text[0x6888];   // +0x220: what happened
    uint8_t folder[0x108];  // +0x6aa8: where the report's files go (a path)
};
static_assert(offsetof(Crash, text) == 0x220 && offsetof(Crash, folder) == 0x6aa8);

struct ReportHeader {
    uint64_t unknown_00;
    const char* keys[32];
    char values[32][0x80];  // +0x108
    int32_t count;          // +0x1108
    char id[0x30];          // +0x110c: a random one, with the time and the machine in it
};
static_assert(offsetof(ReportHeader, values) == 0x108 && offsetof(ReportHeader, id) == 0x110c);
constexpr uint64_t kReportName = 0x01ac6551;   // the last report's, [0x400]
constexpr uint64_t kUploadTypes = 0x01904dd0;  // [8] texts

struct Progress {  // who is told how far the report is
    struct Calls {
        void* begin;
        D1_GAME_ABI void (*say)(Progress* p, int32_t percent, const char* text);
    } const* calls;
};

D1_GAME_ABI void report_header_fill(ReportHeader* r, const Crash* crash);  // 0009c3d0
D1_GAME_ABI void core_dump_info_write(void* self, const Crash* crash, Progress* progress, void* files);  // 000c0820

inline void copy_text(char* to, const char* from, uint32_t room) { game_function<D1_GAME_ABI void(char*, const char*, uint32_t)>(0x00065030)(to, from, room); }

// "Wed Dec 23 12:34:56 2026\n" becomes "Wed_12232026_123456_<number>". The month's number is written into `time` too.
inline void report_time_name(char* time, const char* number, char* name) {
    static constexpr char kMonths[12][4] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
    for (int i = 0; i < 12; ++i)
        if (std::memcmp(time + 4, kMonths[i], 3) == 0) {
            time[4] = '_', time[5] = char('0' + (i + 1) / 10), time[6] = char('0' + (i + 1) % 10);
            break;
        }
    static constexpr uint8_t kFrom[] = {0, 1, 3, 4, 5, 6, 8, 9, 20, 21, 22, 23, 0, 11, 12, 14, 15, 17, 18};
    for (int i = 0; i < 19; ++i) name[i] = time[kFrom[i]];
    name[12] = name[19] = '_';
    std::memcpy(name + 20, number, 6), name[26] = 0;
    if (name[2] == ' ')
        for (const char* const day : {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"})
            if (name[0] == day[0] && name[1] == day[1]) name[2] = day[2];
    if (name[6] == ' ') name[6] = '0';
}

// `address` writes this machine's address over "0.0.0.0" when it has one.
template <class Address>
void report_header_with(ReportHeader* r, const Crash* crash, Address address) {
    r->count = 0;
    const uint64_t now = game_function<D1_GAME_ABI uint64_t()>(0x00069720)();
    const auto random = game_function<D1_GAME_ABI uint32_t()>(0x012aaa20);  // rand
    const uint32_t any = random();
    const uint8_t* const m = game_function<D1_GAME_ABI const uint8_t*()>(0x00068540)();  // the machine's six bytes
    using Print = D1_GAME_ABI int32_t(char*, uint64_t, const char*, ...);
    game_function<Print>(0x000652e0)(r->id, sizeof r->id, "%08x-%04x-%04x-%02x%02x-%02x%02x%02x%02x%02x%02x", uint32_t(now), uint32_t(now >> 32) & 0xffff,
                                     (uint32_t(now >> 48) & 0xfff) + 0x1000, (any >> 8 & 0x3f) | 0x80, any & 0xff, m[0], m[1], m[2], m[3], m[4], m[5]);
    const int32_t build = game_function<D1_GAME_ABI int32_t()>(0x00059260)(), revision = game_function<D1_GAME_ABI int32_t()>(0x00059280)();
    int type = 0;
    switch (crash->kind) {
    case 0: case 2: type = 7; break;
    case 1: type = 2; break;
    case 3: type = crash->stop == 0 ? 3 : crash->stop == 3 ? 5 : crash->stop == 1 ? 6 : 4; break;
    case 4: case 5: type = 1; break;
    }
    const char* const upload_type = (&image_global<const char*>(kUploadTypes))[type];
    using PrintIn = D1_GAME_ABI int32_t(char*, const char*, ...);
    char upload_name[0x100], build_text[8], revision_text[8], insecure[0x10], secure[0x80], user[0xa0];
    game_function<PrintIn>(0x010080a0)(upload_name, "%s-%s", upload_type, r->id);
    game_function<PrintIn>(0x01009860)(build_text, "%d", build);
    game_function<PrintIn>(0x01009860)(revision_text, "%d", revision);
    copy_text(insecure, "0.0.0.0", sizeof insecure);
    copy_text(secure, "0.0.0.0", sizeof secure);
    address(insecure);
    const auto user_text = game_function<D1_GAME_ABI void(char*, uint32_t)>(0x000683f0);  // "orb@<player>@<machine>"
    user_text(user, 0xa0);
    int64_t seconds = game_function<D1_GAME_ABI int64_t(int64_t*)>(0x012aaa00)(nullptr);                        // time
    char* const time = game_function<D1_GAME_ABI char*(const int64_t*)>(0x012aab70)(&seconds);                  // ctime
    const int32_t* const parts = game_function<D1_GAME_ABI const int32_t*(const int64_t*)>(0x012aab80)(&seconds);  // gmtime
    char number[8], name[0x80];
    game_function<PrintIn>(0x01007fc0)(number, "%06d", game_function<D1_GAME_ABI int32_t()>(0x01009850)());
    if (time && game_function<D1_GAME_ABI uint64_t(const char*)>(0x000652b0)(time) == 25 && int32_t(uint32_t(parts[5]) + 1900) >= 2006) {
        report_time_name(time, number, name);
    } else {  // no believable time
        uint32_t n[6];
        for (uint32_t& v : n) v = random();
        game_function<Print>(0x000652e0)(name, sizeof name, "FAK_%02d%02d%04d_%02d%02d%02d_%s", n[0] % 100, n[1] % 100, n[2] % 10000, n[3] % 100, n[4] % 100,
                                         n[5] % 100, number);
    }
    user_text(user, 0x80);
    const auto append = game_function<D1_GAME_ABI void(char*, const char*, uint32_t)>(0x00065140);
    append(name, "@", 0x80);
    append(name, user, 0x80);
    copy_text(&image_global<char>(kReportName), name, 0x400);

    const auto add = [&](const char* key, const char* value) {
        r->keys[r->count] = key;
        copy_text(r->values[r->count], value, 0x80);
        ++r->count;
    };
    using Text = D1_GAME_ABI const char*();
    add("uploadTitle", game_function<Text>(0x00059220)());
    add("sessionString", game_function<Text>(0x00059170)());
    add("uploadDescription", crash->text);
    game_function<D1_GAME_ABI void(int32_t, const char*, ...)>(0x0005a6f0)(5, "crash:automation:upload_name: %s", upload_name);
    add("uploadName", upload_name);
    add("uploadType", upload_type);
    add("buildString", game_function<Text>(0x000591f0)());
    add("parcelType", "1");
    add("uploader", "TigerFoundation");
    add("uploaderVersion", "1");
    add("platform", "orb");
    add("systemid", game_function<Text>(0x00059190)());
    add("content_build", build_text);
    add("content_revision", revision_text);
    add("content_untracked", game_function<D1_GAME_ABI uint8_t()>(0x000592a0)() ? "1" : "0");
    add("insecureIP", insecure);
    add("secureIP", secure);
}

// `clock` gives the seconds since 1970.
template <class Clock>
void core_dump_info_with(const Crash* crash, Progress* progress, void* files, Clock clock) {
    alignas(8) uint8_t path[0x108], file[0x120];  // the engine's path and file
    game_function<D1_GAME_ABI void(void*)>(0x00087ad0)(path);
    game_function<D1_GAME_ABI void(void*)>(0x0008a7e0)(file);
    progress->calls->say(progress, 0, "Generating core dump info file.");
    game_function<D1_GAME_ABI void(void*, const void*)>(0x00087ed0)(path, crash->folder);
    game_function<D1_GAME_ABI void(void*, const char*)>(0x00088400)(path, "core_dump_info.txt");
    game_function<D1_GAME_ABI void(void*, const void*)>(0x0008a9a0)(file, path);
    uint32_t mode;
    std::memcpy(&mode, file + 4, 4);
    if (game_function<D1_GAME_ABI bool(void*, uint32_t, uint32_t)>(0x0008ac30)(file, 5, mode)) {
        const auto print = game_function<D1_GAME_ABI void(void*, const char*, ...)>(0x0008b890);
        print(file, "Executable name: %s\r\n", game_function<D1_GAME_ABI const char*()>(0x000597a0)());
        const int64_t now = clock();
        print(file, "Timestamp: %lld\r\n", static_cast<long long>(now));
        game_function<D1_GAME_ABI void(int32_t, const char*, ...)>(0x0005a6f0)(5, "system:minidump: Current timestamp: %lld", static_cast<long long>(now));
        game_function<D1_GAME_ABI void(void*)>(0x0008aa70)(file);
        game_function<D1_GAME_ABI void(void*, const void*)>(0x000c1d60)(files, path);
    }
    game_function<D1_GAME_ABI void(void*)>(0x0008aa60)(file);
}

}  // namespace d1::engine::platform
