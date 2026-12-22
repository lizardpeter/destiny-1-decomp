// P0082: direct weapon selection. A weapon key sets the player's wanted weapon index in the control program slot,
// where the program's own swap button moves it: the event carries it to the simulation, which switches to it
// as it does for the button. Next and previous step through the weapons the unit can use (the engine's own search,
// 00bd7310, in either direction). A key counts only when the control program ran: not in menus, on a loading
// screen or while the interface holds the input. Everything else is the faithful function (include/omaha/
// player_control/control_program.h).
#include "late_look.h"
#include "omaha/player_control/control_program.h"
#include "pc_frontend.h"

namespace d1::omaha {
namespace {
constexpr int32_t kFourthWeapon = 3;  // (not one of the three the player carries: nothing the keys select)

void weapon_keys(int32_t unit, int32_t& weapon) {
    const render::WeaponRequest r = render::take_weapon_request();
    if (r.index >= 0 && game_function<D1_GAME_ABI int32_t(int32_t, int32_t)>(0x00bd5340)(unit, r.index) != -1)
        weapon = r.index;
    const int32_t step = r.step < 0 ? -1 : 1;
    for (int n = r.step < 0 ? -r.step : r.step; n > 0; --n) {
        int32_t w = weapon;
        for (int k = 0; k < 4; ++k) {
            w = int16_t(game_function<D1_GAME_ABI int32_t(int32_t, int32_t, int32_t)>(0x00bd7310)(unit, int16_t(w), step));
            if (w != kFourthWeapon) break;
        }
        if (w >= 0 && w != kFourthWeapon) weapon = w;
    }
}
}  // namespace

D1_GAME_ABI void control_program_run_enhanced(float dt, float f2, int32_t slot, uint32_t player, ControlEvent* event) {
    late_look::clear();  // P0083: until this frame's look runs
    control_program_run_with(dt, f2, slot, player, event, weapon_keys);
}
D1_ENHANCED(00744990, control_program_run_enhanced);

}  // namespace d1::omaha
