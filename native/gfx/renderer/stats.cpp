// The renderer's figures for the log and the overlay.
#include "renderer.h"

namespace d1::ng {

Counters counters() {
    if (!g) return {};
    return {g->st.pipelines, g->st.shaders, g->st.textures, g->st.bytes_tex, g->st.draws, g->st.t_translate.load(),
            g->st.t_pipeline_build.load(), g->st.t_tex_load};
}

const char* gpu_name() { return g ? g->ctx.name : ""; }

void print_stats() {
    if (!g) return;
    std::lock_guard lk(g->m);
    auto& s = g->st;
    log("native renderer: %llu frames, %llu submissions | %llu draws, %llu clears, %llu skipped | %u render states, %llu pipelines, "
        "%llu shaders (%llu failed), %llu textures, %llu targets | ring peak %.1f MiB | "
        "image memory %.0f MiB in %zu blocks",
        (unsigned long long)s.frames, (unsigned long long)s.submits, (unsigned long long)s.draws,
        (unsigned long long)s.clears, (unsigned long long)s.skipped, render_state_count(), (unsigned long long)s.pipelines,
        (unsigned long long)s.shaders, (unsigned long long)s.bad_shaders, (unsigned long long)s.textures,
        (unsigned long long)s.targets, double(s.ring_peak) / 1048576.0,
        double(g->heap.used()) / 1048576.0, g->heap.blocks());
    const double fr = double(std::max<uint64_t>(1, s.frames));
    log("native renderer: copied per frame (average): inline vertices %.1f MiB, textures %.1f MiB | "
        "geometry cache %.0f MiB held | %llu textures with rebuilt mips", double(s.bytes_vtx) / fr / 1048576.0, double(s.bytes_tex) / fr / 1048576.0,
        double(g->geo_bytes) / 1048576.0, (unsigned long long)s.mips_filled);
    if (const double f = double(s.frames - s.t_frames); f > 0)
        log("native renderer: CPU per frame: the setters' state bound %.2f ms, the draw calls' pipelines %.2f ms "
            "and commands %.2f ms, submit %.2f ms, waiting for the GPU %.2f ms", double(s.t_set) / f / 1e6,
            double(s.t_pipe) / f / 1e6, double(s.t_cmd) / f / 1e6, double(s.t_submit) / f / 1e6, double(s.t_wait) / f / 1e6);
    if (const double f = double(s.frames - s.t_frames); f > 0)
        log("native renderer: presentation ms avg/max: acquire %.2f/%.2f, queue present %.2f/%.2f, frame end %.2f/%.2f (cache save %.2f/%.2f)",
            double(s.t_acquire) / f / 1e6, double(s.max_acquire) / 1e6,
            double(s.t_present_call) / f / 1e6, double(s.max_present_call) / 1e6,
            double(s.t_frame_end) / f / 1e6, double(s.max_frame_end) / 1e6,
            double(s.t_cache_save) / f / 1e6, double(s.max_cache_save) / 1e6);
    if (s.gpu_span_count) {
        const double f = double(std::max<uint64_t>(1, s.frames - s.t_frames));
        log("native renderer: GPU timestamp spans: %.2f ms summed per frame, %.3f ms mean / %.3f ms max per completed submission (%llu samples; spans may overlap)",
            s.gpu_span_ns / f / 1e6, s.gpu_span_ns / double(s.gpu_span_count) / 1e6,
            s.gpu_span_max_ns / 1e6, (unsigned long long)s.gpu_span_count);
        s.gpu_span_ns = s.gpu_span_max_ns = 0;
        s.gpu_span_count = 0;
        std::lock_guard lk(g->pass_timing_m);
        if (!g->pass_timing.empty()) {
            std::vector<std::pair<std::tuple<uint32_t, uint32_t, uint32_t, uint32_t, bool>, Renderer::PassTiming>> v(g->pass_timing.begin(),
                                                                                                         g->pass_timing.end());
            std::sort(v.begin(), v.end(), [](auto& a, auto& b) { return a.second.ns > b.second.ns; });
            double br_ns = 0, br_draws = 0, all_draws = 0;
            for (auto& [k, e] : v) {
                all_draws += double(e.draws), br_draws += double(e.branchy);
                if (e.draws) br_ns += e.ns * double(e.branchy) / double(e.draws);
            }
            log("native renderer: GPU time in render passes %.2f ms per frame; %.0f%% of their draws use a pixel shader with "
                "branches (the passes' time split by draws: %.2f ms per frame)",
                g->pass_timing_total_ns / f / 1e6, all_draws ? 100.0 * br_draws / all_draws : 0.0, br_ns / f / 1e6);
            for (size_t k = 0; k < v.size() && k < 12; ++k) {
                auto& [key, e] = v[k];
                log("native renderer:   pass %ux%u format %u x%u%s: %.2f ms per frame, %.1f passes, %.0f draws (%.0f with "
                    "branches) per frame",
                    std::get<0>(key), std::get<1>(key), std::get<2>(key), std::get<3>(key), std::get<4>(key) ? " +depth" : "",
                    e.ns / f / 1e6, double(e.passes) / f, double(e.draws) / f, double(e.branchy) / f);
            }
            g->pass_timing.clear();
            g->pass_timing_total_ns = 0;
        }
    }
    if (const double n = double(s.draws - s.t_draws); n > 0)
        log("native renderer: per draw (%.0f draws per frame, %.0f%% recorded in parallel): pipeline %.0f ns, the draw %.0f ns; "
            "%.1f state bindings per draw, %.0f ns each (summed over threads) | pipeline memo %llu hits, %llu misses",
            n / std::max(1.0, double(s.frames - s.t_frames)), 100.0 * double(g->par_draws) / n, double(s.t_pipe) / n, double(s.t_cmd) / n,
            double(s.binds) / n, s.binds ? double(s.t_set) / double(s.binds) : 0.0, (unsigned long long)s.memo_hits, (unsigned long long)s.memo_misses);
    log("native renderer: grouped queue submissions %llu, driver calls avoided %llu",(unsigned long long)g->grouped_submissions,(unsigned long long)g->queue_calls_saved);
    g->grouped_submissions=g->queue_calls_saved=0;
    s.memo_hits = s.memo_misses = 0, g->par_draws = 0;
    if (const double f = double(s.frames - s.t_frames); f > 0 && g->list_rec)
        log("native renderer: lists recorded on the engine's threads: %.1f per frame, %.2f ms per frame of their time "
            "(%.2f ms waiting for the renderer lock) | submitting them %.2f ms per frame",
            double(g->lr_lists.exchange(0)) / f, double(g->lr_ns.exchange(0)) / f / 1e6, double(g->lr_wait_ns.exchange(0)) / f / 1e6,
            double(g->lr_sub_ns.exchange(0)) / f / 1e6);
    if (const double f = double(s.frames - s.t_frames); f > 0 && g->list_rec) {
        double p[4];
        for (int k = 0; k < 4; ++k) p[k] = double(g->lr_phase[k].exchange(0)) / f / 1e6;
        const double draws = double(g->lr_draws.exchange(0)), attachment = double(g->lr_attachment_draws.exchange(0));
        log("native renderer: draws recorded at the call: %.0f per frame, %.0f of them sampling an attachment of their pass; clears %.0f; "
            "passes begun at their first draw %.0f | ms per frame: attachment reads %.2f, passes begun %.2f, draws %.2f, list ends %.2f",
            (draws + attachment) / f, attachment / f, double(g->lr_clears_at_call.exchange(0)) / f, double(g->lr_passes_at_draw.exchange(0)) / f,
            p[0], p[1] - p[0], p[2], p[3]);
    }
    if (const double f = double(s.frames - s.t_frames); f > 0)
        log("native renderer: new images per frame: vkCreateImage %.2f ms, memory %.2f ms (%.0f free ranges scanned, %llu new blocks), bind %.2f ms, view %.2f ms",
            double(s.t_vkimg) / f / 1e6, double(s.t_heap) / f / 1e6, double(g->heap.scans) / f, (unsigned long long)g->heap.blocks_made, double(s.t_bind) / f / 1e6, double(s.t_view) / f / 1e6);
    s.t_bind = s.t_view = 0;
    if (const double f = double(s.frames - s.t_frames); f > 0) {
        log("native renderer: geometry outside the engine's buffers (BLOCKER, draws skipped): %llu draws | index ranges outside their buffer %.0f per frame",
            (unsigned long long)s.geo_unowned, double(s.why_ib_range) / f);
        s.why_ib_range = 0;
        log("native renderer: local reads: %llu draws read the colour attachment they write at their own pixel, in place | "
            "not: %llu shader not compiled, %llu not provably at the own pixel, %llu constants not 1/size, %llu view not the image, "
            "%llu swizzled, %llu not colour attachment 0-3, %llu read by a vertex shader",
            (unsigned long long)g->local_reads.exchange(0), (unsigned long long)g->local_read_no[0].exchange(0),
            (unsigned long long)g->local_read_no[1].exchange(0), (unsigned long long)g->local_read_no[2].exchange(0),
            (unsigned long long)g->local_read_no[3].exchange(0), (unsigned long long)g->local_read_no[4].exchange(0),
            (unsigned long long)g->local_read_no[5].exchange(0), (unsigned long long)g->local_read_no[6].exchange(0));
        log("native renderer: draws sampling an attachment of their pass: %llu attachments they do not write (read in place), %llu a depth "
            "aspect while they write the stencil (read in place) | %llu copied first (they write what they sample), %llu copies used again",
            (unsigned long long)g->sampled_in_place.exchange(0), (unsigned long long)g->sampled_depth_in_place.exchange(0),
            (unsigned long long)g->snap_copies, (unsigned long long)g->snap_reused);
        log("native renderer: engine sync points %llu: %llu ordered by their pass's end, %llu with no GPU work since the "
            "last barrier (no barrier recorded)",
            (unsigned long long)g->syncs.exchange(0), (unsigned long long)g->syncs_at_pass_end.exchange(0),
            (unsigned long long)g->syncs_coalesced.exchange(0));
        log("native renderer: engine target flushes %llu: targets %llu readable at their pass's end, %llu given a barrier "
            "(%llu ending a pass), %llu already readable, %llu with no image",
            (unsigned long long)g->target_flushes.exchange(0), (unsigned long long)g->flush_at_pass_end.exchange(0),
            (unsigned long long)g->flush_now.exchange(0), (unsigned long long)g->flush_split_pass.exchange(0),
            (unsigned long long)g->flush_clean.exchange(0), (unsigned long long)g->flush_no_image.exchange(0));
        log("native renderer: passes ended %llu, attachments ordered before a later pass or copy %llu (other passes overlap)",
            (unsigned long long)g->pass_ends.exchange(0), (unsigned long long)g->attach_orders.exchange(0));
        log("native renderer: feedback snapshot allocation failures %llu", (unsigned long long)g->snap_failed);
        g->snap_failed=0;
        if (const uint64_t expired = g->expired_gpu_results.exchange(0))
            log("native renderer: %llu delayed results rejected (mapping expired or unwritable)", (unsigned long long)expired);
        {
            size_t live = 0;
            {
                std::shared_lock lk(g->ntex_mu);
                for (uint32_t id = 1; id < g->ntex_next; ++id)
                    if (const auto* e = g->ntex[id].load(std::memory_order_relaxed)) live += e->img != nullptr;
            }
            log("native renderer: engine textures: %zu live, %llu events, %llu uploads (%.1f MiB), %llu top mips dropped, "
                "%llu images created, %llu retired, %llu rejected | loader %.1f ms, engine-thread copies %.1f ms",
                live, (unsigned long long)g->ntex_events.exchange(0), (unsigned long long)g->ntex_uploads.exchange(0),
                double(g->ntex_bytes.exchange(0)) / 1048576.0, (unsigned long long)g->ntex_drops.exchange(0),
                (unsigned long long)g->ntex_created.exchange(0), (unsigned long long)g->ntex_retired.exchange(0),
                (unsigned long long)g->ntex_rejected.exchange(0),
                double(g->ntex_ns.exchange(0)) / 1e6,
                double(g->ntex_snapshot_ns.exchange(0)) / 1e6);
            size_t blive = 0, bready = 0, dlive = 0;
            {
                std::shared_lock lk(g->nbuf_mu);
                for (const auto& e : g->bufs) blive += e.live, bready += e.live && e.block >= 0, dlive += e.live && e.dynamic;
            }
            log("native renderer: native buffers: %zu live (%zu ready), %llu binds (%llu moves kept), %llu made "
                "(%.1f MiB, %.1f ms), %llu ended, %llu rejected | "
                "%llu lookups holding none | engine-written: %zu live, %llu new allocations (%.1f MiB) written in place, %llu refused",
                blive, bready, (unsigned long long)g->nbuf_events.exchange(0), (unsigned long long)g->nbuf_moves.exchange(0),
                (unsigned long long)g->nbuf_uploads.exchange(0), double(g->nbuf_bytes.exchange(0)) / 1048576.0,
                double(g->nbuf_ns.exchange(0)) / 1e6,
                (unsigned long long)g->nbuf_retired.exchange(0), (unsigned long long)g->nbuf_rejected.exchange(0),
                (unsigned long long)g->nbuf_unowned.exchange(0), dlive, (unsigned long long)g->dyn_allocs.exchange(0),
                double(g->dyn_bytes.exchange(0)) / 1048576.0, (unsigned long long)g->dyn_failed.load());
        }
        if (g->lt_on)
            log("native renderer: lifetime check: %llu geometry bindings checked, %llu of freed memory, %llu freed while a draw could still read them",
                (unsigned long long)g->lt_refs_n.load(), (unsigned long long)g->lt_stale.load(), (unsigned long long)g->lt_early.load());
        log("native renderer: worker ring reserved %.1f MiB / payload %.1f MiB",
            double(g->ring_worker_reserved)/1048576.0,double(g->ring_worker_payload)/1048576.0);
        g->ring_worker_reserved=g->ring_worker_payload=0;
        log("native renderer: render-target records: %llu filled (%llu new images), %llu of them CPU-written memory; target bindings: %llu by record, %llu with no owner (blocker); "
            "sampled targets: %llu records not filled yet; slots naming nothing native %llu (blocker)",
            (unsigned long long)g->rec_fills, (unsigned long long)g->rec_made, (unsigned long long)g->rec_memory,
            (unsigned long long)g->binds_by_record, (unsigned long long)g->binds_unrecorded,
            (unsigned long long)g->rec_unready.exchange(0), (unsigned long long)g->unnamed_samples.exchange(0));
        g->rec_fills = g->rec_made = g->rec_memory = g->binds_by_record = g->binds_unrecorded = 0;
        log("native renderer: engine target copies %llu, targets read back by the CPU %llu", (unsigned long long)g->target_copies, (unsigned long long)g->target_read_backs);
        g->target_copies = g->target_read_backs = 0;
        {
            const nb::Bindless::Usage u = g->bindless.usage();
            const uint32_t aniso = g->samplers.anisotropic();
            log("native renderer: descriptors %u live images, busiest binding %u peak %u/%u, %u samplers (%u anisotropic, up to %.0fx) | failures: %llu view capacity, %llu view creation, %llu sampler capacity",
                u.live,u.busiest,u.peak,gcn::kMaxBindlessViews-1,u.samplers,aniso,double(g->ctx.max_anisotropy),
                (unsigned long long)g->bindless.view_exhausted,(unsigned long long)g->images.view_create_failed,
                (unsigned long long)g->bindless.sampler_exhausted);
        }
        g->snap_copies = g->snap_reused = 0;
    }
    if (g->load_on) {
        size_t q;
        {
            std::lock_guard lk(g->load_m);
            q = g->load_q.size();
        }
        log("native renderer: loader: %llu dropped as changed again, %llu over the queue limit | %.1f ms of loader time, %zu queued",
            (unsigned long long)g->ld_stale.exchange(0), (unsigned long long)g->ld_dropped.exchange(0),
            double(g->ld_ns.exchange(0)) / 1e6, q);
    }
    if (s.zpass_dumps || s.predicated)
        log("native renderer: occlusion: %llu counter dumps, %llu predicated draws%s", (unsigned long long)s.zpass_dumps,
            (unsigned long long)s.predicated, g->ctx.conditional_rendering ? "" : " (no conditional rendering: drawn)");
    s.zpass_dumps = s.predicated = 0;
    s.t_vkimg = s.t_heap = 0;
    g->heap.scans = g->heap.blocks_made = 0;
    s.t_acquire = s.t_present_call = s.t_frame_end = s.t_cache_save = 0;
    s.max_acquire = s.max_present_call = s.max_frame_end = s.max_cache_save = 0;
    s.t_pipe = s.t_set = s.t_cmd = s.binds = s.t_submit = s.t_wait = 0, s.t_frames = s.frames, s.t_draws = s.draws;
    std::string why;
    for (auto& [k, v] : s.skip) why += " " + k + "=" + std::to_string(v);
    if (!why.empty()) log("native renderer: skipped:%s", why.c_str());
    log("native renderer: shaders: %llu from the library (%.1f ms), %llu converted while playing (%llu variants, %llu programs, "
        "%llu without a name) | pipelines: %.1f ms building, %u queued",
        (unsigned long long)g->shaders_from_library, double(s.t_translate.load()) / 1e6,
        (unsigned long long)(g->made_variant + g->made_program + g->made_unnamed), (unsigned long long)g->made_variant,
        (unsigned long long)g->made_program, (unsigned long long)g->made_unnamed, double(s.t_pipeline_build.load()) / 1e6,
        g->compiles_queued.load());
    log("native renderer: pipeline parts: %llu libraries (%.1f ms), %llu fast links (%.1f ms), %llu optimised (%.1f ms)",
        (unsigned long long)g->libs_built.load(), double(g->t_libs.load()) / 1e6, (unsigned long long)g->links.load(),
        double(g->t_link.load()) / 1e6, (unsigned long long)g->optimised.load(), double(g->t_optimise.load()) / 1e6);
}

}  // namespace d1::ng
