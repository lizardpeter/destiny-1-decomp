// Render passes: begun for the targets the engine bound, their clears, and the engine's flushes.
#include "renderer.h"

namespace d1::ng {

void Renderer::end_pass() {
    if (!rc().in_pass) return;
    q_end();
    vkCmdEndRendering(rc().cmd);
    rc().in_pass = false;
    ++pass_ends;
    rc().pass_ro.clear();
    rc().pass_ro_depth.clear();
    rc().snaps.clear(), rc().pass_live.clear(), rc().pass_written.clear();  // (what the instance's draws read and wrote)
    if (rc().pass_meta >= 0) {
        Sub& tsb = subs[rc().cur];
        vkCmdWriteTimestamp2(rc().cmd, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, tsb.passpool, uint32_t(2 * rc().pass_meta + 1));
        tsb.passes[size_t(rc().pass_meta)].ended = true;
        rc().pass_meta = -1;
    }
    rc().sync.end_pass(rc().cmd);
}

// After what ended passes wrote to them.
void Renderer::to_copy(Image* src, Image* dst) {
    const nb::RenderSync::Use uses[2] = {{src, src ? src->as(VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL) : VK_IMAGE_LAYOUT_UNDEFINED},
                                         {dst, dst ? dst->as(VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL) : VK_IMAGE_LAYOUT_UNDEFINED}};
    attach_orders += rc().sync.order(rc().cmd, uses, 2);
}

// flush_render_targets / resolve_depth: what the named targets' passes rendered becomes readable by
// what follows.
void Renderer::flush_targets(const uint32_t* refs, uint8_t mask) {
    using Ask = nb::RenderSync::Ask;
    nb::RenderSync& sync = rc().sync;
    const nb::Image* now[5];
    uint32_t n = 0;
    for (int i = 0; i < 5; ++i) {
        if (!(mask >> i & 1)) continue;
        const Image* x = image_of_ref(refs[i]);  // (the flush names each target by fill)
        if (!x) { ++flush_no_image; continue; }
        switch (sync.flush(x)) {
        case Ask::nothing: ++flush_clean; break;
        case Ask::at_pass_end: ++flush_at_pass_end; break;
        case Ask::now: now[n++] = x; break;
        }
    }
    if (!n) return;
    if (rc().in_pass) ++flush_split_pass, end_pass();
    sync.make_readable(rc().cmd, now, n);
    flush_now += n;
}

uint32_t Renderer::run_writes(const Bound& dr) {
    DrawState& b = rc().dstate;  // (the same for the draws of a state)
    if (b.writes_state == dr.state && b.writes_stencil == dr.stencil_ref) return b.writes;
    uint32_t w = 0;
    const RenderState& rs = render_state_of(dr.state);
    for (int i = 0; i < 8; ++i)
        if (rs.write_mask >> (4 * i) & 0xF) w |= 1u << i;
    if (rs.depth_write) w |= 1u << 8;  // (z write; conservatively even without the z test)
    if (rs.stencil_test && rs.stencil_writes && (dr.stencil_ref >> 16 & 0xFF))  // written unless every op keeps or nothing is writable
        w |= 1u << 9;
    b.writes_state = dr.state, b.writes_stencil = dr.stencil_ref;
    return b.writes = w;
}

// The render pass of a list's targets, gone on with if it is the open one. True when it started with the clear: one of the
// whole of its targets is how they are loaded (for a GPU nearly free, and what lets it keep them compressed).
bool Renderer::begin_pass(const ListRecording& L, const PassClear* clear) {
    const uint64_t key = L.key();
    if (rc().in_pass && key == rc().pass_key) return false;
    Image* const* const colors = L.colors;
    Image* const depth = L.depth;
    end_pass();
    flush_uploads();
    // (attachments this instance's draws only sample: read_attachments)
    rc().pass_ro.clear();
    rc().pass_ro_depth.clear();
    rc().pass_ro.swap(rc().ro_next), rc().pass_ro_depth.swap(rc().ro_depth_next);
    rc().ro_next.clear();
    rc().ro_depth_next.clear();
    auto read_only = [&](Image* x) { return std::find(rc().pass_ro.begin(), rc().pass_ro.end(), x) != rc().pass_ro.end(); };
    const bool depth_read_only = depth && (read_only(depth) ||
        std::find(rc().pass_ro_depth.begin(), rc().pass_ro_depth.end(), depth) != rc().pass_ro_depth.end());
    nb::RenderSync::Use use[9]{};
    VkRenderingAttachmentInfo ca[8]{};
    uint32_t n = 0, w = UINT32_MAX, h = UINT32_MAX;
    for (uint32_t i = 0; i < 8; ++i) {
        ca[i] = {VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
        if (colors[i]) {
            n = i + 1;
            use[i] = {colors[i], read_only(colors[i]) ? colors[i]->rest : colors[i]->rendered()};
            // (one its draws only sample has another layout for it: the pass goes without, dynamicRenderingUnusedAttachments)
            if (!read_only(colors[i]) || colors[i]->rest == VK_IMAGE_LAYOUT_GENERAL) ca[i].imageView = images.attachment_view(*colors[i], L.slice(i));
            ca[i].imageLayout = use[i].layout;
            ca[i].loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
            ca[i].storeOp = read_only(colors[i]) ? VK_ATTACHMENT_STORE_OP_NONE : VK_ATTACHMENT_STORE_OP_STORE;
            w = std::min(w, colors[i]->w), h = std::min(h, colors[i]->h);
        }
        rc().pass_color[i] = colors[i];
    }
    VkRenderingAttachmentInfo da{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
    VkRenderingAttachmentInfo sa{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};  // (the same view: its stencil aspect)
    if (depth) {
        da.imageView = images.attachment_view(*depth);
        use[8] = {depth, read_only(depth) ? depth->rest : depth_read_only ? depth->as(VK_IMAGE_LAYOUT_DEPTH_READ_ONLY_STENCIL_ATTACHMENT_OPTIMAL) : depth->rendered()};
        da.imageLayout = use[8].layout;
        da.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
        sa = da;
        da.storeOp = depth_read_only ? VK_ATTACHMENT_STORE_OP_NONE : VK_ATTACHMENT_STORE_OP_STORE;
        sa.storeOp = read_only(depth) ? VK_ATTACHMENT_STORE_OP_NONE : VK_ATTACHMENT_STORE_OP_STORE;
        w = std::min(w, depth->w), h = std::min(h, depth->h);
    }
    if (w == UINT32_MAX) w = h = 1;
    if (clear && (!rc().pass_ro.empty() || !rc().pass_ro_depth.empty() || clear->vp[0] > 0 || clear->vp[1] > 0 ||
                  (clear->vp[2] > 0 && uint32_t(clear->vp[2]) < w) || (clear->vp[3] > 0 && uint32_t(clear->vp[3]) < h)))
        clear = nullptr;
    if (clear) {
        for (uint32_t i = 0; i < 4; ++i)
            if (clear->mask >> (2 + i) & 1) {
                ca[i].loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
                use[i].discard = colors[i] && !colors[i]->is3d;  // (one slice of a layered one)
                std::memcpy(ca[i].clearValue.color.float32, clear->v.color, 16);
            }
        da.clearValue.depthStencil = sa.clearValue.depthStencil = {clear->v.depth, clear->v.stencil};
        if (clear->mask & 0x40) da.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
        if ((clear->mask & 0x80) && clear->v.stencil_write_mask == 0xFF) sa.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
        use[8].discard = depth && da.loadOp == VK_ATTACHMENT_LOAD_OP_CLEAR && (!depth->stencil || sa.loadOp == VK_ATTACHMENT_LOAD_OP_CLEAR);
    }
    attach_orders += rc().sync.order(rc().cmd, use, 9);  // (after what ended passes wrote to them)
    VkRenderingInfo ri{VK_STRUCTURE_TYPE_RENDERING_INFO};
    ri.renderArea = {{0, 0}, {w, h}};
    ri.layerCount = 1;
    ri.colorAttachmentCount = n;
    ri.pColorAttachments = ca;
    ri.pDepthAttachment = depth ? &da : nullptr;
    ri.pStencilAttachment = depth && depth->stencil ? &sa : nullptr;
    rc().pass_meta = -1;
    if (Sub& tsb = subs[rc().cur]; tsb.passpool && tsb.passes.size() < kPassTimings) {
        Sub::PassMeta m;
        m.w = w, m.h = h, m.ncolor = n, m.depth = depth != nullptr;
        for (uint32_t i = 0; i < 8; ++i)
            if (colors[i]) { m.f0 = colors[i]->format; break; }
        rc().pass_meta = int32_t(tsb.passes.size());
        tsb.passes.push_back(m);
        vkCmdWriteTimestamp2(rc().cmd, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, tsb.passpool, uint32_t(2 * rc().pass_meta));
    }
    vkCmdBeginRendering(rc().cmd, &ri);
    rc().in_pass = true;
    rc().ia_set = VK_NULL_HANDLE;
    {
        const nb::Image* att[nb::RenderSync::kAttachments];
        uint32_t ro = 0;
        for (int i = 0; i < 9; ++i) att[i] = i < 8 ? colors[i] : depth, ro |= uint32_t(att[i] && read_only(i < 8 ? colors[i] : depth)) << i;
        rc().sync.begin_pass(att, ro);
    }
    q_begin();
    rc().pass_key = key, rc().pass_w = w, rc().pass_h = h;
    return clear != nullptr;
}

// The clear itself, inside the pass of its targets (done: which began with it).
void Renderer::clear_into(const Bound& dr, uint32_t mask, const NativeClearValues& v, Image* const* colors, Image* depth, bool done) {
    VkClearAttachment att[6];
    uint32_t n = 0;
    for (uint32_t i = 0; i < 4; ++i)
        if ((mask >> (2 + i) & 1) && colors[i]) {
            att[n] = {VK_IMAGE_ASPECT_COLOR_BIT, i, {}};
            std::memcpy(att[n].clearValue.color.float32, v.color, 16);
            ++n;
        }
    VkImageAspectFlags da = 0;
    if ((mask & 0x40) && depth) da |= VK_IMAGE_ASPECT_DEPTH_BIT;
    const uint32_t stencil_wm = v.stencil_write_mask;
    const bool masked_stencil = (mask & 0x80) && depth && depth->stencil && stencil_wm != 0xFF;
    if ((mask & 0x80) && depth && depth->stencil && !masked_stencil) da |= VK_IMAGE_ASPECT_STENCIL_BIT;
    if (da) {
        att[n] = {da, 0, {}};
        att[n].clearValue.depthStencil = {v.depth, v.stencil};
        ++n;
    }
    if (!n && !masked_stencil) return;
    int32_t x = std::max(0, dr.vp[0]), y = std::max(0, dr.vp[1]);
    uint32_t w = dr.vp[2] > 0 ? uint32_t(dr.vp[2]) : rc().pass_w, h = dr.vp[3] > 0 ? uint32_t(dr.vp[3]) : rc().pass_h;
    w = std::min(w, rc().pass_w - std::min<uint32_t>(rc().pass_w, uint32_t(x)));
    h = std::min(h, rc().pass_h - std::min<uint32_t>(rc().pass_h, uint32_t(y)));
    if (!w || !h) return;
    for(unsigned i=0;i<4;++i)
        if(mask>>(2+i)&1)pass_wrote(colors[i],3);
    const uint8_t aspects=uint8_t((da&VK_IMAGE_ASPECT_DEPTH_BIT?1:0)|
        ((da&VK_IMAGE_ASPECT_STENCIL_BIT)||(masked_stencil&&stencil_wm)?2:0));
    pass_wrote(depth,aspects);
    // An explicit clear changes the starting contents for following draws.
    rc().snaps.clear();
    VkClearRect r{{{x, y}, {w, h}}, 0, 1};
    if (n && !done) vkCmdClearAttachments(rc().cmd, n, att, 1, &r);
    if (masked_stencil && stencil_wm) masked_stencil_clear(depth, v.stencil, stencil_wm, r.rect);
    ++st.clears;
}

// Inside the current pass: stencil = (stencil & ~write_mask) | (value & write_mask) over rect.
void Renderer::masked_stencil_clear(Image* depth, uint32_t value, uint32_t write_mask, const VkRect2D& rect) {
    static const uint32_t kVs[] = {
#include "backend/fullscreen_vs.inc"
    };
    if (!fullscreen_vs) {
        VkShaderModuleCreateInfo smi{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
        smi.codeSize = sizeof kVs;
        smi.pCode = kVs;
        vkCreateShaderModule(ctx.device, &smi, nullptr, &fullscreen_vs);
        VkPipelineLayoutCreateInfo pli{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
        vkCreatePipelineLayout(ctx.device, &pli, nullptr, &empty_layout);
    }
    VkFormat cfmt[8]{};
    uint32_t ncolor = 0;
    for (uint32_t i = 0; i < 8; ++i)
        if (rc().pass_color[i]) cfmt[i] = rc().pass_color[i]->format, ncolor = i + 1;
    uint64_t key = depth->format;
    for (uint32_t i = 0; i < ncolor; ++i) key = mix(key, cfmt[i] + 1);
    VkPipeline& pipe = stencil_clear_pipes[key];
    if (!pipe) {
        VkPipelineShaderStageCreateInfo stage{VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO};
        stage.stage = VK_SHADER_STAGE_VERTEX_BIT;
        stage.module = fullscreen_vs;
        stage.pName = "main";
        VkPipelineVertexInputStateCreateInfo vi{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
        VkPipelineInputAssemblyStateCreateInfo ia{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
        ia.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
        VkPipelineViewportStateCreateInfo vp{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
        vp.viewportCount = vp.scissorCount = 1;
        VkPipelineRasterizationStateCreateInfo rs{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
        rs.polygonMode = VK_POLYGON_MODE_FILL;
        rs.cullMode = VK_CULL_MODE_NONE;
        rs.lineWidth = 1.0f;
        VkPipelineMultisampleStateCreateInfo ms{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
        ms.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
        VkPipelineDepthStencilStateCreateInfo ds{VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO};
        ds.stencilTestEnable = VK_TRUE;
        ds.front = {VK_STENCIL_OP_REPLACE, VK_STENCIL_OP_REPLACE, VK_STENCIL_OP_REPLACE, VK_COMPARE_OP_ALWAYS, 0xFF, 0xFF, 0};
        ds.back = ds.front;
        VkPipelineColorBlendAttachmentState cb[8]{};
        VkPipelineColorBlendStateCreateInfo cbs{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
        cbs.attachmentCount = ncolor;
        cbs.pAttachments = cb;
        const VkDynamicState dyn[] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR, VK_DYNAMIC_STATE_STENCIL_REFERENCE,
                                      VK_DYNAMIC_STATE_STENCIL_WRITE_MASK};
        VkPipelineDynamicStateCreateInfo dy{VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
        dy.dynamicStateCount = 4;
        dy.pDynamicStates = dyn;
        VkPipelineRenderingCreateInfo rci{VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO};
        rci.colorAttachmentCount = ncolor;
        rci.pColorAttachmentFormats = cfmt;
        rci.depthAttachmentFormat = depth->format;
        rci.stencilAttachmentFormat = depth->format;
        VkGraphicsPipelineCreateInfo gci{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO, &rci};
        gci.stageCount = 1;
        gci.pStages = &stage;
        gci.pVertexInputState = &vi;
        gci.pInputAssemblyState = &ia;
        gci.pViewportState = &vp;
        gci.pRasterizationState = &rs;
        gci.pMultisampleState = &ms;
        gci.pDepthStencilState = &ds;
        gci.pColorBlendState = &cbs;
        gci.pDynamicState = &dy;
        gci.layout = pipe_layout;
        if (vkCreateGraphicsPipelines(ctx.device, pcache, 1, &gci, nullptr, &pipe) != VK_SUCCESS) pipe = VK_NULL_HANDLE;
    }
    if (!pipe) return;
    rc().dstate.valid = false;  // (its own pipeline and dynamic state)
    vkCmdBindPipeline(rc().cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipe);
    const VkViewport v{0, 0, float(rc().pass_w), float(rc().pass_h), 0, 1};
    vkCmdSetViewport(rc().cmd, 0, 1, &v);
    vkCmdSetScissor(rc().cmd, 0, 1, &rect);
    vkCmdSetStencilReference(rc().cmd, VK_STENCIL_FACE_FRONT_AND_BACK, value & 0xFF);
    vkCmdSetStencilWriteMask(rc().cmd, VK_STENCIL_FACE_FRONT_AND_BACK, write_mask);
    vkCmdDraw(rc().cmd, 3, 1, 0, 0);
}

}  // namespace d1::ng
