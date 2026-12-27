// Closed lists handed to the GPU in the engine's order, and the frame's end.
#include "device.h"

namespace d1 {

NativeSubmission* capture_native_list(nd::List* submitted) {
    if(!submitted) {
        log("nd: unknown or already consumed native submission record");
        std::abort();
    }
    auto batch=std::make_unique<NativeSubmission>();
    nd::clear_current(submitted->dev, submitted);
    batch->lists.push_back(submitted);
    // These labels outlive the submission API. Capture the destination's
    // identity here, before the GPU queue is allowed to delay the operation.
    for (nd::List* list : batch->lists)
        for (nd::Item& item : list->items)
            item.mapping = guest_mapping_identity(item.dst, item.data.size());
    return batch.release();
}

NativeSubmission* native_device_capture_record(uint64_t record) {
    return capture_native_list(nd::g_records.take_record(record));
}

void native_device_execute_submit(NativeSubmission* batch) {
    if (!batch) return;
    std::unique_ptr<NativeSubmission> owned(batch);
    auto& lists = owned->lists;
    // Only abandoned *unpublished* lists are reclaimed here. A published
    // record may legitimately wait behind a worker; never age it out.
    std::vector<nd::List*> orphans = nd::g_records.take_abandoned();
    for (nd::List* l : orphans) {
        if (l->recorded) ng::discard_recorded(l->handle);
        nd::free_list(l);
    }
    struct PendingLabel { uint64_t addr, mapping; bool timestamp; std::vector<uint8_t> bytes; };
    std::vector<PendingLabel> labels;
    if (!ng::active()) {
        log("native GPU: submission lost its native Vulkan device");
        std::abort();
    }

    // One engine submission becomes one native submission. Its completion labels and end-of-pipe
    // events are written once all of its work has finished on the GPU: never before the work that
    // precedes them, and never split into a Vulkan submission per label (the console engine issues
    // about 166 of them per frame; each Vulkan submission costs a driver call and a fence).
    std::vector<uint32_t> recorded;
    auto flush_recorded = [&] {
        if (recorded.empty()) return;
        const auto t0 = std::chrono::steady_clock::now();
        ng::submit_recorded(recorded);
        nr::g_exec_ns += uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - t0).count());
        nr::g_frame_executed = true;
        recorded.clear();
    };
    unsigned eops = 0;
    auto complete = [&](bool eop) { eops += eop; };
    auto finish = [&] {
        flush_recorded();
        if (labels.empty() && !eops) return;
        ng::after_gpu([pending = std::move(labels), eops]() mutable {
            for (auto& label : pending) {
                auto& bytes = label.bytes;
                if (label.timestamp && bytes.size() >= 8) {
                    const uint64_t t = uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(
                        std::chrono::high_resolution_clock::now().time_since_epoch()).count());
                    std::memcpy(bytes.data(), &t, 8);
                }
                if (!guest_write_current_mapping(label.addr, bytes.size(), label.mapping,
                        [](void* dest, void* data) {
                            const auto& value = *static_cast<const std::vector<uint8_t>*>(data);
                            std::memcpy(dest, value.data(), value.size());
                        }, &bytes)) {
                    static std::atomic<unsigned> expired{0};
                    if (expired.fetch_add(1, std::memory_order_relaxed) < 16)
                        log("nd: expired EOP destination %#llx; not writing into a different allocation",
                            (unsigned long long)label.addr);
                }
            }
            for (unsigned k = 0; k < eops; ++k) gnm_signal_eop();
        });
        labels.clear();
        eops = 0;
    };

    for (nd::List* l : lists) {
        // Every list with items was recorded when it was closed (record); an empty one only ends.
        if (l->recorded) {
            // The list's labels, written when the GPU completes it.
            for (nd::Item& it : l->items) labels.push_back({it.dst, it.mapping, it.timestamp, std::move(it.data)});
            recorded.push_back(l->handle);
        }
        if (l->eop) complete(true);
    }
    finish();
    for (nd::List* l : lists) nd::free_list(l);
}

// The video-out registration's display buffers: the targets the engine renders its frames into and
// flips (their images are made when present_prepare first puts them in record 1: display_record).
void native_gfx_display_buffers(int start, void* const* addrs, int n) {
    uint64_t b[16] = {};
    for (int i = 0; i < n && i < 16; ++i) b[i] = uint64_t(reinterpret_cast<uintptr_t>(addrs[i]));
    nb::set_display_buffers(start, b, std::min(n, 16));
}

