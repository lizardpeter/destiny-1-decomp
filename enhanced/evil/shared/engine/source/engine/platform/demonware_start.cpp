// P0120: DemonWare is told the PC's own address, as a number. Without a network it has none, as on a console without one.
#include "engine/platform/demonware_start.h"

#include "pc_network.h"

namespace d1::engine::platform {

D1_GAME_ABI uint8_t demonware_start_enhanced() {
    return demonware_start_with([](uint32_t& ip) {
        if (!pc::network_on()) return false;
        ip = __builtin_bswap32(pc::network_address());
        return true;
    });
}
D1_ENHANCED(002eaae0, demonware_start_enhanced);

}  // namespace d1::engine::platform
