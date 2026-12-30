// A render view (0x2910 bytes, 8 of them in the renderer) as far as its camera goes, and the matrices made from it.
// Matrices are 4 rows for row vectors: a point times a matrix. Names and layout are made up (records/names.tsv).
#pragma once
#include <cstddef>
#include <cstdint>

#include "d1/image.h"

namespace d1::engine::gfx {

using Matrix = float[4][4];

// The matrices shaders are given for a view, in one block (00813320 makes it from the view's camera; 00831810 copies it
// into the expressions' View block).
struct ViewMatrices {
    uint8_t unknown_000[3];
    uint8_t depth_down;  // +0x003 depth goes from 1 at the near plane to 0
    uint8_t unknown_004[2];
    uint16_t width, height;  // +0x006 of its target
    uint8_t unknown_00a[6];
    Matrix world_to_camera;  // +0x010
    Matrix camera_to_clip;   // +0x050 the projection as drawn with
    uint8_t unknown_090[0x2d0 - 0x090];
};
static_assert(sizeof(ViewMatrices) == 0x2d0);
static_assert(offsetof(ViewMatrices, camera_to_clip) == 0x50);

struct RenderView {
    int32_t player;  // +0x000
    uint8_t unknown_004[0xc];
    Matrix world_to_camera;  // +0x010
    Matrix projection;       // +0x050
    Matrix early_projection; // +0x090 the one the early (predicted) culling uses
    float eye[4];            // +0x0d0
    uint8_t unknown_0e0[0x20];
    uint8_t volumes[0x2e0];  // +0x100 (what the culling copies besides)
    int32_t motion_blur;     // +0x3e0 1: the picture is blurred along the camera's motion (0089d280, 0089e360)
    uint8_t unknown_3e4[0x5c];
    uint32_t flags;          // +0x440 bit 1: nothing is culled for it
    uint32_t cull_flags;     // +0x444
    uint8_t unknown_448[0xc];
    uint8_t stages[0x8c];    // +0x454
    int32_t kind;            // +0x4e0 2 the first-person weapon, 5 the scene, 6 a shadow map, 7 the interface
    uint8_t unknown_4e4[4];
    const RenderView* distance_view;  // +0x4e8 optional eye used by 00813000
    ViewMatrices matrices;   // +0x4f0
};
static_assert(offsetof(RenderView, eye) == 0xd0);
static_assert(offsetof(RenderView, distance_view) == 0x4e8);
static_assert(offsetof(RenderView, volumes) == 0x100);
static_assert(offsetof(RenderView, motion_blur) == 0x3e0 && offsetof(RenderView, flags) == 0x440);
static_assert(offsetof(RenderView, stages) == 0x454);
static_assert(offsetof(RenderView, kind) == 0x4e0);
static_assert(offsetof(RenderView, matrices) == 0x4f0);
constexpr int32_t kSceneView = 5;

// 00813310: a view's matrices from its camera (nothing without a view).
D1_GAME_ABI void view_matrices_from(ViewMatrices* out, const RenderView* view);
// 00812d70: the view a frame is drawn with, from its camera parameters: its matrices, and what is visible in it. The
// culling began early with a predicted camera; it goes on from there if the view lies inside that.
D1_GAME_ABI void render_view_final(RenderView* view, const uint8_t* renderer, const uint8_t* camera, void* visibility);
// The same, with what `culled_with` makes of the projection for the culling (the enhanced one's; null: nothing).
void render_view_final_with(RenderView* view, const uint8_t* renderer, const uint8_t* camera, void* visibility,
                            void (*culled_with)(const RenderView& view, const uint8_t* renderer, Matrix& projection));

}  // namespace d1::engine::gfx
