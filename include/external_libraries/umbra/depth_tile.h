#pragma once

namespace umbra {
// The portal depth writer and occlusion scans address pixels as 4*y+x within each tile.
struct alignas(16) DepthTile { float z[16]; };
static_assert(sizeof(DepthTile) == 0x40);
}  // namespace umbra
