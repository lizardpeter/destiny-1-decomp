// System and user services.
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


}  // namespace d1
