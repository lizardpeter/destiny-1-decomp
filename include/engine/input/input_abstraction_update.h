// The sections of input_abstraction_update (00926910), shared by the faithful function (src/) and its
// enhanced override, which replaces only the keyboard and mouse section.
#pragma once
#include "engine/input/input_abstraction.h"

namespace d1::engine {

D1_GAME_ABI void input_abstraction_update();

namespace input_abstraction {
// The pad-connected section for player p: sticks, touch points, motion, buttons, bindings, axes.
void update_from_pad(int p);
// True when player 0's pad and every abstract button are idle (the keyboard may then drive player 0).
bool pad_idle();
// Bungie's keyboard and mouse section (player 0): fixed developer keys and mouse buttons.
void update_from_keyboard_mouse();
// A player with no pad: everything cleared once.
void clear_inactive(int p);
}  // namespace input_abstraction

}  // namespace d1::engine
