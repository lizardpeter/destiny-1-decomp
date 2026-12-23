// DemonWare's start (include/engine/platform/demonware_start.h). Verified by tests/replay/verify_demonware_start.py. The file
// path is a proposal (docs/source-tree.md).
#include "engine/platform/demonware_start.h"

namespace d1::engine::platform {

D1_GAME_ABI uint8_t demonware_start() {
    return demonware_start_with([](uint32_t& ip) {
        char info[0x100];  // (the console's SceNetCtlInfo)
        if (const int32_t error = game_function<D1_GAME_ABI int32_t(int32_t, char*)>(0x012aaf90)(14, info)) {  // sceNetCtlGetInfo: the IP address
            log_line(0x02686ba0, 0x02686b98, 0x01629157, error);
            return false;
        }
        if (game_function<D1_GAME_ABI int32_t(int32_t, const char*, uint32_t*)>(0x012ab900)(2, info, &ip) > 0) return true;  // sceNetInetPton
        log_line(0x02686b90, 0x02686b88, 0x0162911e, static_cast<const char*>(info));
        return false;
    });
}
D1_FAITHFUL(002eaae0, demonware_start);

}  // namespace d1::engine::platform
