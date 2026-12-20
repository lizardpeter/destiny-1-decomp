// The graphics layer's resource callbacks: what the tag system calls when a resource's memory is bound, moved
// (re-pointed) or released. 007d3400 registers them with the tag system (000cfcc0: the table at 0254ee30);
// a resource's type picks the leaf that writes the memory's address into the resource object.
//
// Types (the tag system's resource kinds, as the leaves treat them): 1-3 texture (the T#), 4 vertex buffer,
// 6 index buffer, 7 buffer (a V#, 00f7d050), 8 pixel shader, 9 vertex shader, 10 geometry shader (two
// programs), 11 and 14, 12 and 13 other shader kinds, 16 none (00001f70), 18 an object holding the address
// at +8 (00073d50). Names made up.
#pragma once

#include <cstdint>

#include "d1/image.h"

namespace d1::engine::gfx {

// The tag system's bind callback (0254ee38): the resource's memory is in place for the first time.
D1_GAME_ABI bool gfx_resource_bind(uint32_t type, uint32_t handle, uint64_t address);
// The re-point callback (0254ee40): the resource's memory moved to address.
D1_GAME_ABI bool gfx_resource_rebind(uint32_t type, uint32_t handle, uint64_t address);

// The leaves, by type (bind / re-point where they differ). Each returns whether it bound the address.
D1_GAME_ABI bool texture_bind(uint32_t handle, uint64_t address);                 // 007d4d40 (1-3)
D1_GAME_ABI bool texture_rebind(uint32_t handle, uint64_t address);               // 007d4840 (1-3)
D1_GAME_ABI bool vertex_buffer_bind(uint32_t handle, uint64_t address);           // 007d4c30 (4)
D1_GAME_ABI bool vertex_buffer_rebind(uint32_t handle, uint64_t address);         // 007d4720 (4)
D1_GAME_ABI bool index_buffer_bind(uint32_t handle, uint64_t address);            // 007d4cb0 (6)
D1_GAME_ABI bool index_buffer_rebind(uint32_t handle, uint64_t address);          // 007d47b0 (6)
D1_GAME_ABI bool buffer_bind(uint32_t handle, uint64_t address);                  // 007d4da0 (7)
D1_GAME_ABI bool pixel_shader_bind(uint32_t handle, uint64_t address);            // 007d4b90 (8)
D1_GAME_ABI bool vertex_shader_bind(uint32_t handle, uint64_t address);           // 007d48c0 (9)
D1_GAME_ABI bool geometry_shader_bind(uint32_t handle, uint64_t address);         // 007d4ab0 (10)
D1_GAME_ABI bool geometry_shader_rebind(uint32_t handle, uint64_t address);       // 007d4aa0 (10)
D1_GAME_ABI bool shader_bind_11(uint32_t handle, uint64_t address);               // 007d4970 (11, 14)
D1_GAME_ABI bool shader_bind_12(uint32_t handle, uint64_t address);               // 007d49f0 (12, 13)

}  // namespace d1::engine::gfx
