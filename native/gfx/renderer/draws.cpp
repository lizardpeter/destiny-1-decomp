// A draw: its material's textures and samplers, the state that changed, and the draw command.
#include "renderer.h"

namespace d1::ng {

// A draw's pipeline: from the memo, else resolved here (shaders come from the shader cache).
inline Pipeline* Renderer::draw_pipeline(const Bound& dr, Image* const* colors, Image* depth, uint64_t k) {
    const size_t mask = pipe_memo.size() - 1;
    {
        std::lock_guard lk(memo_m);
        for (size_t pr = 0; pr < 4; ++pr) {
            PipeMemo& e = pipe_memo[(k + pr) & mask];
            if (e.key == k && e.p) return ++st.memo_hits, e.p;
            if (!e.p) break;
        }
        ++st.memo_misses;
    }
    std::lock_guard lk(pipe_m);
    Pipeline* p = pipeline_resolve(dr, colors, depth);
    if (p) {
        const uint64_t k2 = pipe_key(dr, colors, depth);  // (after translation published the slot masks)
        std::lock_guard mk(memo_m);
        memo_put(k, p);
        if (k2 != k) memo_put(k2, p);
    }
    return p;
}

// The setters' state on the list's command buffer: vertex streams, index buffer, constant buffers, the texture and
// sampler indices (push constants), the dynamic fixed-function state and the viewport. Each setter works its part
// out into the context's state at its call and marks it due (recording_bind); the draw that reads it binds what is
// due, once, so state set again before a draw, or that no shader bound reads, is never a command. What the command
// buffer already has is not sent again. The pipeline (made of the shaders, the streams' formats, the textures'
// kinds, the fixed state, the draw's primitive and the pass's formats) is bound first: it says what is read.
inline void Renderer::emit(ListRecording& L, const Bound& d) {
    Recorder& R = L.R;
    DrawState& b = R.dstate;
    const VkCommandBuffer cmd = R.cmd;
    const uint64_t t0 = L.run.clock();
    // (a pipeline is given all it reads: the set of its constants names no others, B0366)
    const bool fresh = b.cb_pipe != b.pipe;
    if (fresh) b.cb_pipe = b.pipe, b.dyn_key = ~0ull, b.dynamic = {}, b.vp = {}, b.sc = {}, b.ib = VK_NULL_HANDLE, b.words_set = false;
    const uint32_t cbs = b.due_cb & b.p->cb_read;
    const unsigned what = b.due | (fresh ? kBindAll : cbs ? kBindConstants : 0u);
    b.due = 0, b.due_cb &= ~cbs;
    ++L.run.binds;
    if (what & kBindStreams) {
        // each declaration element: its stream's native buffer, at the element's offset (a stream with none,
        // inline vertices or a null stream's zeros, is bound by the draw that reads it)
        VkBuffer vb[16];
        VkDeviceSize off[16], size[16];
        uint32_t m = 0;
        for (uint32_t i = 0; i < 16; ++i) {
            if (!(b.due_vb >> i & 1)) continue;
            const VertexStream& v = d.vb[i];
            if (!v.stride || !(d.ready >> i & 1) || v.offset >= v.buffer.size) continue;
            vb[i] = VkBuffer(v.buffer.buffer), off[i] = v.buffer.at + v.offset;
            size[i] = std::min<uint64_t>(uint64_t(std::max(v.records, 1u)) * v.stride, v.buffer.size - v.offset);
            m |= 1u << i;
        }
        bool changed = fresh || (m & ~b.vmask);
        for (uint32_t c = m; c; c &= c - 1) {
            const uint32_t k = __builtin_ctz(c);
            changed |= b.vb[k] != vb[k] || b.voff[k] != off[k] || b.vsize[k] != size[k];
            b.vb[k] = vb[k], b.voff[k] = off[k], b.vsize[k] = size[k];
            if (lt_on) lt_ref(vb[k], off[k]);
        }
        b.vmask = (b.vmask & ~b.due_vb) | m, b.due_vb = 0;
        if (changed) b.bind_streams(cmd);
    }
    if ((what & kBindIndex) && (d.ready >> 16 & 1)) {
        const VkBuffer ib = VkBuffer(d.index.buffer.buffer);
        const VkDeviceSize io = d.index.buffer.at;
        const VkIndexType t = d.index.wide ? VK_INDEX_TYPE_UINT32 : VK_INDEX_TYPE_UINT16;
        if (b.ib != ib || b.ioff != io || b.itype != t) {
            vkCmdBindIndexBuffer(cmd, ib, io, t), b.ib = ib, b.ioff = io, b.itype = t;
            if (lt_on) lt_ref(ib, io);
        }
    }
    if (what & kBindConstants) {
        // uniform buffers in a set of their own (set 1): each the range bound of the game's own
        // constant memory, read in place (the engine allocates constants in kConstChunk chunks and nothing it
        // binds lies past its chunk; ctx_alloc aligns them for uniform buffers); none bound reads zeros
        const VkDescriptorSet set = subs[R.cur].constant_sets.take(constant_sets);
        VkDescriptorBufferInfo bi[32];
        VkWriteDescriptorSet w[32];
        uint32_t n = 0;
        for (uint32_t sm = b.p->cb_read; sm; sm &= sm - 1) {
            const uint32_t i = __builtin_ctz(sm);
            const Bound::Cb& c = d.cb[i >> 4][i & 15];
            const uint32_t size = std::min<uint32_t>(std::max(16u, (c.size + 15) & ~15u), gcn::kConstBufferBytes);
            bi[n] = {cb_zero.buf, 0, size};
            if (c.addr >= 0x10000) {
                const uint64_t src = constant_memory.offset(c.addr, size), chunk_end = (src | (kConstChunk - 1)) + 1;
                if (src == UINT64_MAX) {
                    if (cmem_outside++ < 8)
                        log("native renderer: BLOCKER: constant buffer %#llx (%u bytes) is outside the game's constant memory",
                            (unsigned long long)c.addr, c.size);
                } else if (src & (cb_alignment() - 1)) {
                    if (cmem_misaligned++ < 8)
                        log("native renderer: BLOCKER: constant buffer %#llx is bound off the GPU's uniform-buffer alignment",
                            (unsigned long long)c.addr);
                } else {
                    bi[n] = {constant_memory.buffer(), src, std::min<uint64_t>(size, chunk_end - src)};
                }
            }
            w[n] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
            w[n].dstSet = set, w[n].dstBinding = i, w[n].descriptorCount = 1;
            w[n].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, w[n].pBufferInfo = &bi[n];
            ++n;
        }
        vkUpdateDescriptorSets(ctx.device, set ? n : 0, w, 0, nullptr);
        if (set) vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipe_layout, gcn::kConstBufferSet, 1, &set, 0, nullptr);
    }
    if (what & kBindTextures) {
        // per slot: the texture's bindless view | its sampler << 16, the sampler forced to nearest filtering
        // when a texture it reads (as the bound pipeline's shader pairs them) cannot be filtered
        // (only the words the pipeline's shaders read: another's are worked out when it is bound)
        bool changed = !b.words_set;
        for (uint32_t m = b.words_set ? b.p->words_read : ~0u; m; m &= m - 1) {
            const uint32_t k = __builtin_ctz(m), s = k >> 4, i = k & 15;
            const uint32_t nearest = b.p->sampler_textures[k] & d.tex_mask[s] & ~d.tex_filter_mask[s];
            const uint32_t word = d.tex_view[s][i] | uint32_t(nearest ? d.smp_near[s][i] : d.smp_lin[s][i]) << 16;
            changed |= word != b.slot_words[k], b.slot_words[k] = word;
        }
        b.words_set = true;
        if (changed) vkCmdPushConstants(cmd, pipe_layout, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof b.slot_words, b.slot_words);
    }
    if (what & kBindFixed) {
        // the render state pipelines leave dynamic (VK_EXT_graphics_pipeline_library parts), for the pass's depth target
        if (const uint64_t k = uint64_t(d.state) << 2 | (L.depth ? 1 : 0) | (L.depth && L.depth->stencil ? 2 : 0); b.dyn_key != k) {
            b.dynamic.set(cmd, render_state_of(d.state), L.depth != nullptr, L.depth && L.depth->stencil, opt.no_cull);
            b.dyn_key = k;
        }
        b.dynamic.set_stencil(cmd, d.stencil_ref);
        b.dynamic.set_bias(cmd, d.poly_offset, d.poly_scale);
        b.dynamic.set_depth_bounds(cmd, d.depth_bounds);
    }
    if (what & kBindViewport) {  // (in the pass's extent: a zero size is the whole pass)
        const uint32_t pw = R.pass_w, ph = R.pass_h;
        VkViewport vp{};
        vp.x = float(d.vp[0]), vp.width = float(d.vp[2] > 0 ? d.vp[2] : int32_t(pw));
        vp.y = float(d.vp[1] + (d.vp[3] > 0 ? d.vp[3] : int32_t(ph)));
        vp.height = -float(d.vp[3] > 0 ? d.vp[3] : int32_t(ph));
        const float range = d.zfar - d.znear;
        const float zmin = range != 0 ? d.znear / range : 0.0f, zmax = range != 0 ? zmin + d.zk / range : 1.0f;
        vp.minDepth = std::clamp(zmin, 0.0f, 1.0f), vp.maxDepth = std::clamp(zmax, 0.0f, 1.0f);
        if (std::memcmp(&b.vp, &vp, sizeof vp) != 0) vkCmdSetViewport(cmd, 0, 1, &vp), b.vp = vp;
        const int32_t sx = std::max(0, d.vp[0]), sy = std::max(0, d.vp[1]);
        const VkRect2D sc{{sx, sy},
                          {std::min<uint32_t>(pw - std::min<uint32_t>(pw, sx), uint32_t(std::max(1.0f, vp.width))),
                           std::min<uint32_t>(ph - std::min<uint32_t>(ph, sy), uint32_t(std::max(1.0f, -vp.height)))}};
        if (std::memcmp(&b.sc, &sc, sizeof sc) != 0) vkCmdSetScissor(cmd, 0, 1, &sc), b.sc = sc;
    }
    L.run.t_set += L.run.since(t0);
}

