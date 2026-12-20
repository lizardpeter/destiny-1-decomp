// The tag system's resource event callback (000cb940; registered at 02554838 and 02554860 by the tag system's
// setup, 000cb5xx): a tag's resource reached a new state. Names made up.
#pragma once

#include <cstdint>

#include "d1/image.h"

namespace d1::engine::tag {

// kind 1 or 6: a tag whose resource is streamed (flags +4 bit 0x20) and has a resource tag (+0x10) is bound
// through the graphics layer's bind callback (*0254ee38, with the resource's type from +7): to the memory of
// its high mips (000de510) when that is loaded (000e0290), then both mip handles applied (000e01e0); otherwise
// to the resource's own memory. Kind 5 or 9: the low mips' handle is handed on (000de470, 000de960). Nothing
// happens while the tag system is shutting down (018dac11). Always returns 0.
D1_GAME_ABI uint64_t tag_resource_event(int32_t kind, uint32_t tag);

}  // namespace d1::engine::tag