void native_gfx_flip(void* addr, uint32_t width, uint32_t height) {
    if (!nr::g_base || !ng::active()) return;
    if (nr::g_frame_executed) {
        ++nr::g_executed_frames;
        bool dump = nr::g_dump_every && nr::g_executed_frames % uint64_t(nr::g_dump_every) == 0;
        static const char* snap = getenv("D1_NG_SNAP");
        static int snap_phase = 0;
        static int snap_more = 0;
        if (snap_phase == 2 && snap_more > 0) dump = true, --snap_more;
        if (snap && snap_phase < 2) {
            static std::chrono::steady_clock::time_point t_in{};
            const char* colon = std::strrchr(snap, ':');
            const size_t n = colon ? size_t(colon - snap) : std::strlen(snap);
            const char* gs = game_state();
            if (snap_phase == 1) {
                dump = true, snap_phase = 2;
                log("native gfx: snapshot at state '%s'", gs ? gs : "?");
                if (const char* v = getenv("D1_NG_SNAP_FRAMES")) snap_more = std::atoi(v);
            } else if (gs && std::strncmp(gs, snap, n) == 0) {
                if (t_in == std::chrono::steady_clock::time_point{}) t_in = std::chrono::steady_clock::now();
                else if (std::chrono::duration<double>(std::chrono::steady_clock::now() - t_in).count() > (colon ? std::atof(colon + 1) : 0)) {
                    snap_phase = 1;
                }
            }
        }
        const auto f0 = std::chrono::steady_clock::now();
        ng::flip(uint64_t(addr), width, height, gpu_flip_count(), dump);
        const uint64_t flip_ns = uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - f0).count());
        nr::g_flip_ns += flip_ns;
        {
            static auto last = std::chrono::steady_clock::now();
            static uint64_t exec0 = 0, lockw0 = 0;
            static ng::Counters c0 = ng::counters();
            const auto now = std::chrono::steady_clock::now();
            const double ms = std::chrono::duration<double, std::milli>(now - last).count();
            const ng::Counters c = ng::counters();
            static int told = 0;
            if (ms > 40.0 && told < 300) {
                ++told;
                const char* gs = game_state();
                log("slow frame: %.1f ms | recording %.1f ms (lock wait %.1f ms), present %.1f ms | new pipelines %llu (%.1f ms), "
                    "shaders %llu (%.1f ms), textures %llu (%.1f MiB, %.1f ms) | %llu draws (%s)",
                    ms, double(nr::g_exec_ns >= exec0 ? nr::g_exec_ns - exec0 : nr::g_exec_ns) / 1e6,
                    double(ng::g_queue_lock_wait_ns.load() - lockw0) / 1e6,
                    double(flip_ns) / 1e6,
                    (unsigned long long)(c.pipelines - c0.pipelines), double(c.pipeline_ns - c0.pipeline_ns) / 1e6,
                    (unsigned long long)(c.shaders - c0.shaders), double(c.translate_ns - c0.translate_ns) / 1e6,
                    (unsigned long long)(c.textures - c0.textures), double(c.tex_bytes - c0.tex_bytes) / 1048576.0,
                    double(c.texture_ns - c0.texture_ns) / 1e6,
                    (unsigned long long)(c.draws - c0.draws), gs ? gs : "?");
            }
            last = now, exec0 = nr::g_exec_ns, c0 = c, lockw0 = ng::g_queue_lock_wait_ns.load();
        }
        static auto t0 = std::chrono::steady_clock::now();
        static uint64_t n0 = 0;
        const auto now = std::chrono::steady_clock::now();
        const double secs = std::chrono::duration<double>(now - t0).count();
        if (secs >= 1.0) {
            const uint64_t n = nr::g_executed_frames;
            const double fps = double(n - n0) / secs;
#ifdef D1_FRONTEND_SDL
            char title[256];
            std::snprintf(title, sizeof title, "Destiny (d1-native) - %.0f fps (%.1f ms) - %s", fps,
                          fps > 0 ? 1000.0 / fps : 0.0, ng::gpu_name());
            frontend::set_status(title);
#endif
            static int report = 0;
            if (++report % (getenv("D1_NG_STATS") ? 5 : 15) == 1) {
                const double frames = double(std::max<uint64_t>(1, n - n0));
                log("native gfx: %.1f fps | per frame: record %.1f ms, present+wait %.1f ms",
                    fps, double(nr::g_exec_ns) / 1e6 / frames, double(nr::g_flip_ns) / 1e6 / frames);
                auto& gp = render::perf();
                static uint64_t gf0 = 0, gn0 = 0, qw0 = 0;
                const uint64_t gf = gp.guest_frames, gn = gp.guest_ns, qw = gpu_queue_wait_ns();
                const double gfr = double(std::max<uint64_t>(1, gf - gf0));
                log("native gfx: game frame %.1f ms (waiting for the GPU queue %.1f ms)",
                    double(gn - gn0) / 1e6 / gfr, double(qw - qw0) / 1e6 / gfr);
                gf0 = gf, gn0 = gn, qw0 = qw;
                ng::print_stats();
                {
                    const uint64_t calls = nd::g_draw_calls.exchange(0), ns = nd::g_draw_call_ns.exchange(0);
                    log("nd: engine draw calls %.0f per frame, %.2f ms per frame recording them (%.0f ns each); lists ended %.2f ms per frame",
                        double(calls) / gfr, double(ns) / 1e6 / gfr, calls ? double(ns) / double(calls) : 0.0,
                        double(nd::g_close_ns.exchange(0)) / 1e6 / gfr);
                }
                log("nd: texture updates at their source: %llu textures written by their engine function",
                    (unsigned long long)ng::texture_source_writes());
            }
            t0 = now, n0 = n;
            nr::g_exec_ns = nr::g_flip_ns = 0;
        }
    }
    nr::g_frame_executed = false;
}

}  // namespace d1