// A draw call: its pipeline when a setter changed what it is made of, the state due (emit), the streams it reads
// that hold no engine buffer (inline vertices, a null stream's zeros) and a quad list's index buffer, then the
// draw command.
inline bool Renderer::draw_call(ListRecording& L, const Bound& d, const DrawCall& call) {
    Recorder& R = L.R;
    Rec& r = L.run;
    DrawState& b = R.dstate;
    const VkCommandBuffer cmd = R.cmd;
    auto skip = [&](const char* why) {
        std::lock_guard<std::mutex> lk(skip_m);
        this->skip(why);
        return false;
    };
    auto unowned = [&](const char* what, uint64_t object) {
        if (__atomic_fetch_add(&st.geo_unowned, 1, __ATOMIC_RELAXED) < 8)
            log("native renderer: BLOCKER: %s of the buffer object %#llx has no native buffer to read (caller %#llx)", what,
                (unsigned long long)object, (unsigned long long)call.caller);
        return skip("geometry with no native buffer");
    };
    if (!d.vs || uint64_t(d.vs) < 0x10000 || (d.ps && uint64_t(d.ps) < 0x10000)) return skip("no shader");
    if (!L.depth && std::none_of(L.colors, L.colors + 8, [](Image* x) { return x != nullptr; })) return skip("no target");
    if (!b.valid) {  // (a new command buffer: nothing is bound, every word of the push constants too)
        b = DrawState{}, b.valid = true, b.due = kBindAll & ~kBindConstants, b.due_vb = 0xFFFF, b.due_cb = ~0u;
    }
    uint64_t t0 = r.clock();
    if (b.pipe_dirty || b.prim != d.prim || !b.p || b.state != d.state || b.vb_sig != d.vb_sig || b.tex_sig[0] != d.tex_sig[0] ||
        b.tex_sig[1] != d.tex_sig[1]) {
        struct TlMemo { uint64_t key = 0; Pipeline* p = nullptr; };
        static thread_local std::unique_ptr<TlMemo[]> tlm;
        if (!tlm) tlm = std::make_unique<TlMemo[]>(8192);
        const uint64_t k = pipe_key(d, L.color_sig, L.depth_sig);
        TlMemo& e = tlm[k & 8191];
        Pipeline* p = e.key == k ? e.p : nullptr;
        if (p) ++r.memo_tl;
        else if ((p = draw_pipeline(d, L.colors, L.depth, k))) e = {k, p};
        if (!p || !pipeline_now(p)) return b.p = nullptr, skip("pipeline");  // (failed to build)
        if (const VkPipeline pp = p->pipeline.load(std::memory_order_acquire); b.pipe != pp)
            vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pp), b.pipe = pp;
        b.p = p, b.prim = d.prim, b.pipe_dirty = false, b.state = d.state, b.vb_sig = d.vb_sig;
        b.tex_sig[0] = d.tex_sig[0], b.tex_sig[1] = d.tex_sig[1];
        b.due |= kBindTextures;  // (the samplers' filtering follows the pipeline's shaders)
        r.t_pipe += r.since(t0);
    }
    emit(L, d);
    t0 = r.clock();
    const Pipeline* const p = b.p;
    bool own = false;  // (a stream of the draw's own)
    for (uint32_t m = p->vertex_slots & (call.inline_data ? ~0u : ~b.vmask); m; m &= m - 1) {
        const uint32_t slot = __builtin_ctz(m);
        const VertexStream& v = d.vb[slot];
        uint64_t size, off;
        if (call.inline_data) {  // (the call's own vertices)
            if (v.offset >= call.inline_bytes) return skip("inline vertex offset");
            size = std::min<uint64_t>(uint64_t(std::max(v.records, 1u)) * v.stride, call.inline_bytes - v.offset);
            if ((off = rec_ring(r, std::max<uint64_t>(size, 16), 256)) == UINT64_MAX) return skip("ring full");
            std::memcpy(ring.map + off, call.inline_data + v.offset, size);
            if (size < 16) std::memset(ring.map + off + size, 0, 16 - size);
            r.bytes_vtx += size;
        } else if (v.buffer.object) {
            return unowned("a vertex stream", v.buffer.object);
        } else {  // (a null stream reads zeros, as the console's does)
            size = std::max<uint64_t>(v.stride ? v.stride : 16, 16);
            if ((off = rec_ring(r, size, 16)) == UINT64_MAX) return skip("ring full");
            std::memset(ring.map + off, 0, size);
        }
        b.vb[slot] = ring.buf, b.voff[slot] = off, b.vsize[slot] = std::max<uint64_t>(size, 16), b.vmask |= 1u << slot, own = true;
    }
    if (own) b.bind_streams(cmd);
    // indices: the bound index buffer's own; a quad list without one (draw_quads) through the fixed quad index
    // buffer (quad q: vertices 4q, 4q+1, 4q+2, 4q, 4q+2, 4q+3), from its first vertex
    uint32_t count = call.count, first_index = 0;
    int32_t vertex_offset = 0;
    bool indexed = call.indexed;
    if (indexed && count) {
        if (uint64_t(call.first) + count > d.index.count) __atomic_fetch_add(&st.why_ib_range, 1, __ATOMIC_RELAXED);
        if (uint64_t(call.first) + count > d.index.count || !(d.ready >> 16 & 1)) return unowned("an index range", d.index.buffer.object);
        if (d.prim == 0x13) return unowned("an indexed quad list", d.index.buffer.object);  // (none measured: draw_quads draws no index buffer)
        first_index = call.first;
    } else if (d.prim == 0x13) {
        if (count / 4 > kQuadIndexQuads) return skip("quad list longer than the quad index buffer");
        if (b.ib != quad_ib.buf || b.ioff || b.itype != VK_INDEX_TYPE_UINT32)
            vkCmdBindIndexBuffer(cmd, quad_ib.buf, 0, VK_INDEX_TYPE_UINT32), b.ib = quad_ib.buf, b.ioff = 0, b.itype = VK_INDEX_TYPE_UINT32;
        b.due |= kBindIndex;  // (the context's own again, for the next draw that has one)
        count = count / 4 * 6, indexed = true, vertex_offset = int32_t(call.first);
    }
    if (!count) return true;
    {  // a local read: the pass's colour attachments as input attachments, and the
       // earlier draws' writes made visible to this draw's reads of its own pixel (a framebuffer-local dependency)
        bool local = false;
        for (uint32_t m = d.active_tex_mask[1]; m && !local; m &= m - 1) local = (d.tex_dk[1][__builtin_ctz(m)] >> 2 & 3) == 3;
        if (local) {
            const VkDescriptorSet set = input_attachment_set(L);
            if (!set) return skip("no input-attachment descriptor set");
            vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipe_layout, gcn::kInputAttachmentSet, 1, &set, 0, nullptr);
            VkMemoryBarrier2 mb{VK_STRUCTURE_TYPE_MEMORY_BARRIER_2, nullptr, VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                                VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
                                VK_ACCESS_2_INPUT_ATTACHMENT_READ_BIT};
            VkDependencyInfo di{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
            di.dependencyFlags = VK_DEPENDENCY_BY_REGION_BIT;
            di.memoryBarrierCount = 1, di.pMemoryBarriers = &mb;
            vkCmdPipelineBarrier2(cmd, &di);
        }
    }
    R.sync.drew();
    // The attachments this draw is the pass's first to write: a snapshot of one is no longer its contents, and a
    // later draw that reads one in place must begin the pass again (read_attachments).
    if (const uint32_t w = run_writes(d) & ~L.written) {
        L.written |= w;
        for (int i = 0; i < 8; ++i) pass_wrote(L.colors[i], w >> i & 1 ? 3 : 0);
        pass_wrote(L.depth, uint8_t(w >> 8 & 3));
    }
    const bool predicated = R.pred_cur >= 0 && ctx.conditional_rendering && pred_buf.buf;
    if (predicated) {
        VkConditionalRenderingBeginInfoEXT cr{VK_STRUCTURE_TYPE_CONDITIONAL_RENDERING_BEGIN_INFO_EXT};
        cr.buffer = pred_buf.buf;
        cr.offset = uint64_t(R.pred_cur) * 4;
        cr.flags = R.pred_invert ? VK_CONDITIONAL_RENDERING_INVERTED_BIT_EXT : 0;
        vkCmdBeginConditionalRenderingEXT(cmd, &cr);
        ++r.predicated;
    }
    if (indexed) vkCmdDrawIndexed(cmd, count, std::max(1u, call.instances), first_index, vertex_offset, 0);
    else vkCmdDraw(cmd, count, std::max(1u, call.instances), call.first, 0);
    if (predicated) vkCmdEndConditionalRenderingEXT(cmd);
    ++r.draws;
    if (R.pass_meta >= 0 && R.cur != UINT32_MAX) {
        Sub::PassMeta& m = subs[R.cur].passes[size_t(R.pass_meta)];
        ++m.draws;
        m.branchy += p->branchy;
    }
    r.t_cmd += r.since(t0);
    return true;
}

