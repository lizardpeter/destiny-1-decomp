// Enhanced c_action_impl_melee_recover update (00382d40), P0134: a melee attack's motion gives way to the unit's own
// in the console's five 30 Hz ticks, a sixth of a second, at any tick rate (B0269). The original takes a fifth of
// the weight every tick, so at 60 ticks a second it would be gone in a twelfth.
#include "omaha/animation/melee_recover_action.h"
#include "omaha/main/tick_rate.h"

namespace d1::omaha {

D1_GAME_ABI bool melee_recover_update_enhanced(void*, void* context, MeleeRecover* action) {
    return melee_recover_blend(context, action, 0.2f / ticks_per_authored_tick());
}
D1_ENHANCED(00382d40, melee_recover_update_enhanced);

}  // namespace d1::omaha
