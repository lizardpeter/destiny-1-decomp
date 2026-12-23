// libSceLibcInternal subset (used by libSceFios2.prx) and system/user services.
#include <atomic>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <string>
#include <algorithm>
#include <deque>
#include <mutex>
#include <vector>

#include "hle.h"
#include "settings.h"
#include "runtime.h"

namespace d1 {

// ------------------------------------------------------------------ libSceLibcInternal
static void* li_malloc(size_t n) { return std::malloc(n); }
HLE("malloc", li_malloc)
static void li_free(void* p) { std::free(p); }
HLE("free", li_free)
static void* li_memcpy(void* d, const void* s, size_t n) { return std::memcpy(d, s, n); }
HLE("memcpy", li_memcpy)
static void* li_memset(void* d, int c, size_t n) { return std::memset(d, c, n); }
HLE("memset", li_memset)
static int li_fflush(void*) { std::fflush(stderr); return 0; }
HLE("fflush", li_fflush)
static int64_t li_time(int64_t* t) { int64_t v = std::time(nullptr); if (t) *t = v; return v; }
HLE("time", li_time)
// FreeBSD struct tm: nine ints, then tm_gmtoff (long) and tm_zone (char*).
struct GuestTm { int32_t sec, min, hour, mday, mon, year, wday, yday, isdst, pad; int64_t gmtoff; const char* zone; };
static void to_guest_tm(const struct tm& h, GuestTm* g) {
    *g = {h.tm_sec, h.tm_min, h.tm_hour, h.tm_mday, h.tm_mon, h.tm_year, h.tm_wday, h.tm_yday, h.tm_isdst, 0, 0, "UTC"};
}
static struct tm from_guest_tm(const GuestTm* g) {
    struct tm h{};
    h.tm_sec = g->sec; h.tm_min = g->min; h.tm_hour = g->hour; h.tm_mday = g->mday; h.tm_mon = g->mon;
    h.tm_year = g->year; h.tm_wday = g->wday; h.tm_yday = g->yday; h.tm_isdst = g->isdst;
    return h;
}
static thread_local GuestTm t_tm;
static int li_gmtime_s(GuestTm* out, const int64_t* t) {
    time_t v = time_t(*t);
    struct tm h;
#if D1_WINDOWS
    if (gmtime_s(&h, &v) != 0) return 22;
#else
    if (!gmtime_r(&v, &h)) return 22;
#endif
    to_guest_tm(h, out);
    return 0;
}
HLE("gmtime_s", li_gmtime_s)
static GuestTm* li_gmtime(const int64_t* t) { return li_gmtime_s(&t_tm, t) == 0 ? &t_tm : nullptr; }
HLE("gmtime", li_gmtime)
static GuestTm* li_localtime(const int64_t* t) {
    time_t v = time_t(*t);
    struct tm h;
#if D1_WINDOWS
    if (localtime_s(&h, &v) != 0) return nullptr;
#else
    if (!localtime_r(&v, &h)) return nullptr;
#endif
    to_guest_tm(h, &t_tm);
    return &t_tm;
}
HLE("localtime", li_localtime)
static int64_t li_mktime(GuestTm* t) {
    struct tm h = from_guest_tm(t);
    int64_t r = std::mktime(&h);
    to_guest_tm(h, t);
    return r;
}
HLE("mktime", li_mktime)
static void li_cxa_finalize(void*) {}
HLE("__cxa_finalize", li_cxa_finalize)
static void* g_stdout_obj[32] = {};
HLE_OBJ("_Stdout", g_stdout_obj)
static int g_need_libc_internal = 1;
HLE_OBJ("Need_sceLibcInternal", g_need_libc_internal)

// ------------------------------------------------------------------ libSceSysmodule
static int32_t sceSysmoduleLoadModule(uint16_t id) { log("sceSysmoduleLoadModule(%#x)", id); return SCE_OK; }
HLE("sceSysmoduleLoadModule", sceSysmoduleLoadModule)
static int32_t sceSysmoduleUnloadModule(uint16_t) { return SCE_OK; }
HLE("sceSysmoduleUnloadModule", sceSysmoduleUnloadModule)
static int32_t sceSysmoduleIsLoaded(uint16_t) { return SCE_OK; }
HLE("sceSysmoduleIsLoaded", sceSysmoduleIsLoaded)

// ------------------------------------------------------------------ libSceUserService
static constexpr int32_t kUser = 0x10000001;
static int32_t sceUserServiceInitialize(void*) { return SCE_OK; }
HLE("sceUserServiceInitialize", sceUserServiceInitialize)
static int32_t sceUserServiceTerminate() { return SCE_OK; }
HLE("sceUserServiceTerminate", sceUserServiceTerminate)
static int32_t sceUserServiceGetInitialUser(int32_t* u) { *u = kUser; return SCE_OK; }
HLE("sceUserServiceGetInitialUser", sceUserServiceGetInitialUser)
static int32_t sceUserServiceGetLoginUserIdList(int32_t* l) {
    l[0] = kUser; l[1] = l[2] = l[3] = -1;
    return SCE_OK;
}
HLE("sceUserServiceGetLoginUserIdList", sceUserServiceGetLoginUserIdList)
static int32_t sceUserServiceGetUserName(int32_t, char* buf, size_t n) {
    std::snprintf(buf, n, "%s", settings().name.c_str());
    return SCE_OK;
}
HLE("sceUserServiceGetUserName", sceUserServiceGetUserName)

// ------------------------------------------------------------------ libSceSystemService
// (What the console's status reports never happens here; the sign-in screen still asks: 0079f850.)
struct SystemServiceStatus { int32_t event_num; bool system_ui, overlay, cpu_mode7, bg_media; uint8_t reserved[128]; };
static int32_t sceSystemServiceGetStatus(SystemServiceStatus* s) {
    std::memset(s, 0, sizeof *s);
    return SCE_OK;
}
HLE("sceSystemServiceGetStatus", sceSystemServiceGetStatus)

}  // namespace d1