// Engine thread, at the setter: everything about the bound material that does not depend on render
// targets bound later. Unregistered textures (render targets, CPU-written dynamic textures) are left
// to the recording pass, which knows the targets.
// slots: the slots to work out again (textures: bit stage * 16 + slot, all when a shader's identity changed;
// vertices: the declaration's elements).
void Renderer::resolve_material(Bound& d, unsigned parts, uint32_t slots) {
    if (parts & kMaterialTextures) {
        const uint64_t vk = engine_shader_key(d.vs, true), pk = engine_shader_key(d.ps, false);
        if (vk != d.shader_res[0] || pk != d.shader_res[1]) d.shader_res[0] = vk, d.shader_res[1] = pk, slots = ~0u;
        for (int s = 0; s < 2; ++s) {
            const uint16_t want = uint16_t(slots >> (s * 16));
            if (!want) continue;
            const uint16_t used = shader_slots(shader_tex_mask64(s ? d.ps : d.vs, s == 0, d.shader_res[s]));
            d.active_tex_mask[s] = uint16_t((d.active_tex_mask[s] & ~want) | (d.tex_mask[s] & used & want));
            d.native_tex_ready[s] &= uint16_t(~want), d.tex_filter_mask[s] &= uint16_t(~want);
            for (uint32_t m = want; m; m &= m - 1) {
                const uint32_t i = __builtin_ctz(m);
                const uint16_t b1 = uint16_t(1u << i);
                d.tex_sig[s] &= ~(0xFull << (i * 4));
                if (!(d.active_tex_mask[s] & b1)) { d.tex_view[s][i] = 0; continue; }  // (nothing bound: the placeholder)
                if (const uint32_t id = d.tex_native[s][i]) {  // (an engine texture: its current view)
                    const NativeTexture* e = id < kMaxEngineTextures ? ntex[id].load(std::memory_order_acquire) : nullptr;
                    const uint64_t v = e ? e->view.load(std::memory_order_acquire) : 0;
                    d.native_tex_ready[s] |= b1;
                    d.tex_view[s][i] = uint32_t(v);
                    d.tex_dk[s][i] = uint8_t(v >> 32);
                    if (v >> 40 & 1) d.tex_filter_mask[s] |= b1;
                } else if (const uint32_t ref = d.tex_ref[s][i]; ref != nb::kNoFill) {
                    // a render target: the view its fill was made with (none yet: nothing to read)
                    const uint32_t rv = d.tex_rtv[s][i], sv = d.tex_target[s][i] ? nb::sampled(ref & 0xFF, ref >> 8 & 0xFFF) : 0;
                    if (!sv) ++rec_unready;
                    d.tex_view[s][i] = sv ? uint16_t(sv) : 0;  // (else the placeholder's slot, 0)
                    d.tex_dk[s][i] = uint8_t(sv ? (sv >> 16 & 3) | (sv >> 18 & 3) << 2 : uint32_t(tex_dim(nb::view_type(rv))) & 3);
                    if (!sv || (sv >> 20 & 1)) d.tex_filter_mask[s] |= b1;
                } else {
                    d.tex_view[s][i] = 0;
                    d.tex_dk[s][i] = uint8_t(gcn::TexDim::Tex2D);
                    d.tex_filter_mask[s] |= b1;
                    if (unnamed_samples++ < 8)
                        log("native renderer: BLOCKER: a texture slot names neither an engine texture nor a render target's fill: the placeholder");
                }
                d.tex_sig[s] |= uint64_t(d.tex_dk[s][i] & 0xF) << (i * 4);
            }
        }
    }
    // Vertex and index buffers: where the native buffer each names is.
    if (parts & kMaterialIndex) {
        d.ready &= 0xFFFFu;
        if (native_buffer(d.index.buffer)) d.ready |= 1u << 16;
    }
    if (parts & kMaterialVertices) {
        d.ready &= ~(slots & 0xFFFFu);
        const BufferUse* last = nullptr;  // (elements of one stream share its buffer: looked up once)
        for (uint32_t m = slots & 0xFFFFu; m; m &= m - 1) {
            const uint32_t slot = __builtin_ctz(m);
            VertexStream& v = d.vb[slot];
            if (!v.buffer.object) continue;
            if (last && last->object == v.buffer.object && last->ref == v.buffer.ref) v.buffer.buffer = last->buffer, v.buffer.at = last->at, d.ready |= 1u << slot;
            else if (native_buffer(v.buffer)) last = &v.buffer, d.ready |= 1u << slot;
        }
    }
    if (parts & kMaterialFormats) {  // (the streams' strides and formats: part of a pipeline's key)
        uint64_t sig = 0;
        for (const VertexStream& v : d.vb) sig = mix(sig, uint64_t(v.stride) | uint64_t(v.dfmt | v.nfmt << 4) << 32);
        d.vb_sig = sig | 1;
    }
}

