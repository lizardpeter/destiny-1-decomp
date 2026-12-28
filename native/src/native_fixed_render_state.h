#pragma once
// A draw's pipeline state (ng::RenderState) from the state the engine's setters keep natively
// (native_fixed_state.h): copied field for field, nothing decoded.
#include "native_fixed_state.h"
#include "render_api.h"

namespace d1 {
inline ng::RenderState to_render_state(uint8_t prim, const NativeFixedState& f) {
    using F = NativeFixedState;
    ng::RenderState r{};
    r.prim = prim;
    r.cull_front = (f.flags & F::CullFront) != 0, r.cull_back = (f.flags & F::CullBack) != 0;
    r.depth_bias = (f.flags & F::DepthBias) != 0;
    r.depth_test = (f.flags & F::DepthTest) != 0, r.depth_write = (f.flags & F::DepthWrite) != 0;
    r.depth_compare = f.depth_compare, r.depth_bounds = (f.flags & F::DepthBounds) != 0;
    r.stencil_test = (f.flags & F::StencilTest) != 0;
    r.front = f.front, r.back = f.back;
    r.stencil_writes = f.stencil_writes;
    r.blend = (f.flags & F::Blend) != 0;
    r.color_src = f.color_src, r.color_dst = f.color_dst, r.color_op = f.color_op;
    r.alpha_src = f.alpha_src, r.alpha_dst = f.alpha_dst, r.alpha_op = f.alpha_op;
    r.write_mask = f.write_mask;
    return r;
}
// the draw's stencil reference, compare mask << 8 and write mask << 16 (ng::Bound::stencil_ref)
inline uint32_t to_stencil_values(const NativeFixedState& f) {
    return f.stencil_ref | uint32_t(f.stencil_compare_mask) << 8 | uint32_t(f.stencil_write_mask) << 16;
}
}  // namespace d1
