// The engine's command lists, recorded on its own threads as it makes the calls.
#include "renderer.h"

namespace d1::ng {

// A command list recorded on the thread that ended it, into a submission slot of its own. The
// renderer's lock (m) is held for everything that changes shared state - texture uploads and
// target set-up (into the shared upload slot, submitted before any list that follows), pass
// changes, clears, queries, readbacks, and resource-ID resolution - and released for
// plain draw emission. Recorded slots wait for submit_recorded, in the engine's order.
void Renderer::recording_open(ListRecording& L) { ListScope sc(*this, L); }

// The engine's target binding (set_render_targets, bind_single_rt, restore_viewport_and_targets): the list's
// targets from here, their images found (made when their records were filled). No pass is begun until something is
// drawn or cleared: the engine often waits between the two, which would split it. The list's first binding takes its
// submission slot: what its setters name from here is not freed before its commands complete (min_live_submit).
void Renderer::recording_targets(ListRecording& L, const uint32_t* color_refs, uint32_t depth_ref) {
    if (L.R.cur == UINT32_MAX) recording_open(L);
    L.pass_open = false, L.reads_none = false;
    for (int k = 0; k < 8; ++k) L.colors[k] = k < 5 ? color_target(color_refs[k]) : nullptr;
    L.depth = depth_target(depth_ref);
    std::memcpy(L.color_refs, color_refs, sizeof L.color_refs), L.depth_ref = depth_ref;
    L.targets = L.depth || std::any_of(L.colors, L.colors + 8, [](Image* x) { return x != nullptr; });
}

// The render pass of the list's targets, begun or gone on with, for a draw or clear, and what follows from the pass
// due (the viewport, the depth state, the pipeline's formats).
bool Renderer::open_pass(ListRecording& L, const PassClear* clear) {
    const auto begin = [&] {
        for (Image* x : L.colors)
            if (x) x->last_used = L.R.submit_no;
        if (L.depth) L.depth->last_used = L.R.submit_no;
        return begin_pass(L, clear);
    };
    // A pass is the list's own: its command buffer, its slot, its images' order. Only the list's first needs the renderer's
    // lock, for the slot, and a target's first, for its view.
    const auto made = [](Image* x) { return !x || nb::Images::attachment_view_made(*x); };
    bool cleared;
    if (L.R.cur != UINT32_MAX && std::all_of(std::begin(L.colors), std::end(L.colors), made) && made(L.depth)) {
        Recorder* const prev = tr;
        tr = &L.R;
        cleared = begin();
        tr = prev;
    } else {
        ListScope sc(*this, L);
        cleared = begin();
    }
    L.pass_open = true, L.pass_key = L.R.pass_key;
    L.color_sig = color_format_signature(L.colors), L.depth_sig = depth_format_signature(L.depth);
    L.R.dstate.pipe_dirty = true, L.written = 0;
    recording_bind(L, kBindFixed | kBindViewport);
    return cleared;
}

// What a setter changed, due on the list's command buffer (slots: the streams' declaration elements; constants:
// bit stage * 16 + slot; ~0u: all).
void Renderer::recording_bind(ListRecording& L, unsigned what, uint32_t slots) {
    DrawState& b = L.R.dstate;
    if (what & kBindShaders) b.pipe_dirty = true;
    if (what & kBindStreams) b.due_vb |= slots & 0xFFFF;
    if (what & kBindConstants) b.due_cb |= slots;
    b.due |= what & ~kBindConstants;  // (due by slot: only those a draw's shaders read)
}

// A clear, at its call, into the pass of its targets. One that reads in place what the clear writes ends first.
void Renderer::recording_clear(ListRecording& L, const Bound& d, uint32_t mask, const NativeClearValues& v) {
    Recorder& R = L.R;
    if (!L.targets || std::memcmp(d.color_ref, L.color_refs, sizeof L.color_refs) != 0 || d.depth_ref != L.depth_ref)
        recording_targets(L, d.color_ref, d.depth_ref);
    if (!L.targets) return;  // (nothing to clear)
    if (R.in_pass && !R.pass_live.empty()) {
        ListScope sc(*this, L);
        end_pass(), L.pass_open = false;
    }
    const PassClear first{mask, v, d.vp};
    const bool done = (!L.pass_open || R.cur == UINT32_MAX || !R.in_pass || R.pass_key != L.pass_key) && open_pass(L, &first);
    Recorder* const prev_tr = tr;
    tr = &R;
    R.sync.worked_outside();
    clear_into(d, mask, v, L.colors, L.depth, done);
    tr = prev_tr;
    ++lr_clears_at_call;
}

// The engine's own sync points. gpu_flush_wait (007e03a0, the console's end-of-pipe wait and cache
// flush): everything before it visible to what follows (mask 0). flush_render_targets (007df6e0, a
// colour-cache flush of each enabled target's range) and resolve_depth (007e08a0, the source depth
// made readable): the targets named, refs[i] for mask bit i (4: the depth target).
void Renderer::recording_sync(ListRecording& L, const uint32_t* refs, uint8_t mask) {
    ListScope sc(*this, L);
    L.pass_open = false;  // (not gone on with past this)
    if (mask) { flush_targets(refs, mask); ++target_flushes; return; }
    ++syncs;
    using Ask = nb::RenderSync::Ask;
    switch (L.R.sync.wait_all()) {
    case Ask::nothing: ++syncs_coalesced; break;
    case Ask::at_pass_end: ++syncs_at_pass_end; break;
    case Ask::now: end_pass(), barrier(); break;
    }
}

// compute_copy (0x7E05C0): a region of one render target's fill into another's.
void Renderer::recording_copy(ListRecording& L, uint32_t src, uint32_t dst, const uint32_t* rect) {
    ListScope sc(*this, L);
    L.pass_open = false, L.R.sync.worked_outside();
    copy_target(src, dst, rect);
}

// A target copied to memory the CPU reads (render_target_read_back): into a buffer here, in order with the draws, and
// from it into that memory when the GPU has finished the submission (write_results).
void Renderer::recording_read_back(ListRecording& L, uint32_t ref, uint64_t memory, uint32_t pitch) {
    ListScope sc(*this, L);
    L.pass_open = false, L.R.sync.worked_outside();
    Image* const img = color_target(ref);
    const uint32_t row = img && !img->depth ? img->w * fmt::texel_bytes(img->format) : 0;
    if (!row || pitch < row) {
        static int told = 0;
        if (told++ < 8) log("native renderer: BLOCKER: target %x read back (rows of %u bytes) is not a colour target of that size", ref, pitch);
        return;
    }
    Buffer b = make_buffer(uint64_t(row) * img->h, VK_BUFFER_USAGE_TRANSFER_DST_BIT, true);
    if (!b.map) return;
    if (rc().in_pass) end_pass();
    barrier();
    VkBufferImageCopy r{};
    r.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    r.imageExtent = {img->w, img->h, 1};
    to_copy(img, nullptr);
    vkCmdCopyImageToBuffer(rc().cmd, img->image, rc().sync.layout(img), b.buf, 1, &r);
    barrier();
    Sub& sb = subs[rc().cur];
    sb.staging.push_back(b);
    sb.read_backs.push_back({b.map, memory, guest_mapping_identity(memory, uint64_t(pitch) * img->h), row, pitch, img->h});
    ++target_read_backs;
}

// ZPASS_DONE: the occlusion counters dumped to dest.
void Renderer::recording_zpass(ListRecording& L, uint64_t dest) {
    ListScope sc(*this, L);
    Recorder& R = L.R;
    if (!L.queries_reset) {  // (once per command buffer, outside a render pass)
        Sub& sb = subs[R.cur];
        if (!sb.qpool) {
            VkQueryPoolCreateInfo qci{VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO};
            qci.queryType = VK_QUERY_TYPE_OCCLUSION;
            qci.queryCount = kQueries;
            vkCreateQueryPool(ctx.device, &qci, nullptr, &sb.qpool);
        }
        if (sb.qpool) {
            end_pass();
            vkCmdResetQueryPool(R.cmd, sb.qpool, 0, kQueries);
            R.q_on = true;
        }
        L.queries_reset = true;
    }
    L.pass_open = false, L.R.sync.drew();
    if (R.q_on) zpass(dest);
}

// SET_PREDICATION: the draws that follow predicated on the query results at base (visible: drawn if
// visible), and its end (base 0).
void Renderer::recording_predicate(ListRecording& L, uint64_t base, bool visible) {
    ListScope sc(*this, L);
    L.pass_open = false;
    if (base) L.R.sync.worked_outside();
    if (base) predicate(base, visible);
    else L.R.pred_cur = -1;
}

bool Renderer::recording_end(ListRecording& L, uint32_t& handle) {
    Recorder& R = L.R;
    if (R.cur == UINT32_MAX) return false;  // (nothing was recorded)
    Recorder* const prev_tr = tr;
    tr = &R;
    struct Restore { Recorder* p; ~Restore() { tr = p; } } restore{prev_tr};
    const uint64_t t_start = now_ns();
    // The command buffer and its submission slot belong to this list (subs never moves): it is finished
    // here, on the engine's thread, without the renderer lock. Only the query predicates (shared slots)
    // and the statistics and the slot's state, which the submitting thread reads, take it.
    end_pass();
    R.pred_cur = -1;
    if (R.q_on) {
        std::lock_guard lk(m);
        store_query_predicates();
    }
    R.q_on = false;
    flush_uploads();
    R.sync.finish(R.cmd);
    if (subs[R.cur].timepool)
        vkCmdWriteTimestamp2(R.cmd, VK_PIPELINE_STAGE_2_BOTTOM_OF_PIPE_BIT, subs[R.cur].timepool, 1);
    vkEndCommandBuffer(R.cmd);
    std::lock_guard lk(m);
    par_draws += L.run.draws;
    merge(L.run);
    subs[R.cur].state = Sub::Recorded;
    handle = R.cur;
    R.cur = UINT32_MAX, R.cmd = VK_NULL_HANDLE;
    const uint64_t t = now_ns() - t_start;
    lr_phase[3] += t, lr_ns += t;
    ++lr_lists;
    return true;
}

// A list abandoned before its end (the engine began another on the context): its command buffer is
// ended and its slot returned without being submitted.
void Renderer::recording_abort(ListRecording& L) {
    uint32_t h;
    if (!recording_end(L, h)) return;
    std::lock_guard lk(m);
    discard_recorded(h);
}

}  // namespace d1::ng
