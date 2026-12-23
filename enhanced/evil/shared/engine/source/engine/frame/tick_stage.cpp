// P0130: the effects that go with a tick (particles, decals and the like: 007ce920, 007d8c30, 00873f50, 008819c0) advance
// by a tick's length. They were given the frame's, the same thing while every frame is a tick long; with four frames
// to a tick they would run at a quarter of their speed. The rest is the faithful stage
// (include/engine/frame/tick_stage.h).
#include "engine/frame/tick_stage.h"

#include "engine/frame/game_time.h"

namespace d1::engine {

D1_GAME_ABI void tick_end_stage_enhanced() { tick_end_stage_with(game_time()->tick_seconds); }
D1_ENHANCED(0074ce50, tick_end_stage_enhanced);

}  // namespace d1::engine
