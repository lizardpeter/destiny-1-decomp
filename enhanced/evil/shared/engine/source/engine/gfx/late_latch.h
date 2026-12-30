// The late latch on the engine's side (P0147, docs/late-latch.md): what each shader constant that depends on the scene's
// camera becomes when the camera turns a little further. The camera's view is worked out for five more directions with the
// engine's own functions; a stage whose program reads the view runs for each of them, and the six results give the
// constant as a polynomial of the turn, which the GPU evaluates (native/gfx/backend/camera_latch.h).
#pragma once
#include "engine/gfx/render_view.h"
#include "engine/gfx/shader_constants.h"

namespace d1::engine::gfx::late_latch {

// The view a frame's scene is drawn with, by that frame's renderer. True: it may be turned later, by `most` radians, and is culled that much wider.
bool scene(const RenderView& view, const void* renderer, float& most);
// A projection that sees `most` radians further on every side.
void widen(Matrix& projection, float most);
// Whether this stage's constants depend on a scene's camera that may turn, and then what they become (after the
// program has run for the camera as it is: `values`, which go to `constants`, where the GPU reads them).
void constants(RenderContext* context, const StageProgram* program, const float* values, float* constants);

// The light whose flare this thread draws next: where it is in the world, and the camera it is seen by.
void flare(const Matrix& world_to_camera, const float* point);

}  // namespace d1::engine::gfx::late_latch
