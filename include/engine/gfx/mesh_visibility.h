// Per-instance visibility used by mesh_draw (00845f10) and 00844f90. Names are made up.
#pragma once

#include "engine/gfx/mesh_draw.h"

namespace d1::engine::gfx {

struct __attribute__((packed)) MeshVisibilityBit {
    uint16_t index; // byte in the visibility table
    uint8_t mask;
    uint8_t unknown;
};
static_assert(sizeof(MeshVisibilityBit) == 4 && offsetof(MeshVisibilityBit, mask) == 2);

// The mesh state's i-th entry selects a byte and mask for instance flag i.
using MeshFilter = D1_GAME_ABI void(const Mesh*, const MeshVisibilityBit*, const uint8_t*, uint32_t, uint8_t*);
MeshFilter mesh_visibility;  // 00844d00
MeshFilter mesh_occlusion;   // 00844e40

}  // namespace d1::engine::gfx
