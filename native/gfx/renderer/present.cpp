// Frames: shown in the window, ended, and written to files when asked.
#include "renderer.h"

namespace d1::ng {

bool Renderer::make_swapchain(uint32_t w, uint32_t h) {
    if (!sc.surface) {
        WindowHandles wh;
        if (!opt.window_handles || !opt.window_handles(wh) ||
            !sc.open(ctx, wh.type == WindowHandles::kWin32 ? WindowSystem::Win32 : WindowSystem::Xlib, wh.display, wh.window)) {
            sc.failed = true;
            return false;
        }
    }
    if (sc.exclusive) destroy_swapchain(true);  // (gives the display back before it is asked for again)
    const VkSwapchainKHR made = sc.make(ctx, w, h);
    destroy_swapchain(true);
    if (!made) return false;
    sc.adopt(ctx, made, opt.frames_in_flight);
    for (VkImage x : sc.images) {
        Image& t = *sc.targets.emplace_back(std::make_unique<Image>());
        t.image = x, t.format = sc.format.format, t.w = sc.extent.width, t.h = sc.extent.height;
        t.att_aspect = VK_IMAGE_ASPECT_COLOR_BIT, t.swap = 1;
    }
    return true;
}

void Renderer::destroy_swapchain(bool keep_surface) {
    if (sc.chain) wait_idle(), vkDeviceWaitIdle(ctx.device);
    sc.output.forget_targets(ctx.device);
    for (auto& t : sc.targets) t->image = VK_NULL_HANDLE, images.destroy(*t);  // (its views; the image is the swapchain's)
    sc.targets.clear(), sc.settled = false;
    if (keep_surface) sc.retire(ctx);
    else sc.close(ctx);
}

// One of the window's images, waited for as long as `patience` (ns). (The swapchain and the queue are only used on this
// thread: the lock is released while presentation may block, so the engine's threads keep recording.)
bool Renderer::acquire(uint64_t patience, nb::WindowFrames::Frame& got) {
    // (a semaphore can't be acquired with while a wait on it is pending: by the submissions finished, not by frames)
    got.ticket = sc.frames.ticket(serial_done);
    if (got.ticket == nb::WindowFrames::kNone) {
        if (!patience) return false;
        if (const uint64_t s = sc.frames.oldest_wait()) wait_serial(s);
        if ((got.ticket = sc.frames.ticket(serial_done)) == nb::WindowFrames::kNone) return false;
    }
    const uint64_t begin = now_ns();
    m.unlock();
    const bool taken = sc.acquire(ctx, patience, got);
    const uint64_t ns = now_ns() - begin;
    m.lock();
    st.t_acquire += ns;
    st.max_acquire = std::max(st.max_acquire, ns);
    if (!taken) sc.frames.over(got.ticket);
    return taken;
}

// The window's image for a frame that begins in `display`, when it can be rendered there: the same size, no brightness
// curve to put over it, the window not changing, and an image at hand (the last frame shown took one for this one: nothing
// waits here). It starts black, on the list ahead of the frame's own; that list waits for the display to be done with it.
Image* Renderer::window_target(uint32_t display, uint32_t w, uint32_t h) {
    if (display >= nb::WindowFrames::kDisplays) return nullptr;
    if (Image* const begun = sc.drawn(display)) return begun;
    if (!sc.settled || sc.extent.width != w || sc.extent.height != h || g_display_gamma != 1.0f) return nullptr;
    Recorder* const previous = upload_list();
    std::optional<nb::WindowFrames::Frame> f;
    if (up_rec.cur != UINT32_MAX) f = sc.frames.next();
    if (f) {
        Image* const t = sc.targets[f->image].get();
        t->base = nb::display_base(display);
        DisplayOutput::transition(rc().cmd, t->image, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_GENERAL);
        before_upload(t);
        DisplayOutput::black(rc().cmd, t->image, VK_IMAGE_LAYOUT_GENERAL);
        flush_uploads();
        up_tickets.push_back(f->ticket);
        sc.frames.draws(display, *f);
    }
    tr = previous;
    return f ? sc.targets[f->image].get() : nullptr;
}

// The upload list, with the window's images that begin a frame on it.
void Renderer::submit_acquired(uint32_t i) {
    std::vector<VkSemaphoreSubmitInfo> waits;
    for (const uint32_t t : up_tickets) waits.push_back(sc.wait_for(t)), sc.frames.waited(t, serial_next);
    submit_sub(i, waits.data(), nullptr, uint32_t(waits.size()));
    up_tickets.clear();
}

// The engine's finished frame to the window: it is there already, or goes there now, letterboxed to keep its aspect ratio.
void Renderer::present(uint64_t addr) {
    if (sc.failed || !opt.window_size) return;
    const uint32_t display = nb::display_of(addr);
    Image *const drawn = sc.drawn(display), *const src = drawn ? drawn : reinterpret_cast<Image*>(nb::display_image(display));
    if (!src) return;
    uint32_t ww = 0, wh = 0;
    opt.window_size(ww, wh);
    // A swapchain another is to take the place of stays until the frames begun in its images are over.
    const bool changing = !ww || !wh || sc.wants_surface() || sc.stale(ww, wh);
    sc.settled = !changing && sc.drawable;
    if (!drawn && changing) {
        if (!ww || !wh || sc.frames.any_drawn()) return;  // (minimised, or a frame or two)
        if (sc.wants_surface()) destroy_swapchain(false);
        if (!make_swapchain(ww, wh)) return;
        sc.settled = sc.drawable;
    }
    if (!up_tickets.empty()) submit_recorded(UINT32_MAX);  // (a frame that drew nothing: its image's beginning)
    begin_record();
    if (rc().cur == UINT32_MAX) return;  // (before an image is acquired: it couldn't be given back)
    nb::WindowFrames::Frame f;
    if (drawn) f = *sc.frames.drawn(display), sc.frames.ends(display);
    else if (const auto ahead = sc.frames.next()) f = *ahead;
    else if (!acquire(1'000'000'000, f)) return submit();
    end_pass();
    to_copy(src, nullptr);  // (what rendered it, before it is shown or read)
    const DisplayOutput::Target window{sc.images[f.image], sc.format.format, sc.extent, sc.hdr10 ? std::max(nb::window_wish().hdr_white.load(), 80.0f) : 0};
    if (drawn) ++sc.drawn_frames, sc.output.finish(ctx, rc().cmd, window, uint32_t(sc.acquired.size()));
    else {
        ++sc.put_frames;
        const bool plain = g_display_gamma == 1.0f;
        if (!plain) barrier();  // (sampled)
        if (!plain || sc.hdr10) rc().dstate.valid = false;  // (its own pipeline and dynamic state)
        const bool shown = sc.output.record(ctx, pcache, rc().cmd,
                         {src->image, plain ? VK_NULL_HANDLE : view(src, VK_IMAGE_VIEW_TYPE_2D, {}, 0, false).view, src->w, src->h},
                         window, g_display_gamma, f.ticket, uint32_t(sc.acquired.size()));
        if (static bool told = false; !shown && !std::exchange(told, true)) log("native renderer: BLOCKER: the brightness setting or the HDR10 picture can't be drawn");
    }
    const VkSemaphoreSubmitInfo wait = sc.wait_for(f.ticket), signal = sc.signal_of(f.image);
    submit(drawn ? nullptr : &wait, &signal);
    if (!drawn) sc.frames.waited(f.ticket, serial_next - 1);
    const uint64_t present_begin = now_ns();
    m.unlock();
    const bool shown = sc.show(ctx.queue, f.image);
    const uint64_t present_ns = now_ns() - present_begin;
    m.lock();
    st.t_present_call += present_ns;
    st.max_present_call = std::max(st.max_present_call, present_ns);
    // Images for the frames that begin before the next one is shown, if the display has them free now.
    sc.settled &= shown, sc.frames.over(f.ticket);
    while (sc.settled && src->w == sc.extent.width && src->h == sc.extent.height && sc.frames.wants_more() && acquire(0, f)) sc.frames.acquired(f);
}

// End of a frame: limit how far the CPU runs ahead, and housekeeping.
void Renderer::end_frame() {
    const uint64_t frame_end_begin = now_ns();
    frame_ends.push_back(serial_next - 1);
    while (frame_ends.size() > opt.frames_in_flight) {
        // (with m held by the caller: released while waiting, so lists keep being recorded)
        if (serial_done < frame_ends.front()) {
            VkSemaphoreWaitInfo wi{VK_STRUCTURE_TYPE_SEMAPHORE_WAIT_INFO};
            wi.semaphoreCount = 1, wi.pSemaphores = &timeline, wi.pValues = &frame_ends.front();
            const uint64_t tw = now_ns();
            m.unlock();
            vkWaitSemaphores(ctx.device, &wi, UINT64_MAX);
            m.lock();
            st.t_wait += now_ns() - tw;
        }
        wait_serial(frame_ends.front());
        frame_ends.pop_front();
    }
    retire_completed();
    // Use elapsed wall time, not frame count: a 30-frame interval was only 250 ms
    // at 120 FPS. Never serialize concurrently with loader pipeline construction.
    const uint64_t now = now_ns();
    if (st.frames >= 30 && (!pcache_last_attempt_ns || now - pcache_last_attempt_ns >= 10000000000ull)) {
        std::unique_lock lk(pipe_m, std::try_to_lock);
        if (lk.owns_lock() && (pipelines_built.load(std::memory_order_relaxed) != specs_saved_pipelines ||
                               !shaders_made.empty())) {
            pcache_last_attempt_ns = now;
            save_pipeline_specs();
            const uint64_t ns = now_ns() - now;
            st.t_cache_save += ns;
            st.max_cache_save = std::max(st.max_cache_save, ns);
        }
    }
    const uint64_t ns = now_ns() - frame_end_begin;
    st.t_frame_end += ns;
    st.max_frame_end = std::max(st.max_frame_end, ns);
}

// Reads an image back and writes it as a PPM (8-bit; float formats are clamped to [0, 1],
// depth is shown as gray).
bool Renderer::save_image(Image* img, const char* path) {
    uint32_t bpp = 0;
    switch (img->format) {
    case VK_FORMAT_R8G8B8A8_UNORM: case VK_FORMAT_R8G8B8A8_SRGB: case VK_FORMAT_B8G8R8A8_UNORM:
    case VK_FORMAT_B8G8R8A8_SRGB: case VK_FORMAT_A2B10G10R10_UNORM_PACK32: case VK_FORMAT_B10G11R11_UFLOAT_PACK32:
    case VK_FORMAT_R32_SFLOAT: case VK_FORMAT_R16G16_SFLOAT: case VK_FORMAT_R16G16_UNORM: case VK_FORMAT_D32_SFLOAT:
    case VK_FORMAT_D32_SFLOAT_S8_UINT: case VK_FORMAT_R32_UINT:
        bpp = 4;
        break;
    case VK_FORMAT_R16G16B16A16_SFLOAT: case VK_FORMAT_R32G32_SFLOAT: bpp = 8; break;
    case VK_FORMAT_R8_UNORM: bpp = 1; break;
    case VK_FORMAT_R16_SFLOAT: case VK_FORMAT_R16_UNORM: case VK_FORMAT_R8G8_UNORM: bpp = 2; break;
    case VK_FORMAT_R32G32B32A32_SFLOAT: bpp = 16; break;
    default: return false;
    }
    const uint32_t w = img->w, h = img->h;
    Buffer rb = make_buffer(uint64_t(w) * h * bpp, VK_BUFFER_USAGE_TRANSFER_DST_BIT, true);
    if (!rb.map) return false;
    begin_record();
    VkBufferImageCopy r{};
    r.imageSubresource = {img->depth ? VkImageAspectFlags(VK_IMAGE_ASPECT_DEPTH_BIT) : VkImageAspectFlags(VK_IMAGE_ASPECT_COLOR_BIT), 0, 0, 1};
    r.imageExtent = {w, h, 1};
    to_copy(img, nullptr);
    vkCmdCopyImageToBuffer(rc().cmd, img->image, rc().sync.layout(img), rb.buf, 1, &r);
    submit_and_wait();
    auto half = [](uint16_t hv) {
        const uint32_t e = hv >> 10 & 0x1F, m = hv & 0x3FF;
        float f = e == 0 ? m / 16777216.0f : e == 31 ? 65504.0f : std::ldexp(1.0f + m / 1024.0f, int(e) - 15);
        return (hv & 0x8000) ? -f : f;
    };
    auto u8 = [](float f) { return uint8_t(std::clamp(f, 0.0f, 1.0f) * 255.0f + 0.5f); };
    FILE* f = std::fopen(path, "wb");
    if (!f) {
        free_buffer(rb);
        return false;
    }
    std::fprintf(f, "P6 %u %u 255\n", w, h);
    std::vector<uint8_t> row(size_t(w) * 3);
    for (uint32_t y = 0; y < h; ++y) {
        const uint8_t* src = rb.map + size_t(y) * w * bpp;
        for (uint32_t x = 0; x < w; ++x) {
            const uint8_t* p = src + size_t(x) * bpp;
            uint8_t c[3] = {};
            uint32_t v32;
            std::memcpy(&v32, p, std::min(bpp, 4u));
            switch (img->format) {
            case VK_FORMAT_B8G8R8A8_UNORM: case VK_FORMAT_B8G8R8A8_SRGB: c[0] = p[2], c[1] = p[1], c[2] = p[0]; break;
            case VK_FORMAT_R8G8B8A8_UNORM: case VK_FORMAT_R8G8B8A8_SRGB: c[0] = p[0], c[1] = p[1], c[2] = p[2]; break;
            case VK_FORMAT_R8_UNORM: c[0] = c[1] = c[2] = p[0]; break;
            case VK_FORMAT_R8G8_UNORM: c[0] = p[0], c[1] = p[1]; break;
            case VK_FORMAT_A2B10G10R10_UNORM_PACK32:
                c[0] = uint8_t((v32 & 0x3FF) >> 2), c[1] = uint8_t((v32 >> 10 & 0x3FF) >> 2), c[2] = uint8_t((v32 >> 20 & 0x3FF) >> 2);
                break;
            case VK_FORMAT_B10G11R11_UFLOAT_PACK32: {
                auto f11 = [&](uint32_t v, int mbits) {
                    const uint32_t e = v >> mbits, m = v & ((1u << mbits) - 1);
                    return e == 0 ? 0.0f : std::ldexp(1.0f + float(m) / float(1u << mbits), int(e) - 15);
                };
                c[0] = u8(f11(v32 & 0x7FF, 6)), c[1] = u8(f11(v32 >> 11 & 0x7FF, 6)), c[2] = u8(f11(v32 >> 22 & 0x3FF, 5));
                break;
            }
            case VK_FORMAT_R16G16B16A16_SFLOAT: {
                uint16_t hv[3];
                std::memcpy(hv, p, 6);
                c[0] = u8(half(hv[0])), c[1] = u8(half(hv[1])), c[2] = u8(half(hv[2]));
                break;
            }
            case VK_FORMAT_R16G16_SFLOAT: {
                uint16_t hv[2];
                std::memcpy(hv, p, 4);
                c[0] = u8(half(hv[0])), c[1] = u8(half(hv[1]));
                break;
            }
            case VK_FORMAT_R16_SFLOAT: {
                uint16_t hv;
                std::memcpy(&hv, p, 2);
                c[0] = c[1] = c[2] = u8(half(hv));
                break;
            }
            case VK_FORMAT_R16_UNORM: c[0] = c[1] = c[2] = p[1]; break;
            case VK_FORMAT_R16G16_UNORM: c[0] = p[1], c[1] = p[3]; break;
            case VK_FORMAT_R32_SFLOAT: case VK_FORMAT_D32_SFLOAT: case VK_FORMAT_D32_SFLOAT_S8_UINT: {
                float fv;
                std::memcpy(&fv, p, 4);
                c[0] = c[1] = c[2] = u8(fv);
                break;
            }
            case VK_FORMAT_R32_UINT: c[0] = p[0], c[1] = p[1], c[2] = p[2]; break;
            case VK_FORMAT_R32G32_SFLOAT: {
                float fv[2];
                std::memcpy(fv, p, 8);
                c[0] = u8(fv[0]), c[1] = u8(fv[1]);
                break;
            }
            case VK_FORMAT_R32G32B32A32_SFLOAT: {
                float fv[3];
                std::memcpy(fv, p, 12);
                c[0] = u8(fv[0]), c[1] = u8(fv[1]), c[2] = u8(fv[2]);
                break;
            }
            default: break;
            }
            std::memcpy(&row[size_t(x) * 3], c, 3);
        }
        std::fwrite(row.data(), 1, row.size(), f);
    }
    std::fclose(f);
    free_buffer(rb);
    return true;
}

void Renderer::dump(uint64_t addr, uint32_t, uint32_t, uint64_t frame) {
    if (!opt.frames_dir) return;
    char path[512];
    const uint32_t display = nb::display_of(addr);
    if (Image* const disp = sc.drawn(display) ? sc.drawn(display) : reinterpret_cast<Image*>(nb::display_image(display))) {
        std::snprintf(path, sizeof path, "%s/f%06llu.ppm", opt.frames_dir, (unsigned long long)frame);
        save_image(disp, path);
    }
    // D1_NG_TARGETS: every render target this frame used, in creation order
    if (opt.dump_targets) {
        int n = 0;
        static const uint64_t max_pix = std::getenv("D1_NG_TARGETS_MAXPIX") ? std::strtoull(std::getenv("D1_NG_TARGETS_MAXPIX"), nullptr, 10) : ~0ull;
        static const std::vector<uint64_t> only = [] {  // D1_NG_TARGETS_BASES=<hex>,..: just these
            std::vector<uint64_t> v;
            if (const char* e = std::getenv("D1_NG_TARGETS_BASES"))
                for (const char* p = e; *p;) {
                    char* end;
                    v.push_back(std::strtoull(p, &end, 16));
                    p = *end ? end + 1 : end;
                }
            return v;
        }();
        for (auto& [k, img] : targets)
            if (img && img->last_used > frame_first_submit && uint64_t(img->w) * img->h <= max_pix && !img->is3d &&
                (only.empty() || std::find(only.begin(), only.end(), img->base) != only.end())) {
                std::snprintf(path, sizeof path, "%s/f%06llu_rt%02d_%llx_%ux%u_f%d.ppm", opt.frames_dir,
                              (unsigned long long)frame, n++, (unsigned long long)img->base, img->w, img->h,
                              int(img->format));
                save_image(img.get(), path);
            }
    }
    frame_first_submit = submit_seq.load();
}

}  // namespace d1::ng
