// What a view shows of a mesh's instances, one flag byte each (docs/instance-flags.md). Names are made up.
#pragma once
#include <immintrin.h>

#include "engine/gfx/mesh_visibility.h"
#include "engine/gfx/render_view.h"

namespace d1::engine::gfx {

// Four instances. The lod fields are distances at a scale of one.
struct MeshBounds {
    __m128 x, y, z, radius;
    __m128 lod_first;   // +0x40 its lowest bit chooses between two scales of the view
    __m128 lod_second;  // +0x50
    __m128 lod_last;    // +0x60
};
static_assert(sizeof(MeshBounds) == 0x70);

// A view's six planes as 010726c0 makes them, inside positive.
struct ViewPlanes {
    __m128 origin;
    __m128 plane[6];  // +0x10 the first is the near one
    __m128 near_again;
    int32_t count;    // +0x80
};
static_assert(offsetof(ViewPlanes, count) == 0x80);
using MakeViewPlanes = D1_GAME_ABI void(ViewPlanes* out, const float* matrix, const float* origin, uint8_t depth_down);

// The parts of RenderView it reads that have no fields there yet.
constexpr size_t kViewNear = 0x100;           // the near plane's distance
constexpr size_t kViewLodScale = 0x454;       // four: first (lowest bit set), first, second, last
constexpr size_t kViewPlaneOrigin = 0x5b0;    // in RenderView::matrices, as is
constexpr size_t kViewPlaneMatrix = 0x680;

// The low bits hold the level of detail and its fade.
namespace instance_flag {
enum : uint8_t { lod = 0x03, no_sweep = 0x20, small = 0x40, hidden = 0x80 };
}
constexpr uint64_t kMeshSmallest = 0x18deeb8;  // the radius to distance ratio an instance must exceed
constexpr uint64_t kMeshFade = 0x26f2368;      // the fade's full value, then its rate for the first two, then the last

// 00844f90: far_distance bounds the view along its near plane; direction is where the instances' shadows go. With
// `used` instances no part draws are hidden as well (00845d50).
using InstanceFlags = D1_GAME_ABI void(float far_distance, const Mesh* mesh, uint8_t used, const RenderView* view,
                                       const MeshVisibilityBit* state, const uint8_t* table, const __m128* direction,
                                       uint8_t* flags);
InstanceFlags instance_flags;
InstanceFlags instance_flags_enhanced;

}  // namespace d1::engine::gfx