// A draw that samples an attachment of its pass, with the views it reads instead of one: this draw's alone.
inline void Renderer::draw_reading(ListRecording& L, Bound& d, const DrawCall& call, const AttachmentRead* reads, uint32_t n) {
    struct Slots { uint16_t filter[2]; uint64_t sig[2]; } was;
    std::memcpy(was.filter, d.tex_filter_mask, sizeof was.filter), std::memcpy(was.sig, d.tex_sig, sizeof was.sig);
    uint32_t view[2 * 16], other = 0;
    uint8_t dk[2 * 16];
    for (uint32_t k = 0; k < n; ++k) {
        const AttachmentRead& x = reads[k];
        auto& tv = d.tex_view[x.stage][x.slot];
        view[k] = tv, dk[k] = d.tex_dk[x.stage][x.slot];
        if (!x.local && !x.view.id) continue;  // (read in place, through its own view)
        const uint8_t kind = uint8_t((x.view.dim & 3) | (x.view.kind & 3) << 2);
        const uint16_t bit = uint16_t(1u << x.slot);
        tv = x.view.id, d.tex_dk[x.stage][x.slot] = kind, ++other;
        d.tex_filter_mask[x.stage] = x.view.filterable ? d.tex_filter_mask[x.stage] | bit : d.tex_filter_mask[x.stage] & uint16_t(~bit);
        d.tex_sig[x.stage] = (d.tex_sig[x.stage] & ~(0xFull << (x.slot * 4))) | uint64_t(kind) << (x.slot * 4);
    }
    if (other) recording_bind(L, kBindTextures);
    draw_call(L, d, call);
    if (!other) return;
    for (uint32_t k = 0; k < n; ++k) d.tex_view[reads[k].stage][reads[k].slot] = view[k], d.tex_dk[reads[k].stage][reads[k].slot] = dk[k];
    std::memcpy(d.tex_filter_mask, was.filter, sizeof was.filter), std::memcpy(d.tex_sig, was.sig, sizeof was.sig);
    recording_bind(L, kBindTextures);
}

