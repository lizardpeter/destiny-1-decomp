// Pipelines: found or built for a draw, on compile threads ahead of it where possible, and kept on disk.
#include "renderer.h"

namespace d1::ng {

void Renderer::load_pipeline_specs() {
    if (!opt.pipeline_cache) return;
    const std::string path = std::string(opt.pipeline_cache) + ".specs.v8";
    FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return;
    std::fseek(f, 0, SEEK_END);
    const long n = std::ftell(f);
    std::fseek(f, 0, SEEK_SET);
    if (n > 0 && (size_t(n) % sizeof(DiskPipeSpec)) == 0) {
        const size_t cnt = size_t(n) / sizeof(DiskPipeSpec);
        pipe_specs.resize(cnt);
        if (std::fread(pipe_specs.data(), sizeof(DiskPipeSpec), cnt, f) == cnt) {
            spec_warmed.assign(cnt, 0);
            for (size_t i = 0; i < pipe_specs.size(); ++i) {
                const auto& sp = pipe_specs[i];
                pipe_spec_hashes.insert(hash_bytes(&sp, sizeof sp));
                warm_specs_by_shader[mix(sp.vs_hash, true)].push_back(i);
                if (sp.ps_hash) warm_specs_by_shader[mix(sp.ps_hash, false)].push_back(i);
            }
            log("native renderer: loaded %zu persistent pipeline specs from %s", cnt, path.c_str());
        } else {
            pipe_specs.clear();
        }
    }
    std::fclose(f);
}

uint32_t topology_of(uint32_t prim, VkPrimitiveTopology& t) {
    switch (prim) {
    case 1: t = VK_PRIMITIVE_TOPOLOGY_POINT_LIST; return 1;
    case 2: t = VK_PRIMITIVE_TOPOLOGY_LINE_LIST; return 1;
    case 3: t = VK_PRIMITIVE_TOPOLOGY_LINE_STRIP; return 1;
    case 4: t = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST; return 1;
    case 5: t = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_FAN; return 1;
    case 6: t = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP; return 1;
    case 0x11: t = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST; return 3;  // rect list: geometry shader
    case 0x13: t = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST; return 2;  // quad list: indices rebuilt
    default: return 0;
    }
}

// Memoized: a draw's pipeline depends only on its shaders, primitive, render state, vertex
// formats (dr.vb_sig), target formats and its pre-resolved 4-bit per-slot (TexDim, tex_kind)
// signatures (dr.tex_sig[0..1]). Because dr.tex_sig already incorporates resolved render-target
// dimensions and integer kinds, pipe_key is invariant across render-target rebinds.
uint64_t Renderer::pipe_key(const Bound& dr,uint64_t color_signature,uint64_t depth_signature) const {
    // Mask dr.tex_sig[0..1] to the active texture slots actually sampled by dr.vs and dr.ps,
    // and exclude dr.tex_mask[0..1] so leftover textures in unused device slots never cause misses.
    uint64_t k = mix(mix(shader_object_key(dr.vs, true, dr.shader_res[0]),
                         shader_object_key(dr.ps, false, dr.shader_res[1])), uint64_t(dr.prim));
    k = mix(mix(k, dr.state), dr.vb_sig);
    const uint64_t tsig0 = dr.tex_sig[0] & shader_tex_mask64(dr.vs, true, dr.shader_res[0]);
    const uint64_t tsig1 = dr.ps ? (dr.tex_sig[1] & shader_tex_mask64(dr.ps, false, dr.shader_res[1])) : 0;
    k = mix(mix(k, tsig0), tsig1);
    return mix(mix(k,color_signature),depth_signature);
}

void Renderer::memo_put(uint64_t k, Pipeline* p) {  // (memo_m held)
    const size_t mask = pipe_memo.size() - 1;
    for (size_t pr = 0; pr < 4; ++pr) {
        PipeMemo& e = pipe_memo[(k + pr) & mask];
        if (!e.p || e.key == k || pr == 3) { e = {k, 1, p}; break; }
    }
}

// The draw needs it now: build it here unless a compile thread already is, then wait for that.
// A draw is never skipped for a pipeline that can be built (a skipped pass leaves its targets stale).
bool Renderer::pipeline_now(Pipeline* p) {
    if (p->ready()) return true;
    if (!p->claimed.exchange(true, std::memory_order_acq_rel)) {
        auto j = std::static_pointer_cast<PipelineJob>(p->job);
        ++st.waiting_pipeline;
        build_pipeline(*j);
    } else {
        p->status.wait(Pipeline::Pending, std::memory_order_acquire);
    }
    return p->ready();
}

// A pipeline's create call and what it points at, owned by the job.
struct Renderer::PipelineJob {
    Pipeline* p = nullptr;
    VkPipelineShaderStageCreateInfo stages[3]{};
    uint32_t nstages = 0;
    std::vector<VkVertexInputBindingDescription> vbind;
    std::vector<VkVertexInputAttributeDescription> vattr;
    VkPipelineVertexInputStateCreateInfo vi{};
    VkPipelineInputAssemblyStateCreateInfo ia{};
    VkPipelineViewportStateCreateInfo vp{};
    VkPipelineRasterizationStateCreateInfo rs{};
    VkPipelineMultisampleStateCreateInfo ms{};
    VkPipelineDepthStencilStateCreateInfo ds{};
    VkPipelineColorBlendAttachmentState cb[8]{};
    VkPipelineColorBlendStateCreateInfo cbs{};
    VkDynamicState dyn[6]{};
    VkPipelineDynamicStateCreateInfo dy{};
    VkFormat cfmt[8]{};
    VkPipelineRenderingCreateInfo rci{};
    VkGraphicsPipelineCreateInfo gci{};
    DiskPipeSpec spec{};
    const uint8_t* vs_obj = nullptr;
    const uint8_t* ps_obj = nullptr;
    const Shader* vs_shader = nullptr;
    const Shader* ps_shader = nullptr;
    uint32_t prim = 0, ncolor = 0;
    VkPipeline libs[4]{};   // vertex input, pre-rasterization, fragment shader, fragment output
    bool optimise = false;  // the second pass: the link-time-optimised pipeline from the same libraries
};

Pipeline* Renderer::pipeline_resolve(const Bound& dr, Image* const* colors, Image* depth) {
    gcn::TexDim dims[2][16];
    uint8_t kinds[2][16] = {};
    for (int s = 0; s < 2; ++s)
        for (int i = 0; i < 16; ++i) {
            const uint8_t dk = dr.tex_dk[s][i];
            if (dr.tex_mask[s] >> i & 1) {
                dims[s][i] = gcn::TexDim(dk & 3);
                kinds[s][i] = (dk >> 2) & 3;
                if (kinds[s][i] == 3) dims[s][i] = gcn::TexDim::Tex2D, kinds[s][i] = uint8_t(3 + (dk & 3));  // (a local read)
            } else {
                dims[s][i] = gcn::TexDim::Tex2D;
                kinds[s][i] = 0;
            }
        }
    Shader* vs = shader(dr, true, dims[0], kinds[0]);
    uint32_t uin = 0, sin = 0;
    for (const auto& a : vs->res.attribs)
        if (a.dfmt == 0xFF && a.location < 32) {
            const uint32_t nf = dr.vb[a.vb_slot & 15].nfmt;
            if (nf == 4) uin |= 1u << a.location;
            if (nf == 5) sin |= 1u << a.location;
        }
    uint32_t scl = 0;
    for (const auto& a : vs->res.attribs) {
        if (a.location >= 32) continue;
        const VertexStream& v = dr.vb[a.vb_slot & 15];
        const uint32_t df = a.dfmt == 0xFF ? v.dfmt : a.dfmt, nf = a.dfmt == 0xFF ? v.nfmt : a.nfmt;
        bool su, ss;
        vertex_format_here(df, nf, su, ss);
        if (su) uin |= 1u << a.location, scl |= 1u << a.location;
        if (ss) sin |= 1u << a.location, scl |= 1u << a.location;
    }
    if (uin | sin | scl) vs = shader(dr, true, dims[0], kinds[0], uin, sin, scl);
    Shader* ps = dr.ps ? shader(dr, false, dims[1], kinds[1]) : nullptr;  // no pixel shader: depth-only
    if (!vs->ok || (ps && !ps->ok)) return nullptr;
    const RenderState& st8 = render_state_of(dr.state);
    VkPrimitiveTopology topo;
    if (!topology_of(dr.prim, topo)) return nullptr;
    // key
    // Rect lists and quad lists both lower to triangle-list topology but have
    // different geometry shader / index expansion contracts. Key the guest primitive.
    uint64_t key = mix(mix(uint64_t(vs), uint64_t(ps)), dr.prim);
    for (const auto& a : vs->res.attribs) {
        const VertexStream& v = dr.vb[a.vb_slot & 15];
        key = mix(key, v.stride | uint64_t(v.nfmt | v.dfmt << 3) << 16 | uint64_t(a.index_vgpr) << 24);
    }
    key = mix(key, dr.state);
    for (int i = 0; i < 8; ++i) key = mix(key, colors[i] ? colors[i]->format : 0);
    key = mix(key, depth ? depth->format : 0);
    auto it = pipelines.find(key);
    if (it != pipelines.end()) return it->second.get();  // ready, compiling or failed: the caller checks

    auto p = std::make_unique<Pipeline>();
    p->vs = vs, p->ps = ps, p->read_shaders();

    VkPipelineShaderStageCreateInfo stages[3]{{VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO},
                                              {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO},
                                              {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO}};
    stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT, stages[0].module = vs->module, stages[0].pName = "main";
    uint32_t nstages = 1;
    if (ps) {
        stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT, stages[1].module = ps->module, stages[1].pName = "main";
        nstages = 2;
    }
    if (dr.prim == 0x11) {
        if (!vs->rect_gs) {
            const auto words = gcn::rect_list_gs(vs->res.param_exports);
            VkShaderModuleCreateInfo mci{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
            mci.codeSize = words.size() * 4;
            mci.pCode = words.data();
            vkCreateShaderModule(ctx.device, &mci, nullptr, &vs->rect_gs);
        }
        stages[nstages].stage = VK_SHADER_STAGE_GEOMETRY_BIT, stages[nstages].module = vs->rect_gs;
        stages[nstages].pName = "main";
        ++nstages;
    }

    std::vector<VkVertexInputBindingDescription> vbind;
    std::vector<VkVertexInputAttributeDescription> vattr;
    for (const auto& a : vs->res.attribs) {
        const VertexStream& v = dr.vb[a.vb_slot & 15];
        const uint32_t stride = v.stride;
        uint32_t dfmt = a.dfmt, nfmt = a.nfmt;
        if (dfmt == 0xFF) dfmt = v.dfmt, nfmt = v.nfmt;
        bool su, ss;
        const VkFormat f = vertex_format_here(dfmt, nfmt, su, ss);
        if (std::none_of(vbind.begin(), vbind.end(), [&](auto& x) { return x.binding == a.vb_slot; }))
            vbind.push_back({a.vb_slot, stride, a.index_vgpr == 0 ? VK_VERTEX_INPUT_RATE_VERTEX : VK_VERTEX_INPUT_RATE_INSTANCE});
        vattr.push_back({a.location, a.vb_slot, f, a.offset});
    }
    VkPipelineVertexInputStateCreateInfo vi{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
    vi.vertexBindingDescriptionCount = uint32_t(vbind.size());
    vi.pVertexBindingDescriptions = vbind.data();
    vi.vertexAttributeDescriptionCount = uint32_t(vattr.size());
    vi.pVertexAttributeDescriptions = vattr.data();
    VkPipelineInputAssemblyStateCreateInfo ia{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
    ia.topology = topo;
    // strips are cut with the reset index (0xFFFF / 0xFFFFFFFF), as the engine sets up
    // VGT_MULTI_PRIM_IB_RESET_EN: without it the cut is drawn as a vertex far away (streaks)
    ia.primitiveRestartEnable = topo == VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP || topo == VK_PRIMITIVE_TOPOLOGY_LINE_STRIP ||
                                topo == VK_PRIMITIVE_TOPOLOGY_TRIANGLE_FAN;
    VkPipelineViewportStateCreateInfo vp{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
    vp.viewportCount = vp.scissorCount = 1;
    VkPipelineRasterizationStateCreateInfo rs{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
    rs.polygonMode = VK_POLYGON_MODE_FILL;
    rs.cullMode = opt.no_cull ? VK_CULL_MODE_NONE : vk::cull_mode(st8.cull_front, st8.cull_back);
    rs.frontFace = vk::kFrontFace;
    rs.depthBiasEnable = st8.depth_bias;
    rs.lineWidth = 1.0f;
    VkPipelineMultisampleStateCreateInfo ms{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
    ms.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
    VkPipelineDepthStencilStateCreateInfo ds{VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO};
    if (depth) {
        ds.depthTestEnable = st8.depth_test;
        ds.depthWriteEnable = st8.depth_write;
        ds.depthCompareOp = vk::compare_op(st8.depth_compare);
        ds.stencilTestEnable = depth->stencil && st8.stencil_test;
        auto face = [](const StencilFace& f) {
            VkStencilOpState s{};
            s.failOp = vk::stencil_op(f.fail()), s.passOp = vk::stencil_op(f.pass()), s.depthFailOp = vk::stencil_op(f.depth_fail());
            s.compareOp = vk::compare_op(f.compare());
            s.compareMask = s.writeMask = 0xFF;
            return s;
        };
        ds.front = face(st8.front), ds.back = face(st8.back);
    }
    VkPipelineColorBlendAttachmentState cb[8]{};
    VkFormat cfmt[8]{};
    uint32_t ncolor = 0;
    for (uint32_t i = 0; i < 8; ++i) {
        if (colors[i]) ncolor = i + 1;
        cfmt[i] = colors[i] ? colors[i]->format : VK_FORMAT_UNDEFINED;
        auto& a = cb[i];
        a.colorWriteMask = (st8.write_mask >> (4 * i)) & 0xF;
        if (i < 4 && st8.blend && colors[i] && !is_int_format(colors[i]->format) &&
            (format_props(colors[i]->format).optimalTilingFeatures & VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BLEND_BIT)) {
            a.blendEnable = VK_TRUE;
            a.srcColorBlendFactor = vk::blend_factor(st8.color_src), a.dstColorBlendFactor = vk::blend_factor(st8.color_dst);
            a.colorBlendOp = vk::blend_op(st8.color_op);
            a.srcAlphaBlendFactor = vk::blend_factor(st8.alpha_src), a.dstAlphaBlendFactor = vk::blend_factor(st8.alpha_dst);
            a.alphaBlendOp = vk::blend_op(st8.alpha_op);
        }
    }
    VkPipelineColorBlendStateCreateInfo cbs{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
    cbs.attachmentCount = ncolor;
    cbs.pAttachments = cb;
    const VkDynamicState dyn[] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR, VK_DYNAMIC_STATE_STENCIL_REFERENCE,
                                  VK_DYNAMIC_STATE_STENCIL_COMPARE_MASK, VK_DYNAMIC_STATE_STENCIL_WRITE_MASK,
                                  VK_DYNAMIC_STATE_DEPTH_BIAS};
    VkPipelineDynamicStateCreateInfo dy{VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
    dy.dynamicStateCount = 6;
    dy.pDynamicStates = dyn;
    VkPipelineRenderingCreateInfo rci{VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO};
    rci.colorAttachmentCount = ncolor;
    rci.pColorAttachmentFormats = cfmt;
    rci.depthAttachmentFormat = depth ? depth->format : VK_FORMAT_UNDEFINED;
    rci.stencilAttachmentFormat = depth && depth->stencil ? depth->format : VK_FORMAT_UNDEFINED;
    VkGraphicsPipelineCreateInfo gci{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO, &rci};
    gci.stageCount = nstages;
    gci.pStages = stages;
    gci.pVertexInputState = &vi;
    gci.pInputAssemblyState = &ia;
    gci.pViewportState = &vp;
    gci.pRasterizationState = &rs;
    gci.pMultisampleState = &ms;
    gci.pDepthStencilState = &ds;
    gci.pColorBlendState = &cbs;
    gci.pDynamicState = &dy;
    gci.layout = pipe_layout;

    // The spec this pipeline is remembered by (warmed at load on later runs), recorded once it builds.
    DiskPipeSpec sp{};
    sp.vs_hash = shader_code_hash(dr.vs, true, dr.shader_res[0]);
    sp.ps_hash = dr.ps ? shader_code_hash(dr.ps, false, dr.shader_res[1]) : 0;
    sp.tex_sig[0] = dr.tex_sig[0] & shader_tex_mask64(dr.vs, true, dr.shader_res[0]);
    sp.tex_sig[1] = dr.ps ? (dr.tex_sig[1] & shader_tex_mask64(dr.ps, false, dr.shader_res[1])) : 0;
    sp.vb_sig = dr.vb_sig;
    for (int i = 0; i < 16; ++i) {
        sp.vb_stride[i] = uint16_t(dr.vb[i].stride);
        sp.vb_format[i] = uint8_t(dr.vb[i].dfmt | dr.vb[i].nfmt << 4);
    }
    sp.state = st8;
    for (int i = 0; i < 8; ++i) sp.color_fmt[i] = uint16_t(colors[i] ? colors[i]->format : 0);
    sp.depth_fmt = uint16_t(depth ? depth->format : 0);
    sp.depth_stencil = uint8_t(depth && depth->stencil ? 1 : 0);
    for (int s = 0; s < 2; ++s) {
        const uint64_t m64 = s ? (dr.ps ? shader_tex_mask64(dr.ps, false, dr.shader_res[1]) : 0) : shader_tex_mask64(dr.vs, true, dr.shader_res[0]);
        for (int i = 0; i < 16; ++i)
            sp.tex_dk[s][i] = ((m64 >> (i * 4)) & 0xF) ? dr.tex_dk[s][i] : 0;
    }

    // Everything the create call reads, copied into the job: it may run on a compile thread.
    auto job = std::make_shared<PipelineJob>();
    job->p = p.get();
    std::copy(stages, stages + nstages, job->stages);
    job->nstages = nstages;
    job->vbind = std::move(vbind);
    job->vattr = std::move(vattr);
    job->vi = vi, job->ia = ia, job->vp = vp, job->rs = rs, job->ms = ms, job->ds = ds, job->cbs = cbs, job->rci = rci;
    std::copy(cb, cb + 8, job->cb);
    std::copy(cfmt, cfmt + 8, job->cfmt);
    std::copy(dyn, dyn + 6, job->dyn);
    job->gci = gci;
    job->spec = sp;
    job->vs_obj = dr.vs, job->ps_obj = dr.ps, job->prim = dr.prim, job->ncolor = ncolor;
    job->vs_shader = vs, job->ps_shader = ps;
    ++st.pipelines;
    Pipeline* out = p.get();
    out->job = job;
    pipelines[key] = std::move(p);
    {
        std::lock_guard lk(compile_m);
        compile_queue.push_back(std::move(job));
        compiles_queued.fetch_add(1, std::memory_order_relaxed);
    }
    compile_cv.notify_one();
    return out;
}

void Renderer::start_compile_threads() {
    const unsigned hw = std::max(2u, std::thread::hardware_concurrency());
    const unsigned n = std::clamp(hw / 4, 1u, 4u);
    for (unsigned i = 0; i < n; ++i) {
        compile_threads.emplace_back([this] { compile_thread(); });
        compile_threads.back().detach();  // (they live as long as the device)
    }
    log("native renderer: %u pipeline compile threads", n);
}

void Renderer::compile_thread() {
    for (;;) {
        std::shared_ptr<PipelineJob> j;
        {
            std::unique_lock lk(compile_m);
            compile_cv.wait(lk, [&] { return !compile_queue.empty(); });
            j = std::move(compile_queue.front());
            compile_queue.pop_front();
        }
        if (!j->optimise && j->p->claimed.exchange(true, std::memory_order_acq_rel)) continue;  // a draw built it (and counted it)
        build_pipeline(*j);
    }
}

VkPipeline Renderer::library(uint64_t key, const std::function<VkPipeline()>& make) {
    Lib* l;
    {
        std::lock_guard lk(libs_m);
        auto& e = libs[key];
        if (!e) e = std::make_unique<Lib>();
        l = e.get();
    }
    std::lock_guard lk(l->m);
    if (!l->done) {
        const auto t0 = std::chrono::steady_clock::now();
        l->p = make();
        t_libs += uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - t0).count());
        ++libs_built;
        l->done = true;
    }
    return l->p;
}

// The shader parts depend on their shader only (all their other state is dynamic or fixed), so they can be
// built before any draw uses them (precompile_shader).
VkPipeline Renderer::vertex_library(VkShaderModule vs, VkShaderModule gs) {
    return library(mix(mix(0x5052, uint64_t(vs)), uint64_t(gs)), [&] {
        static const VkDynamicState d[] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR, VK_DYNAMIC_STATE_DEPTH_BIAS,
                                           VK_DYNAMIC_STATE_CULL_MODE, VK_DYNAMIC_STATE_FRONT_FACE, VK_DYNAMIC_STATE_DEPTH_BIAS_ENABLE};
        VkPipelineDynamicStateCreateInfo dy{VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
        dy.dynamicStateCount = 6, dy.pDynamicStates = d;
        VkPipelineShaderStageCreateInfo st2[2]{{VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO},
                                               {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO}};
        st2[0].stage = VK_SHADER_STAGE_VERTEX_BIT, st2[0].module = vs, st2[0].pName = "main";
        uint32_t n = 1;
        if (gs) st2[1].stage = VK_SHADER_STAGE_GEOMETRY_BIT, st2[1].module = gs, st2[1].pName = "main", n = 2;
        VkPipelineViewportStateCreateInfo vp{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
        vp.viewportCount = vp.scissorCount = 1;
        VkPipelineRasterizationStateCreateInfo rs{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
        rs.polygonMode = VK_POLYGON_MODE_FILL;
        rs.lineWidth = 1.0f;
        VkGraphicsPipelineLibraryCreateInfoEXT li{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_LIBRARY_CREATE_INFO_EXT};
        li.flags = VK_GRAPHICS_PIPELINE_LIBRARY_PRE_RASTERIZATION_SHADERS_BIT_EXT;
        VkGraphicsPipelineCreateInfo g{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO, &li};
        g.flags = VK_PIPELINE_CREATE_LIBRARY_BIT_KHR | VK_PIPELINE_CREATE_RETAIN_LINK_TIME_OPTIMIZATION_INFO_BIT_EXT;
        g.layout = pipe_layout;
        g.stageCount = n, g.pStages = st2;
        g.pViewportState = &vp, g.pRasterizationState = &rs, g.pDynamicState = &dy;
        VkPipeline p = VK_NULL_HANDLE;
        return vkCreateGraphicsPipelines(ctx.device, pcache, 1, &g, nullptr, &p) == VK_SUCCESS ? p : VkPipeline(VK_NULL_HANDLE);
    });
}

VkPipeline Renderer::fragment_library(VkShaderModule ps) {
    return library(mix(0x4653, uint64_t(ps)), [&] {
        static const VkDynamicState d[] = {VK_DYNAMIC_STATE_STENCIL_REFERENCE, VK_DYNAMIC_STATE_STENCIL_COMPARE_MASK,
                                           VK_DYNAMIC_STATE_STENCIL_WRITE_MASK, VK_DYNAMIC_STATE_DEPTH_TEST_ENABLE,
                                           VK_DYNAMIC_STATE_DEPTH_WRITE_ENABLE, VK_DYNAMIC_STATE_DEPTH_COMPARE_OP,
                                           VK_DYNAMIC_STATE_STENCIL_TEST_ENABLE, VK_DYNAMIC_STATE_STENCIL_OP,
                                           VK_DYNAMIC_STATE_DEPTH_BOUNDS_TEST_ENABLE, VK_DYNAMIC_STATE_DEPTH_BOUNDS};
        VkPipelineDynamicStateCreateInfo dy{VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
        dy.dynamicStateCount = 10, dy.pDynamicStates = d;
        VkPipelineShaderStageCreateInfo stg{VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO};
        stg.stage = VK_SHADER_STAGE_FRAGMENT_BIT, stg.module = ps, stg.pName = "main";
        VkPipelineDepthStencilStateCreateInfo ds{VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO};
        VkPipelineMultisampleStateCreateInfo ms{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
        ms.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
        VkGraphicsPipelineLibraryCreateInfoEXT li{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_LIBRARY_CREATE_INFO_EXT};
        li.flags = VK_GRAPHICS_PIPELINE_LIBRARY_FRAGMENT_SHADER_BIT_EXT;
        VkGraphicsPipelineCreateInfo g{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO, &li};
        g.flags = VK_PIPELINE_CREATE_LIBRARY_BIT_KHR | VK_PIPELINE_CREATE_RETAIN_LINK_TIME_OPTIMIZATION_INFO_BIT_EXT;
        g.layout = pipe_layout;
        if (ps) g.stageCount = 1, g.pStages = &stg;
        g.pDepthStencilState = &ds, g.pMultisampleState = &ms, g.pDynamicState = &dy;
        VkPipeline p = VK_NULL_HANDLE;
        return vkCreateGraphicsPipelines(ctx.device, pcache, 1, &g, nullptr, &p) == VK_SUCCESS ? p : VkPipeline(VK_NULL_HANDLE);
    });
}

// The four parts of a pipeline, each a library keyed by only what it depends on, linked into the pipeline.
// Render state other than blending is dynamic (set per draw), so it does not create parts.
VkResult Renderer::link_pipeline(PipelineJob& j, VkPipeline& out) {
    auto lib_ci = [&](VkGraphicsPipelineLibraryFlagsEXT part, VkGraphicsPipelineLibraryCreateInfoEXT& li,
                      VkGraphicsPipelineCreateInfo& g, const void* next) {
        li = {VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_LIBRARY_CREATE_INFO_EXT};
        li.pNext = next;
        li.flags = part;
        g = {VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
        g.pNext = &li;
        g.flags = VK_PIPELINE_CREATE_LIBRARY_BIT_KHR | VK_PIPELINE_CREATE_RETAIN_LINK_TIME_OPTIMIZATION_INFO_BIT_EXT;
        g.layout = pipe_layout;
    };
    auto create = [&](const VkGraphicsPipelineCreateInfo& g) {
        VkPipeline p = VK_NULL_HANDLE;
        if (vkCreateGraphicsPipelines(ctx.device, pcache, 1, &g, nullptr, &p) != VK_SUCCESS) return VkPipeline(VK_NULL_HANDLE);
        return p;
    };
    if (!j.libs[0]) {  // vertex input: bindings, attributes, topology
        uint64_t k = mix(0x5649, hash_bytes(j.vbind.data(), j.vbind.size() * sizeof(j.vbind[0])));
        k = mix(mix(k, hash_bytes(j.vattr.data(), j.vattr.size() * sizeof(j.vattr[0]))), uint64_t(j.ia.topology) << 1 | j.ia.primitiveRestartEnable);
        j.libs[0] = library(k, [&] {
            VkGraphicsPipelineLibraryCreateInfoEXT li;
            VkGraphicsPipelineCreateInfo g;
            lib_ci(VK_GRAPHICS_PIPELINE_LIBRARY_VERTEX_INPUT_INTERFACE_BIT_EXT, li, g, nullptr);
            g.pVertexInputState = &j.vi;
            g.pInputAssemblyState = &j.ia;
            return create(g);
        });
    }
    if (!j.libs[1]) {  // pre-rasterization: the vertex shader (and the rect-list geometry shader)
        const VkShaderModule gs = j.nstages > 1 && j.stages[j.nstages - 1].stage == VK_SHADER_STAGE_GEOMETRY_BIT ? j.stages[j.nstages - 1].module : VK_NULL_HANDLE;
        j.libs[1] = vertex_library(j.stages[0].module, gs);
    }
    if (!j.libs[2]) {  // fragment shader (none for depth-only draws)
        const bool has_ps = j.nstages > 1 && j.stages[1].stage == VK_SHADER_STAGE_FRAGMENT_BIT;
        j.libs[2] = fragment_library(has_ps ? j.stages[1].module : VK_NULL_HANDLE);
    }
    if (!j.libs[3]) {  // fragment output: target formats and blending
        uint64_t k = mix(0x464F, hash_bytes(j.cfmt, sizeof j.cfmt));
        k = mix(mix(k, hash_bytes(j.cb, sizeof(j.cb[0]) * j.cbs.attachmentCount)), uint64_t(j.rci.depthAttachmentFormat) << 32 | j.rci.stencilAttachmentFormat);
        k = mix(k, j.rci.colorAttachmentCount);
        j.libs[3] = library(k, [&] {
            VkGraphicsPipelineLibraryCreateInfoEXT li;
            VkGraphicsPipelineCreateInfo g;
            lib_ci(VK_GRAPHICS_PIPELINE_LIBRARY_FRAGMENT_OUTPUT_INTERFACE_BIT_EXT, li, g, &j.rci);
            g.pColorBlendState = &j.cbs;
            g.pMultisampleState = &j.ms;
            return create(g);
        });
    }
    for (VkPipeline l : j.libs)
        if (!l) return VK_ERROR_INITIALIZATION_FAILED;
    VkPipelineLibraryCreateInfoKHR lk{VK_STRUCTURE_TYPE_PIPELINE_LIBRARY_CREATE_INFO_KHR};
    lk.libraryCount = 4, lk.pLibraries = j.libs;
    VkGraphicsPipelineCreateInfo g{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO, &lk};
    g.flags = j.optimise ? VK_PIPELINE_CREATE_LINK_TIME_OPTIMIZATION_BIT_EXT : 0;
    g.layout = pipe_layout;
    const auto t0 = std::chrono::steady_clock::now();
    const VkResult r = vkCreateGraphicsPipelines(ctx.device, pcache, 1, &g, nullptr, &out);
    const uint64_t ns = uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - t0).count());
    if (j.optimise) ++optimised, t_optimise += ns;
    else ++links, t_link += ns;
    return r;
}

void Renderer::build_pipeline(PipelineJob& jr) {
    PipelineJob* const j = &jr;
    {
        // re-point the create call at the job's own copies
        j->vi.pVertexBindingDescriptions = j->vbind.data();
        j->vi.vertexBindingDescriptionCount = uint32_t(j->vbind.size());
        j->vi.pVertexAttributeDescriptions = j->vattr.data();
        j->vi.vertexAttributeDescriptionCount = uint32_t(j->vattr.size());
        j->cbs.pAttachments = j->cb;
        j->dy = VkPipelineDynamicStateCreateInfo{VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
        j->dy.dynamicStateCount = 6;
        j->dy.pDynamicStates = j->dyn;
        j->rci.pColorAttachmentFormats = j->cfmt;
        j->gci.pNext = &j->rci;
        j->gci.stageCount = j->nstages;
        j->gci.pStages = j->stages;
        j->gci.pVertexInputState = &j->vi;
        j->gci.pInputAssemblyState = &j->ia;
        j->gci.pViewportState = &j->vp;
        j->gci.pRasterizationState = &j->rs;
        j->gci.pMultisampleState = &j->ms;
        j->gci.pDepthStencilState = &j->ds;
        j->gci.pColorBlendState = &j->cbs;
        j->gci.pDynamicState = &j->dy;
        VkPipeline pipe = VK_NULL_HANDLE;
        const auto build0 = std::chrono::steady_clock::now();
        const VkResult r = link_pipeline(*j, pipe);
        st.t_pipeline_build += uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - build0).count());
        if (j->optimise) {  // the optimised build replaces the fast-linked pipeline (or is dropped on failure)
            if (r == VK_SUCCESS) j->p->pipeline.store(pipe, std::memory_order_release);
            return;
        }
        if (r != VK_SUCCESS) {
            static std::atomic<int> logged{0};
            if (logged++ < 20)
                log("native renderer: pipeline creation failed (%d): vs %p ps %p prim %u, %u vertex inputs, %u colour targets",
                    int(r), (const void*)j->vs_obj, (const void*)j->ps_obj, j->prim, uint32_t(j->vattr.size()), j->ncolor);
            if (const char* dir = std::getenv("D1_NG_DUMP_FAILED")) {  // the SPIR-V, for spirv-val
                char path[512];
                for (int k = 0; k < 2; ++k) {
                    const Shader* sh = k ? j->ps_shader : j->vs_shader;
                    if (!sh) continue;
                    std::snprintf(path, sizeof path, "%s/%s_%p.spv", dir, k ? "ps" : "vs", (const void*)(k ? j->ps_obj : j->vs_obj));
                    if (FILE* f = std::fopen(path, "wb")) {
                        std::fwrite(sh->res.spirv.data(), 4, sh->res.spirv.size(), f);
                        std::fclose(f);
                    }
                }
            }
            j->p->status.store(Pipeline::Failed, std::memory_order_release), j->p->status.notify_all();
        } else {
            j->p->linked.store(pipe, std::memory_order_release);
            j->p->pipeline.store(pipe, std::memory_order_release);
            j->p->status.store(Pipeline::Ready, std::memory_order_release), j->p->status.notify_all();
            {  // then the optimised one, in the background (lowest priority: the end of the queue)
                auto opt_job = std::make_shared<PipelineJob>(*j);
                opt_job->optimise = true;
                std::lock_guard qk(compile_m);
                compile_queue.push_back(std::move(opt_job));
            }
            compile_cv.notify_one();
            std::lock_guard lk(pipe_m);  // remember the spec for the next run's warm-up
            pipelines_built.fetch_add(1, std::memory_order_relaxed);
            const uint64_t sh = hash_bytes(&j->spec, sizeof j->spec);
            if (pipe_spec_hashes.insert(sh).second) {
                pipe_specs.push_back(j->spec);
                spec_warmed.push_back(1);
            }
        }
        compiles_queued.fetch_sub(1, std::memory_order_relaxed);
    }
}

// Written next to the game's data whenever enough new pipelines were built (the process ends
// without a shutdown path, so there is no "on exit").
void Renderer::save_pipeline_cache() {
    const uint64_t saving_pipelines = pipelines_built.load(std::memory_order_relaxed);
    if (!opt.pipeline_cache || !pcache || pcache_writing.load()) return;
    pcache_saved_precompiled = precompiled.load();
    auto specs = std::make_shared<std::vector<DiskPipeSpec>>(pipe_specs);
    auto made = std::make_shared<nb::ShaderLibrary::Writer>(shader_library);
    made->swap(shaders_made);
    pcache_saved_pipelines = saving_pipelines;
    pcache_writing = true;
    // (on a thread of its own: no frame waits for the driver's copy of its cache, hundreds of MB, or the disk)
    std::thread([this, specs, made, path = std::string(opt.pipeline_cache)] {
        made->flush();
        size_t n = 0;
        std::vector<char> data;
        if (vkGetPipelineCacheData(ctx.device, pcache, &n, nullptr) == VK_SUCCESS) data.resize(n);
        if (n && vkGetPipelineCacheData(ctx.device, pcache, &n, data.data()) != VK_SUCCESS) n = 0;
        const std::string tmp = path + ".tmp";
        if (FILE* f = n ? std::fopen(tmp.c_str(), "wb") : nullptr) {
            const bool ok = std::fwrite(data.data(), 1, n, f) == n;
            std::fclose(f);
            if (ok) std::remove(path.c_str()), std::rename(tmp.c_str(), path.c_str());
        }
        if (!specs->empty()) {
            const std::string sp_path = path + ".specs.v8", sp_tmp = sp_path + ".tmp";
            if (FILE* sf = std::fopen(sp_tmp.c_str(), "wb")) {
                const bool sok = std::fwrite(specs->data(), sizeof(DiskPipeSpec), specs->size(), sf) == specs->size();
                std::fclose(sf);
                if (sok) std::remove(sp_path.c_str()), std::rename(sp_tmp.c_str(), sp_path.c_str());
            }
        }
        pcache_writing = false;
    }).detach();
}

}  // namespace d1::ng