namespace d1 {
// ------------------------------------------------------------------ libSceAppContent / PlayGo / DiscMap
// For a faithful build: the enhanced one has its own answers and never gets here (P0104, engine/platform/
// downloadable_content.h).
// These write results through pointers. Left as logging stubs they returned "OK" without
// writing, and the game used stack garbage: GetAddcontInfoList's count once came back as
// ~860 million add-ons, a 19 GB allocation and an ENGINE OOM halt in content_check.
static int32_t sceAppContentInitialize(const void*, void*) { return SCE_OK; }
HLE("sceAppContentInitialize", sceAppContentInitialize)
// No add-on content installed for now (the expansions live in the main packages list).
static int32_t sceAppContentGetAddcontInfoList(uint32_t, void* list, uint32_t num, uint32_t* hit) {
    (void)list;
    (void)num;
    if (hit) *hit = 0;
    return SCE_OK;
}
HLE("sceAppContentGetAddcontInfoList", sceAppContentGetAddcontInfoList)
// Param 0 is the SKU flag: 1 = trial, 3 = full game. The game reads anything but 3 as the
// trial (0x296990): "TRIAL MODE" banner, Earth only, no "full sku" offer 0xE0000001.
// Params 1-4 are the title's USER_DEFINED_PARAM values (0 for this title).
static int32_t sceAppContentAppParamGetInt(uint32_t id, int32_t* value) {
    if (value) *value = id == 0 ? 3 : 0;
    return SCE_OK;
}
HLE("sceAppContentAppParamGetInt", sceAppContentAppParamGetInt)
static int32_t sceAppContentDownloadDataGetAvailableSpaceKb(const char*, uint64_t* kb) {
    if (kb) *kb = 64ull << 20;  // 64 GiB
    return SCE_OK;
}
HLE("sceAppContentDownloadDataGetAvailableSpaceKb", sceAppContentDownloadDataGetAvailableSpaceKb)
// (Temporary storage is the engine's own on the PC: temp_storage_mount, P0077.)

// PlayGo (streaming install): everything is installed, nothing left to do.
static int32_t scePlayGoInitialize(const void*) { return SCE_OK; }
HLE("scePlayGoInitialize", scePlayGoInitialize)
static int32_t scePlayGoOpen(int32_t* handle, const void*) { if (handle) *handle = 1; return SCE_OK; }
HLE("scePlayGoOpen", scePlayGoOpen)
static int32_t scePlayGoClose(int32_t) { return SCE_OK; }
HLE("scePlayGoClose", scePlayGoClose)
static int32_t scePlayGoSetLanguageMask(int32_t, uint64_t) { return SCE_OK; }
HLE("scePlayGoSetLanguageMask", scePlayGoSetLanguageMask)
static int32_t scePlayGoGetToDoList(int32_t, void*, uint32_t, uint32_t* entries) {
    if (entries) *entries = 0;
    return SCE_OK;
}
HLE("scePlayGoGetToDoList", scePlayGoGetToDoList)

// Disc map: no disc layout information; the caller reads from the installed files.
static int32_t sceDiscMapIsRequestOnHDD(const char*, uint64_t, uint64_t, int32_t* on_hdd) {
    if (on_hdd) *on_hdd = 1;
    return SCE_OK;
}
HLE("sceDiscMapIsRequestOnHDD", sceDiscMapIsRequestOnHDD)

}  // namespace d1
