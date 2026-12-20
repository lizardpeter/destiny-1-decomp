// A streamed resource's mip memory handed to the graphics layer's mip callback (*0254ee80, gfx texture_mips):
// the memory the low and high mip handles name (0 for -1). Names made up (records/names.tsv).
#pragma once

#include <cstdint>

#include "d1/image.h"

namespace d1::engine::tag {

// 000e01e0: for one resource.
D1_GAME_ABI void resource_apply_mip_handles(uint64_t resource, uint32_t low, uint32_t high);
// 000e00d0: for every resource linked to the tag's memory (000de860 walks them, calling 000e01c0).
D1_GAME_ABI void resource_notify_mip_memory_links(uint64_t tag, uint32_t low, uint32_t high);
// 000e01c0: one linked resource; memory[0] the high mips', memory[1] the low mips'.
D1_GAME_ABI void resource_invoke_mip_callback(uint64_t resource, const uint64_t* memory);

}  // namespace d1::engine::tag
