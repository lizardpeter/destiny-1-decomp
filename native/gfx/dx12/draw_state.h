#pragma once
// The renderer's draw state (native_fixed_state.h) in Direct3D 12's terms.
#include <d3d12.h>

#include <stdexcept>

#include "../../src/native_fixed_state.h"

namespace d1::dx12 {

constexpr D3D12_COMPARISON_FUNC compare_op(Compare c) {
    switch (c) {
    case Compare::Never: return D3D12_COMPARISON_FUNC_NEVER;
    case Compare::Less: return D3D12_COMPARISON_FUNC_LESS;
    case Compare::Equal: return D3D12_COMPARISON_FUNC_EQUAL;
    case Compare::LessEqual: return D3D12_COMPARISON_FUNC_LESS_EQUAL;
    case Compare::Greater: return D3D12_COMPARISON_FUNC_GREATER;
    case Compare::NotEqual: return D3D12_COMPARISON_FUNC_NOT_EQUAL;
    case Compare::GreaterEqual: return D3D12_COMPARISON_FUNC_GREATER_EQUAL;
    case Compare::AlwaysPass: return D3D12_COMPARISON_FUNC_ALWAYS;
    }
    throw std::invalid_argument("bad compare");
}
constexpr D3D12_STENCIL_OP stencil_op(StencilOp o) {
    switch (o) {
    case StencilOp::Keep: return D3D12_STENCIL_OP_KEEP;
    case StencilOp::Zero: return D3D12_STENCIL_OP_ZERO;
    case StencilOp::Replace: return D3D12_STENCIL_OP_REPLACE;
    case StencilOp::IncrementClamp: return D3D12_STENCIL_OP_INCR_SAT;
    case StencilOp::DecrementClamp: return D3D12_STENCIL_OP_DECR_SAT;
    case StencilOp::Invert: return D3D12_STENCIL_OP_INVERT;
    case StencilOp::IncrementWrap: return D3D12_STENCIL_OP_INCR;
    case StencilOp::DecrementWrap: return D3D12_STENCIL_OP_DECR;
    }
    throw std::invalid_argument("bad stencil op");
}
constexpr D3D12_BLEND blend_factor(BlendFactor f) {
    switch (f) {
    case BlendFactor::Zero: return D3D12_BLEND_ZERO;
    case BlendFactor::One: return D3D12_BLEND_ONE;
    case BlendFactor::SrcColor: return D3D12_BLEND_SRC_COLOR;
    case BlendFactor::InvSrcColor: return D3D12_BLEND_INV_SRC_COLOR;
    case BlendFactor::SrcAlpha: return D3D12_BLEND_SRC_ALPHA;
    case BlendFactor::InvSrcAlpha: return D3D12_BLEND_INV_SRC_ALPHA;
    case BlendFactor::DstAlpha: return D3D12_BLEND_DEST_ALPHA;
    case BlendFactor::InvDstAlpha: return D3D12_BLEND_INV_DEST_ALPHA;
    case BlendFactor::DstColor: return D3D12_BLEND_DEST_COLOR;
    case BlendFactor::InvDstColor: return D3D12_BLEND_INV_DEST_COLOR;
    default: throw std::invalid_argument("unsupported DX12 blend");  // (saturate and constants: no draw is known to use them)
    }
}
constexpr D3D12_BLEND_OP blend_op(BlendOp o) {
    switch (o) {
    case BlendOp::Add: return D3D12_BLEND_OP_ADD;
    case BlendOp::Subtract: return D3D12_BLEND_OP_SUBTRACT;
    case BlendOp::ReverseSubtract: return D3D12_BLEND_OP_REV_SUBTRACT;
    case BlendOp::Min: return D3D12_BLEND_OP_MIN;
    case BlendOp::Max: return D3D12_BLEND_OP_MAX;
    }
    throw std::invalid_argument("bad blend op");
}
inline D3D12_DEPTH_STENCILOP_DESC stencil_face(const StencilFace& f) {
    return {stencil_op(f.fail()), stencil_op(f.depth_fail()), stencil_op(f.pass()), compare_op(f.compare())};
}

}  // namespace d1::dx12
