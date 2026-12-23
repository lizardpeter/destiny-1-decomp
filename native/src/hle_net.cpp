// What is left of libSceNet, libSceNetCtl and libSceNpManager: four small functions of the engine's (0009c3d0, 002eaae0,
// 002962a0, 00295460) and the pools of its HTTP library. Its sockets are the PC's (P0103), who plays is the settings'
// (P0101), sessions and friends are the backend's (P0102, P0106).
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
static int32_t sceNetPoolCreate(const char*, int, int) { static std::atomic<int> id{0}; return ++id; }
HLE("sceNetPoolCreate", sceNetPoolCreate)
static int32_t sceNetPoolDestroy(int) { return SCE_OK; }
HLE("sceNetPoolDestroy", sceNetPoolDestroy)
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
// (for 002eaae0 alone, which still asks sceNetCtlGetInfo for the PC's address and reads it back from text)
static int sceNetInetPton(int, const char* text, uint32_t* to) {
    uint32_t ip;
    if (!pc::address_read(text, ip)) return 0;
    *to = htonl(ip);
    return 1;
}
HLE("sceNetInetPton", sceNetInetPton)

// ------------------------------------------------------------------ the player
struct NpOnlineId { char data[16]; int8_t term; int8_t dummy[3]; };
static int32_t sceNpGetOnlineId(int32_t, NpOnlineId* id) {
    std::memset(id, 0, sizeof *id);
    std::strncpy(id->data, settings().name.c_str(), 16);
    return SCE_OK;
}
HLE("sceNpGetOnlineId", sceNpGetOnlineId)
static int32_t np_ok() { return SCE_OK; }
HLE("sceNpSetNpTitleId", np_ok)
HLE("sceNpSetContentRestriction", np_ok)
HLE("sceNpCheckCallback", np_ok)  // (nobody registers one)

}  // namespace d1
