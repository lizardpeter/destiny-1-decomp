// Render objects given up by the game (008044e0) wait in a ring of three lists until the renderer is done with them.
// Names made up (records/names.tsv).
#pragma once
#include <cstdint>

#include "d1/image.h"

namespace d1::engine {

// 008046a0, at a tick's start (0074be60): frees what was given up until the ring last moved on, the oldest first.
D1_GAME_ABI void free_released_render_objects();
// 00803cc0, at a tick's end (0074d110): the ring moves on; what is given up from now on goes into its next list.
D1_GAME_ABI void advance_released_render_objects();

}  // namespace d1::engine