// A draw, at its call, into the render pass of the targets the engine bound (begun here for the first draw into them).
// One that samples an attachment of that pass reads it in place, or a copy of it (read_attachments).
inline void Renderer::recording_draw(ListRecording& L, Bound& d, const DrawCall& call) {
    Recorder& R = L.R;
    if (!L.targets || std::memcmp(d.color_ref, L.color_refs, sizeof L.color_refs) != 0 || d.depth_ref != L.depth_ref)
        recording_targets(L, d.color_ref, d.depth_ref);
    if (!L.targets) {
        std::lock_guard lk(skip_m);
        return skip("no target");
    }
    Rec& r = L.run;
    static thread_local uint32_t pick = 0x9E3779B9u;
    pick ^= pick << 13, pick ^= pick >> 17, pick ^= pick << 5, ++r.calls, r.timed = pick % Rec::kTimed == 0;
    const uint64_t t0 = r.clock();
    Recorder* const prev_tr = tr;
    tr = &R;
    // The attachments it samples: looked for when its textures or the targets changed.
    AttachmentRead* const reads = L.reads;
    uint32_t n = 0;
    if (R.dstate.due & kBindTextures || !L.reads_none) {
        for (uint32_t s = 0; s < 2; ++s)
            for (uint32_t m = d.active_tex_mask[s] & ~d.native_tex_ready[s]; m; m &= m - 1) {
                const uint32_t slot = __builtin_ctz(m);
                Image* const x = reinterpret_cast<Image*>(d.tex_target[s][slot] & ~uintptr_t(2));
                if (!x) continue;
                if (x != L.depth && std::find(L.colors, L.colors + 5, x) == L.colors + 5) {
                    // One an earlier pass rendered. The engine says when that may be read, but not always (the glow, which
                    // the final picture reads next: B0392).
                    if (R.sync.flush(x) == nb::RenderSync::Ask::now) {
                        const nb::Image* const rendered = x;
                        end_pass(), R.sync.make_readable(R.cmd, &rendered, 1), ++read_unflushed;
                    }
                    continue;
                }
                if (x->is3d || x->layers > 1) continue;
                reads[n++] = {uint8_t(s), uint8_t(slot), uint8_t(d.tex_target[s][slot] & 2 ? 2 : 1), false, x, {}};
            }
        L.reads_none = n == 0;
    }
    if (n) read_attachments(L, d, reads, n), r.t_attachment += r.since(t0), ++r.attachment_draws;
    else if (!R.pass_live.empty()) {  // (a write to what the open pass's draws read in place ends it)
        const uint32_t w = run_writes(d);
        bool split = false;
        for (auto& [img, a] : R.pass_live) {
            split |= img == L.depth && (w >> 8 & a);
            for (int i = 0; i < 8; ++i) split |= L.colors[i] == img && (w >> i & 1);
        }
        if (split) end_pass();
    }
    if (!L.pass_open || !R.in_pass || R.pass_key != L.pass_key) open_pass(L), ++lr_passes_at_draw;
    const uint64_t t1 = r.clock();
    if (n) draw_reading(L, d, call, reads, n);
    else draw_call(L, d, call);
    tr = prev_tr;
    if (r.timed) {
        const uint64_t t2 = now_ns();
        r.t_before += (t1 - t0) * Rec::kTimed, r.t_draw += (t2 - t1) * Rec::kTimed;
    }
}
void recording_draw(ListRecording* l, Bound& d, const DrawCall& call) { if (g && l) g->recording_draw(list_of(l), d, call); }

}  // namespace d1::ng
