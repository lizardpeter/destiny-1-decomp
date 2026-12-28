// The render state pipelines leave dynamic, as one command buffer has it set: each value goes to the driver only when it
// differs from the last one.
#pragma once
#include <cstdint>
#include <cstring>

#include "../render_api.h"
#include "vk/vk.h"

namespace d1::nb {

class DynamicState {
public:
    static inline bool has_depth_bounds = false;  // the GPU's (vk::Context::depth_bounds)
    // rs: the state asked for; depth, stencil: whether the pass has such an attachment.
    void set(VkCommandBuffer cmd, ng::RenderState rs, bool depth, bool stencil, bool no_cull) {
        using namespace vk;
        if (no_cull) rs.cull = uint8_t(VK_CULL_MODE_NONE);
        rs.depth_test = depth && rs.depth_test, rs.depth_write = depth && rs.depth_write, rs.stencil_test = stencil && rs.stencil_test;
        rs.depth_bounds = depth && has_depth_bounds && rs.depth_bounds;
        const bool all = !any_;
        any_ = true;
        const auto differs = [&](auto& now, const auto& next) {
            const bool change = all || std::memcmp(&now, &next, sizeof now);
            if (change) now = next;
            return change;
        };
        if (differs(rs_.cull, rs.cull)) vkCmdSetCullMode(cmd, VkCullModeFlags(rs.cull));
        if (differs(rs_.front_face, rs.front_face)) vkCmdSetFrontFace(cmd, VkFrontFace(rs.front_face));
        if (differs(rs_.depth_bias, rs.depth_bias)) vkCmdSetDepthBiasEnable(cmd, rs.depth_bias);
        if (differs(rs_.depth_test, rs.depth_test)) vkCmdSetDepthTestEnable(cmd, rs.depth_test);
        if (differs(rs_.depth_write, rs.depth_write)) vkCmdSetDepthWriteEnable(cmd, rs.depth_write);
        if (differs(rs_.depth_compare, rs.depth_compare)) vkCmdSetDepthCompareOp(cmd, VkCompareOp(rs.depth_compare));
        if (differs(rs_.depth_bounds, rs.depth_bounds)) vkCmdSetDepthBoundsTestEnable(cmd, rs.depth_bounds);
        if (differs(rs_.stencil_test, rs.stencil_test)) vkCmdSetStencilTestEnable(cmd, rs.stencil_test);
        if (!rs.stencil_test && !all) return;  // (the rest is read by the stencil test alone: set when one is on)
        const auto op = [&](VkStencilFaceFlags face, const ng::RenderState::Face& f) {
            vkCmdSetStencilOp(cmd, face, VkStencilOp(f.fail), VkStencilOp(f.pass), VkStencilOp(f.depth_fail), VkCompareOp(f.compare));
        };
        if (differs(rs_.front, rs.front)) op(VK_STENCIL_FACE_FRONT_BIT, rs.front);
        if (differs(rs_.back, rs.back)) op(VK_STENCIL_FACE_BACK_BIT, rs.back);
    }
    // The reference, compare mask << 8, write mask << 16 (ng::Bound::stencil_ref).
    void set_stencil(VkCommandBuffer cmd, uint32_t values) {
        using namespace vk;
        const uint32_t change = any_stencil_ ? stencil_ ^ values : ~0u;
        if (change & 0xFF) vkCmdSetStencilReference(cmd, VK_STENCIL_FACE_FRONT_AND_BACK, values & 0xFF);
        if (change >> 8 & 0xFF) vkCmdSetStencilCompareMask(cmd, VK_STENCIL_FACE_FRONT_AND_BACK, values >> 8 & 0xFF);
        if (change >> 16 & 0xFF) vkCmdSetStencilWriteMask(cmd, VK_STENCIL_FACE_FRONT_AND_BACK, values >> 16 & 0xFF);
        stencil_ = values, any_stencil_ = true;
    }
    // The depth bias' constant and slope parts.
    void set_bias(VkCommandBuffer cmd, float constant, float slope) {
        if (any_bias_ && bias_[0] == constant && bias_[1] == slope) return;
        vk::vkCmdSetDepthBias(cmd, constant, 0.0f, slope);
        bias_[0] = constant, bias_[1] = slope, any_bias_ = true;
    }
    // The depths between which a draw with RenderState::depth_bounds shows.
    void set_depth_bounds(VkCommandBuffer cmd, const float (&range)[2]) {
        if (any_bounds_ && !std::memcmp(bounds_, range, sizeof bounds_)) return;
        vk::vkCmdSetDepthBounds(cmd, range[0], range[1]);
        std::memcpy(bounds_, range, sizeof bounds_), any_bounds_ = true;
    }

private:
    ng::RenderState rs_;
    uint32_t stencil_ = 0;
    float bias_[2] = {}, bounds_[2] = {};
    bool any_ = false, any_stencil_ = false, any_bias_ = false, any_bounds_ = false;
};

}  // namespace d1::nb
