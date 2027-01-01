// The player's controls by the world's steps (P0240). The abstraction is read once a frame, and menus and prompts go by that. The
// player's controls (00929ef0) run once for every tick of the world instead, each time with what the keyboard and mouse did in that
// part of the time, so what is pressed doesn't depend on how long a frame takes.
#pragma once
#include <cstdint>

#include "engine/input/input_abstraction.h"

namespace d1::engine::control_steps {

// The frame's input was read: whether the keyboard and mouse are player 0's device in it.
void frame(bool keys);

// While one lives, player 0's abstraction is that step's. What the controls change in it is kept, the input itself put back.
class Step {
public:
    // `number` of `count` in this frame; `ticks`: the world takes its controls in this step (a frame between two ticks has
    // one that doesn't: the world gets it joined with the next).
    Step(int number, int count, bool ticks);
    ~Step();
    Step(const Step&) = delete;

private:
    bool active_;
    InputAbstractionPlayer before_, given_;
};

int64_t until();  // the time the last step's input goes up to (render::input_now)

}  // namespace d1::engine::control_steps
