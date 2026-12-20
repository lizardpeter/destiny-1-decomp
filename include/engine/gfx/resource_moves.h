// A resource's memory moved by the tag system's defragmentation (callbacks 0254ee50 / 0254ee58 registered by
// 007d3400): the bytes are copied by the GPU copy queue (007da960), and when the copy is done the memory links
// are told (000e00d0) and the containers unpinned. Names made up except where records/names.tsv says otherwise.
#pragma once

#include <cstdint>

#include "d1/image.h"

namespace d1::engine::gfx {

// 007d3560: the resource of tag `from` is copied into the memory of tag `to` (at the offset the graphics layer's
// query, *0254ee98 kind 1, gives; kind 2: the bytes), the containers pinned until 007d3720 runs.
D1_GAME_ABI void gfx_resource_move_copy(uint32_t from, uint32_t to);
// 007d3720: the copy's completion (a: the moved container, b: the split temporary one).
D1_GAME_ABI void gfx_resource_move_copied(const uint64_t* a, const uint64_t* b, uint64_t, uint64_t);
// 007d37b0: the two tags' memory is exchanged in place (no bytes copied); completion 007d3960.
D1_GAME_ABI void gfx_resource_move_commit(uint32_t a, uint32_t b);
D1_GAME_ABI void gfx_resource_move_committed(const uint64_t* a, const uint64_t* b, uint64_t, uint64_t);

}  // namespace d1::engine::gfx
