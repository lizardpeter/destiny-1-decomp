// What is left of libSceNet / libSceNetCtl for the NP Toolkit and three functions (0009c3d0, 002eaae0, 002c0b80; the engine's and DemonWare's own sockets are the PC's,
// P0103: pc_socket.h, pc_network.h), and libSceNpManager / libSceNpAuth as a local "signed in" user.
#include "net_compat.h"

#include <atomic>
#include <cstdlib>
#include <cstring>

#include "os.h"

#include "hle.h"
#include "pc_network.h"
#include "pc_socket.h"
#include "settings.h"

namespace d1 {

// ------------------------------------------------------------------ init / control
static int32_t sceNetInit() { return SCE_OK; }
HLE("sceNetInit", sceNetInit)
static int32_t sceNetTerm() { return SCE_OK; }
HLE("sceNetTerm", sceNetTerm)
static int32_t sceNetPoolCreate(const char*, int, int) { static std::atomic<int> id{0}; return ++id; }
HLE("sceNetPoolCreate", sceNetPoolCreate)
static int32_t sceNetPoolDestroy(int) { return SCE_OK; }
HLE("sceNetPoolDestroy", sceNetPoolDestroy)
static int32_t sceNetCtlInit() { return SCE_OK; }
HLE("sceNetCtlInit", sceNetCtlInit)
static int32_t sceNetCtlTerm() { return SCE_OK; }
HLE("sceNetCtlTerm", sceNetCtlTerm)
static int32_t sceNetCtlGetState(int* s) { *s = pc::network_on() ? 3 : 0; return SCE_OK; }  // 3 = IP obtained
HLE("sceNetCtlGetState", sceNetCtlGetState)
static int32_t sceNetCtlGetInfo(int code, uint8_t* info) {
    if (!pc::network_on()) return int32_t(0x80412104);
    std::memset(info, 0, 256);
    auto str = [&](const char* s) { std::strcpy(reinterpret_cast<char*>(info), s); };
    switch (code) {
    case 1: break;                                   // device: wired
    case 2: { uint8_t id[6]; pc::network_machine(id); std::memcpy(info, id, 6); break; }
    case 3: { uint32_t mtu = 1500; std::memcpy(info, &mtu, 4); break; }
    case 4: info[0] = 1; break;                      // link up
    case 11: break;                                  // ip config: DHCP
    case 14: pc::address_write(pc::network_address(), reinterpret_cast<char*>(info), 16); break;  // ip address
    case 15: str("255.255.255.0"); break;            // netmask
    case 16: str("10.0.2.2"); break;                 // default route
    case 17: case 18: str("10.0.2.3"); break;        // DNS
    default: break;
    }
    return SCE_OK;
}
HLE("sceNetCtlGetInfo", sceNetCtlGetInfo)
struct NatInfo { uint32_t size; int32_t stun_status, nat_type; uint32_t mapped_addr; };
static int32_t sceNetCtlGetNatInfo(NatInfo* n) {
    if (!pc::network_on()) return int32_t(0x80412104);
    n->stun_status = 1;
    n->nat_type = 2;
    n->mapped_addr = htonl(pc::network_address());
    return SCE_OK;
}
HLE("sceNetCtlGetNatInfo", sceNetCtlGetNatInfo)
static int32_t sceNetCtlGetResult(int, int* r) { if (r) *r = pc::network_on() ? 0 : int(0x80412104); return SCE_OK; }
HLE("sceNetCtlGetResult", sceNetCtlGetResult)
static int32_t sceNetCtlRegisterCallback(void*, void*, int* id) { if (id) *id = 1; return SCE_OK; }
HLE("sceNetCtlRegisterCallback", sceNetCtlRegisterCallback)
static int32_t sceNetCtlUnregisterCallback(int) { return SCE_OK; }
HLE("sceNetCtlUnregisterCallback", sceNetCtlUnregisterCallback)
static int32_t sceNetCtlCheckCallback() { return SCE_OK; }
HLE("sceNetCtlCheckCallback", sceNetCtlCheckCallback)
// (for 002eaae0 alone, which still asks sceNetCtlGetInfo for the PC's address and reads it back from text)
static int sceNetInetPton(int, const char* text, uint32_t* to) {
    uint32_t ip;
    if (!pc::address_read(text, ip)) return 0;
    *to = htonl(ip);
    return 1;
}
HLE("sceNetInetPton", sceNetInetPton)

// ------------------------------------------------------------------ PSN: local signed-in user
struct NpOnlineId { char data[16]; int8_t term; int8_t dummy[3]; };
struct NpId { NpOnlineId handle; uint8_t opt[8]; uint8_t reserved[8]; };

static int32_t sceNpGetState(int32_t, int32_t* state) { *state = pc::network_on() ? 2 : 1; return SCE_OK; }
HLE("sceNpGetState", sceNpGetState)
static int32_t sceNpGetOnlineId(int32_t, NpOnlineId* id) {
    std::memset(id, 0, sizeof *id);
    std::strncpy(id->data, settings().name.c_str(), 16);
    return SCE_OK;
}
HLE("sceNpGetOnlineId", sceNpGetOnlineId)
static int32_t sceNpGetNpId(int32_t u, NpId* id) {
    std::memset(id, 0, sizeof *id);
    return sceNpGetOnlineId(u, &id->handle);
}
HLE("sceNpGetNpId", sceNpGetNpId)
static int32_t sceNpGetAccountCountry(const NpOnlineId*, char* cc) { cc[0] = 'u'; cc[1] = 's'; cc[2] = 0; return SCE_OK; }
HLE("sceNpGetAccountCountry", sceNpGetAccountCountry)
static int32_t sceNpGetParentalControlInfo(int32_t, const NpOnlineId*, int8_t* age, uint8_t* info) {
    *age = 30;
    info[0] = info[1] = info[2] = 0;
    return SCE_OK;
}
HLE("sceNpGetParentalControlInfo", sceNpGetParentalControlInfo)
static std::atomic<int32_t> g_np_req{0x10000};
static int32_t np_create_request() { return ++g_np_req; }
HLE("sceNpCreateRequest", np_create_request)
HLE("sceNpCreateAsyncRequest", np_create_request)
HLE("sceNpAuthCreateRequest", np_create_request)
HLE("sceNpAuthCreateAsyncRequest", np_create_request)
static int32_t np_ok() { return SCE_OK; }
HLE("sceNpDeleteRequest", np_ok)
HLE("sceNpAbortRequest", np_ok)
HLE("sceNpAuthDeleteRequest", np_ok)
HLE("sceNpSetNpTitleId", np_ok)
HLE("sceNpSetContentRestriction", np_ok)
HLE("sceNpNotifyPlusFeature", np_ok)
HLE("sceNpRegisterPlusEventCallback", np_ok)
HLE("sceNpUnregisterPlusEventCallback", np_ok)
HLE("sceNpRegisterGamePresenceCallback", np_ok)
HLE("sceNpUnregisterStateCallback", np_ok)
static int32_t sceNpCheckNpAvailability(int32_t, const NpOnlineId*) {
    return pc::network_on() ? SCE_OK : int32_t(0x80550003);  // signed out
}
HLE("sceNpCheckNpAvailability", sceNpCheckNpAvailability)
static int32_t np_poll(int32_t, int32_t* result) { if (result) *result = 0; return SCE_OK; }  // finished, success
HLE("sceNpPollAsync", np_poll)
HLE("sceNpAuthPollAsync", np_poll)
struct CheckPlusResult { bool authorized; uint8_t reserved[32]; };
static int32_t sceNpCheckPlus(int32_t, const void*, CheckPlusResult* r) { std::memset(r, 0, sizeof *r); r->authorized = true; return SCE_OK; }
HLE("sceNpCheckPlus", sceNpCheckPlus)
static int32_t sceNpGetGamePresenceStatus(const NpOnlineId*, int32_t* status) { *status = 1; return SCE_OK; }
HLE("sceNpGetGamePresenceStatus", sceNpGetGamePresenceStatus)

using NpStateCallback = D1_SYSV void (*)(int32_t user, int32_t state, void* userdata);  // game code
static NpStateCallback g_np_cb = nullptr;
static void* g_np_cb_data = nullptr;
static std::atomic<bool> g_np_cb_pending{false};
// Returns 0: the game's NP toolkit (eboot+0xFA7E10) treats anything else as failure, and its
// thread then quits before the main thread waits for it (the intermittent start-up hang).
static int32_t sceNpRegisterStateCallback(NpStateCallback cb, void* ud) {
    g_np_cb = cb;
    g_np_cb_data = ud;
    g_np_cb_pending = true;
    return SCE_OK;
}
HLE("sceNpRegisterStateCallback", sceNpRegisterStateCallback)
static int32_t sceNpCheckCallback() {
    if (g_np_cb && g_np_cb_pending.exchange(false)) g_np_cb(0x10000001, pc::network_on() ? 2 : 1, g_np_cb_data);
    return SCE_OK;
}
HLE("sceNpCheckCallback", sceNpCheckCallback)

struct NpAuthorizationCode { char code[129]; uint8_t padding[7]; };
static int32_t sceNpAuthGetAuthorizationCode(int32_t, const void*, NpAuthorizationCode* code, int32_t* issuer) {
    // The code carries the player's online id to the backend (psn.rs -> sign-on -> BAP), which
    // keeps an account per player; real Bungie/Sony servers would reject it.
    std::memset(code, 0, sizeof *code);
    std::snprintf(code->code, sizeof code->code, "D1NATIVE-%s", settings().name.c_str());
    log("np: authorization code requested -> %s", code->code);
    if (issuer) *issuer = 1;
    return SCE_OK;
}
HLE("sceNpAuthGetAuthorizationCode", sceNpAuthGetAuthorizationCode)

}  // namespace d1
