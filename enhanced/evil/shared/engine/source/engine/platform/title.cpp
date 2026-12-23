// P0119: the PC has no platform that wants the title's id, secrets and age, or that calls back.
#include "engine/platform/title.h"

namespace d1::engine::platform {

D1_GAME_ABI bool title_setup_enhanced() { return true; }
D1_ENHANCED(002962a0, title_setup_enhanced);
D1_GAME_ABI void platform_tick_enhanced() {}
D1_ENHANCED(002c1010, platform_tick_enhanced);

}  // namespace d1::engine::platform
