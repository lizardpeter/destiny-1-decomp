// The engine's textures (resource types 1 to 3), as native images: its resource callbacks and texture builder
// drive them, a loader thread fills them (assets/texture_asset.h reads the packages' format).
#include "renderer.h"

namespace d1::ng {

// The engine object carries its native texture's id where the console build kept the texture's
// address: word 0 the id, word 1's low byte the mark (0 in every asset as stored: the console's addresses are
// below 2^40). The asset's other words stay as the package stored them.
constexpr uint8_t kEngineTextureMark = 0xD1;

static uint32_t marked_texture(const void* obj) {
    uint32_t w[2];
    std::memcpy(w, obj, 8);
    return (w[1] & 0xFF) == kEngineTextureMark ? w[0] : 0;
}

// Engine thread, inside the engine's resource event (its publication gate held). The asset's
// description is converted once here; the bytes the engine's memory holds now are copied for the
// loader, which detiles them into the native image.
// The object's native texture; made (and the object marked) when make is set and it has none. made: a
// texture the engine made itself, in its format code made_format; else the object is an asset.
// The view of a texture with nothing in it yet: the dummy of its kind.
uint64_t Renderer::dummy_view(const NativeTexture& e) {
    const uint64_t kind = uint64_t(e.asset.desc.sampled);
    return (uint64_t(shader_dim(e.asset.desc.shape)) | kind << 2) << 32 | uint64_t(kind == 0) << 40 | 1ull << 41;
}

Renderer::NativeTexture* Renderer::engine_texture_entry(void* obj, uint32_t handle, bool make, uint32_t& id, const assets::TextureAsset* made, uint32_t made_format) {
    auto* tag = static_cast<uint8_t*>(obj);
    id = marked_texture(obj);
    NativeTexture* e = id && id < kMaxEngineTextures ? ntex[id].load(std::memory_order_acquire) : nullptr;
    if (e && e->handle == handle) return e;
    id = 0;  // (none, or the object holds another resource now)
    if (!make) return nullptr;
    if (!ntex_free.empty()) id = ntex_free.back(), ntex_free.pop_back();
    else if (ntex_next < kMaxEngineTextures) id = ntex_next++;
    else { ++ntex_rejected; return nullptr; }
    e = ntex[id].load(std::memory_order_relaxed);
    if (!e) e = new NativeTexture, ntex[id].store(e, std::memory_order_release);
    ++e->gen;
    e->handle = handle;
    e->top = 0xff;
    e->hi_bound = false;
    e->first = 0, e->dropped = 0;
    e->made = made ? obj : nullptr;
    e->memory = 0;
    e->asset = made ? *made : assets::read_texture_asset(obj);
    e->view.store(dummy_view(*e), std::memory_order_release);  // (until the first upload)
    ++ntex_gen;
    uint32_t w1 = (made_format & 63) << 20 | (made_format >> 8 & 15) << 26;  // (the format, where an asset's header has it)
    if (!made) std::memcpy(&w1, tag + 4, 4);  // (an asset's other bits stay as the package stored them)
    w1 = (w1 & ~0xFFu) | kEngineTextureMark;
    std::memcpy(tag, &id, 4);
    std::memcpy(tag + 4, &w1, 4);
    return e;
}

// A texture the engine makes itself, described at the call: its native texture, the object marked with its id.
// Its contents come from the engine's writes (engine_texture_write); until the first, the dummy view.
// (format: the engine's format code)
bool Renderer::engine_texture_create(void* obj, uint32_t handle, uint32_t format, uint32_t width, uint32_t height, uint32_t mips) {
    if (!ntex_on || !obj || !width || !height || !mips || width > 16384 || height > 16384) return false;
    assets::TextureAsset made;
    if (!assets::made_texture(format, width, height, mips, made)) return false;
    std::unique_lock w(ntex_mu);
    uint32_t id = 0;
    NativeTexture* e = engine_texture_entry(obj, handle, true, id, &made, format);
    if (e) e->hi_bound = true;
    return e != nullptr;
}

void Renderer::engine_texture_event(void* obj, uint32_t handle, TexEvent ev, uint64_t low, uint64_t high) {
    if (!ntex_on || !obj) return;
    const uint64_t t0 = now_ns();
    ++ntex_events;
    uint32_t id = 0;
    NativeTexture* e;
    {
        std::unique_lock w(ntex_mu);
        e = engine_texture_entry(obj, handle, ev == TexEvent::bind || ev == TexEvent::mips, id);
    }
    if (!e || e->made) return;  // (one the engine made: described at its creation, filled by its writes or builds; its
                                // object has none of the asset fields a mip event reads)
    NativeTextureJob j;
    j.tex = id;
    uint64_t memory = 0;
    assets::TextureStorage storage;
    {
        std::unique_lock w(ntex_mu);
        j.gen = e->gen;
        switch (ev) {
        case TexEvent::bind:  // every mip the asset describes, at this memory
            e->memory = low;
            e->hi_bound = true;
            break;
        case TexEvent::repoint:  // the same bytes moved: nothing to upload
            e->memory = low;
            return;
        case TexEvent::mips: {  // the resident chain: the low mips at low, or every mip at high
            if (high) e->memory = high;
            else if (low) e->memory = low;  // (else the top mip released: the low chain stays where it is)
            assets::set_resident_mips(e->asset, high != 0);
            e->hi_bound = high != 0;
            // The engine lets the sharpest mip go for its own memory's sake (the console's). The image has it still, and
            // shows it, until video memory runs short (trim_textures). Wanted again, there is nothing to load.
            if (!high && e->top == 0 && !e->dropped) e->dropped = ++ntex_clock, ++ntex_drops;
            if (high && e->top == 0) e->dropped = 0;
            if (high ? e->top == 0 : e->top <= 1) return;
            break;
        }
        }
        memory = e->memory, j.desc = e->asset.desc, storage = e->asset.storage;
    }
    if (!memory || !assets::stored_layout(j.desc, storage, j.stored)) {
        ++ntex_rejected;
        return;
    }
    // (the engine's event hands its memory over for the call: the loader's copy is taken here)
    if (j.stored.total_size > (256ull << 20) || !guest_readable_range(memory, j.stored.total_size)) { ++ntex_rejected; return; }
    const auto* bytes = reinterpret_cast<const uint8_t*>(memory);
    j.bytes.assign(bytes, bytes + j.stored.total_size);
    ntex_snapshot_ns += now_ns() - t0;
    {
        std::lock_guard lk(ntex_qm);
        ntex_q.push_back(std::move(j));
    }
    ntex_cv.notify_one();
}

// Levels first.. of a texture whose bytes the engine wrote: a flat image of those.
static assets::TextureDesc level_desc(const assets::TextureAsset& a, uint32_t first, uint32_t levels) {
    assets::TextureDesc d = a.desc;
    d.width = std::max(1u, uint32_t(a.full_width) >> first), d.height = std::max(1u, uint32_t(a.full_height) >> first);
    d.depth = d.layers = 1, d.levels = levels, d.shape = VK_IMAGE_VIEW_TYPE_2D;
    return d;
}

// The engine's texture builder composed mips first_level.. of the texture (linear 4x4 blocks, each mip
// after the other, as engine_texture_build_layout lays them out): they go into the native image as
// they are. No tiling; from now on the texture's contents come only from its builds.
void Renderer::engine_texture_built(void* obj, uint32_t handle, const uint8_t* blocks, uint32_t first_level, uint32_t levels) {
    if (!ntex_on || !obj || !levels) return;
    ++ntex_events;
    uint32_t id = 0;
    uint64_t bytes = 0;
    NativeTextureJob j;
    {
        std::unique_lock w(ntex_mu);
        NativeTexture* e = engine_texture_entry(obj, handle, false, id);
        if (!e) return;
        const auto& a = e->asset;
        if (!a.desc.blocks) { ++ntex_rejected; return; }
        for (uint32_t k = 0; k < levels; ++k) bytes += engine_texture_build_mip_bytes(a.desc.element_bytes, a.full_width, a.full_height, first_level + k);
        j.tex = id, j.gen = e->gen, j.first_level = first_level, j.linear = true;
        j.desc = level_desc(a, first_level, levels);
    }
    j.bytes.assign(blocks, blocks + bytes);
    {
        std::lock_guard lk(ntex_qm);
        ntex_q.push_back(std::move(j));
    }
    ntex_cv.notify_one();
}

// The engine wrote rows of a texture it made (rows of row_bytes, stride apart, from the top-left texel of
// level 0): they go into the native image as they are, over what it held. No tiling and no engine memory;
// from now on the texture's contents come only from these writes.
void Renderer::engine_texture_write(const void* obj, const uint8_t* src, uint32_t stride, uint32_t row_bytes, uint32_t rows) {
    if (!ntex_on || !obj) return;
    const uint32_t id = marked_texture(obj);
    if (!id || id >= kMaxEngineTextures) { ++ntex_rejected; return; }
    ++ntex_events;
    NativeTextureJob j;
    {
        std::unique_lock w(ntex_mu);
        NativeTexture* e = ntex[id].load(std::memory_order_acquire);
        if (!e) return;
        const auto& a = e->asset;
        if (a.desc.blocks || !a.desc.element_bytes) { ++ntex_rejected; return; }
        const uint64_t pitch = uint64_t(a.full_width) * a.desc.element_bytes;
        e->written.resize(pitch * a.full_height);
        for (uint32_t y = 0; y < rows && y < a.full_height; ++y)
            std::memcpy(e->written.data() + y * pitch, src + uint64_t(y) * stride, std::min<uint64_t>(row_bytes, pitch));
        j.tex = id, j.gen = e->gen, j.first_level = 0, j.linear = true, j.bytes = e->written, j.desc = level_desc(a, 0, 1);
    }
    {
        std::lock_guard lk(ntex_qm);
        ntex_q.push_back(std::move(j));
    }
    ntex_cv.notify_one();
}

// The texture's view for draws, from its image and resident mips (ntex_mu held exclusively).
void Renderer::native_texture_publish(NativeTexture& e) {
    uint64_t packed = dummy_view(e);
    if (e.img && e.top != 0xff) {
        Image* img = e.img.get();
        const uint32_t first = std::min<uint32_t>(e.top - std::min(e.top, e.first), img->levels - 1);  // (of the image's levels)
        const ViewHandle vh = view(img, e.asset.desc.shape, e.asset.desc.swizzle, first, false);
        packed = uint64_t(vh.id) | uint64_t((vh.dim & 3) | ((vh.kind & 3) << 2)) << 32 | uint64_t(vh.filterable ? 1 : 0) << 40 |
                 1ull << 41;
    }
    if (e.view.exchange(packed, std::memory_order_acq_rel) != packed) ntex_gen.fetch_add(1, std::memory_order_release);
}

// The engine released a package's pool: its textures end. Their slots stop naming the images before
// they are buried (the caller holds the publication gate).
// made: the engine freed the object of a texture it made (tag_object_free): that texture alone ends.
void Renderer::engine_textures_released(uint32_t pool, const void* made) {
    std::vector<std::unique_ptr<Image>> gone;
    {
        std::unique_lock w(ntex_mu);
        const uint32_t one = made ? marked_texture(made) : 0;
        if (made && !one) return;
        for (uint32_t id = made ? one : 1; id < (made ? std::min(one + 1, ntex_next) : ntex_next); ++id) {
            NativeTexture* e = ntex[id].load(std::memory_order_relaxed);
            if (!e || e->handle == UINT32_MAX) continue;
            const int32_t hi = int32_t(e->handle) >> 13;
            if (made ? e->made != made : uint32_t((uint32_t(hi) >> 18 | 0x3FF) & uint32_t(hi)) != pool) continue;
            e->view.store(0, std::memory_order_release);
            if (e->img) gone.push_back(std::move(e->img)), ++ntex_retired;
            e->handle = UINT32_MAX, ++e->gen, e->top = 0xff, e->made = nullptr;
            ntex_free.push_back(id);
        }
        if (!gone.empty()) ++ntex_gen;
    }
    if (gone.empty()) return;
    std::lock_guard lk(m);
    for (auto& img : gone) bury(std::move(img));
}

bool Renderer::engine_texture_resident(const void* obj) {
    const uint32_t id = marked_texture(obj);
    if (!id || id >= kMaxEngineTextures) return false;
    std::shared_lock r(ntex_mu);
    const NativeTexture* e = ntex[id].load(std::memory_order_acquire);
    return e && e->hi_bound;
}

// Native texture loader thread: detile, create the image the first time, upload, publish the view.
// replaced: the image this upload took the place of, buried by the caller after the new view is
// published, so no draw recorded in between can name a buried image.
void Renderer::native_texture_load(NativeTextureJob& j, std::unique_ptr<Image>& replaced) {
    NativeTexture* e = ntex[j.tex].load(std::memory_order_acquire);
    assets::TextureAsset a;  // (as authored)
    {
        std::shared_lock r(ntex_mu);
        if (!e || e->gen != j.gen) return;  // (the id went to another texture)
        a = e->asset;
    }
    const assets::TextureDesc& ts = j.desc;
    const VkFormat f = ts.format;
    const bool is3d = ts.volume(), cube = ts.cube();
    const bool whole = !a.streamed || (ts.width == a.full_width && ts.height == a.full_height);
    const uint32_t dst0 = j.linear ? j.first_level : whole ? 0 : 1;
    const bool authored = a.streamed || j.linear;  // (the image has every authored mip; these are some of them)
    const uint32_t full_w = authored ? a.full_width : ts.width, full_h = authored ? a.full_height : ts.height;
    const uint32_t full_d = is3d ? (a.streamed ? std::max<uint32_t>(1, a.full_depth) : ts.depth) : 1;
    const uint32_t levels = authored ? std::max<uint32_t>(1, a.full_levels) : ts.levels;
    if (!full_w || !full_h || !levels || levels > tiling::kMaxMips || dst0 >= levels) { ++ntex_rejected; return; }
    // Without its sharpest mip an image takes a quarter: so for a chain that has none while memory is tight, and for any
    // streamed texture when it is full. (With room, the whole at once: the mip arrives into it.)
    const nb::Room room = heap.video.room();
    uint32_t first = a.streamed && levels > 1 && room >= (dst0 ? nb::Room::Tight : nb::Room::Full) ? 1 : 0;
    const uint32_t n = std::min(ts.levels, levels - dst0);  // (the builder composes five mips; a texture may have fewer)

    // The levels as plain rows.
    const uint32_t bytes = ts.element_bytes;
    const assets::LinearLevels at = assets::linear_levels(ts);
    static thread_local std::vector<uint8_t> linear;
    linear.resize(at.total);
    if (j.linear) {
        uint64_t from = 0;
        for (uint32_t lv = 0; lv < ts.levels && from + at.size[lv] <= j.bytes.size(); from += at.size[lv], ++lv)
            std::memcpy(linear.data() + at.offset[lv], j.bytes.data() + from, at.size[lv]);
    } else if (assets::unpack_texture(ts, j.stored, at, j.bytes.data(), linear.data())) ++st.mips_filled;

    // Destination levels dst0..dst0+n-1 of the full image. A compressed low descriptor is
    // rounded up to whole blocks, so a source level can be wider than its destination.
    std::vector<uint64_t> doff(n);
    uint64_t dtotal = 0;
    for (uint32_t k = 0; k < n; ++k) {
        const uint32_t dl = dst0 + k;
        const uint32_t sw = ts.elements(std::max(1u, ts.width >> k)), sh = ts.elements(std::max(1u, ts.height >> k));
        const uint32_t dw = ts.elements(std::max(1u, full_w >> dl)), dh = ts.elements(std::max(1u, full_h >> dl));
        const uint32_t ss = is3d ? std::max(1u, ts.depth >> k) : ts.layers;
        const uint32_t ds = is3d ? std::max(1u, full_d >> dl) : ts.layers;
        if (sw < dw || sh < dh || ss != ds) { ++ntex_rejected; return; }
        doff[k] = dtotal;
        dtotal += (uint64_t(dw) * dh * bytes * ds + 15) & ~15ull;
    }

    // The table lock is held only to look up and to publish; draws resolve views through it.
    std::lock_guard lk(m);
    Recorder* const previous = tr;
    struct Restore { Recorder* p; ~Restore() { tr = p; } } restore{previous};
    tr = &up_rec;
    up_rec.lr = true;
    if (up_rec.cur == UINT32_MAX) up_rec.submit_no = submit_seq.load(), begin_record();
    if (up_rec.cur == UINT32_MAX) { ++ntex_rejected; return; }
    Image* target = nullptr;
    {
        std::shared_lock r(ntex_mu);
        if (e->gen != j.gen) return;
        Image* const cur = e->img.get();
        const auto fits = [&](uint32_t k) {
            return cur->w == std::max(1u, full_w >> k) && cur->h == std::max(1u, full_h >> k) && cur->d == (is3d ? std::max(1u, full_d >> k) : full_d) && cur->levels == levels - k;
        };
        if (cur && cur->format == f && cur->layers == ts.layers && cur->cube == cube && cur->is3d == is3d && fits(e->first) && (dst0 >= e->first || first))
            target = cur, first = e->first;
    }
    std::unique_ptr<Image> fresh;
    if (!target) {
        const auto make = [&](uint32_t k) {
            return make_image(f, std::max(1u, full_w >> k), std::max(1u, full_h >> k), is3d ? std::max(1u, full_d >> k) : full_d, ts.layers, levels - k, cube, is3d, false, false);
        };
        fresh = make(first);
        if (!fresh && !first && a.streamed && levels > 1) fresh = make(first = 1);  // (no memory for the whole)
        if (!fresh) { ++ntex_rejected; return; }
        target = fresh.get();
    }
    Buffer sb;
    const bool prefer_own = (ring_head - ring_oldest) + dtotal > (ring.size / 2);
    uint64_t base_off = prefer_own ? UINT64_MAX : ring_alloc(std::max<uint64_t>(dtotal, 16), 256);
    const bool own = base_off == UINT64_MAX;
    if (!own) sb = ring, sb.map = ring.map + base_off;
    else sb = make_buffer(std::max<uint64_t>(dtotal, 16), VK_BUFFER_USAGE_TRANSFER_SRC_BIT, true), base_off = 0;
    if (!sb.map) { if (fresh) bury(std::move(fresh)); ++ntex_rejected; return; }
    std::vector<VkBufferImageCopy> regions(n);
    for (uint32_t k = 0; k < n; ++k) {
        const uint32_t dl = dst0 + k;
        const uint32_t sw = ts.elements(std::max(1u, ts.width >> k)), sh = ts.elements(std::max(1u, ts.height >> k));
        const uint32_t dw = ts.elements(std::max(1u, full_w >> dl)), dh = ts.elements(std::max(1u, full_h >> dl));
        const uint32_t slices = is3d ? std::max(1u, full_d >> dl) : ts.layers;
        const uint8_t* src = linear.data() + at.offset[k];
        uint8_t* dst = sb.map + doff[k];
        if (sw == dw && sh == dh) std::memcpy(dst, src, uint64_t(dw) * dh * bytes * slices);
        else for (uint32_t z = 0; z < slices; ++z)
            for (uint32_t y = 0; y < dh; ++y)
                std::memcpy(dst + (uint64_t(z) * dh + y) * dw * bytes, src + (uint64_t(z) * sh + y) * sw * bytes,
                            uint64_t(dw) * bytes);
        VkBufferImageCopy& r = regions[k];
        if (dl < first) continue;  // (a mip the image is without)
        r.bufferOffset = base_off + doff[k];
        r.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, dl - first, 0, is3d ? 1u : ts.layers};
        r.imageExtent = {std::max(1u, full_w >> dl), std::max(1u, full_h >> dl), is3d ? std::max(1u, full_d >> dl) : 1u};
    }
    before_upload(target);
    const uint32_t without = first > dst0 ? first - dst0 : 0;
    vkCmdCopyBufferToImage(rc().cmd, sb.buf, target->image, VK_IMAGE_LAYOUT_GENERAL, n - without, regions.data() + without);
    if (own) subs[rc().cur].staging.push_back(sb);
    flush_uploads();
    std::unique_ptr<Image>& old = replaced;
    {
        std::unique_lock w(ntex_mu);
        if (e->gen != j.gen) {  // (released meanwhile: the new image goes with it)
            old = std::move(fresh);
            return;
        }
        if (fresh) {
            old = std::move(e->img);
            e->img = std::move(fresh);
            ++ntex_created;
        }
        e->first = uint8_t(first), e->top = uint8_t(std::max(dst0, first));
        native_texture_publish(*e);
    }
    if (old) ++ntex_retired;
    ++ntex_uploads;
    ntex_bytes += dtotal;
}

// The loader's thread: the engine's textures as they come, and between them the video memory's limit.
void Renderer::texture_loader() {
    uint64_t looked = 0;
    for (;;) {
        NativeTextureJob j;
        {
            std::unique_lock lk(ntex_qm);
            ntex_cv.wait_for(lk, std::chrono::milliseconds(250), [&] { return !ntex_q.empty(); });
            if (!ntex_q.empty()) j = std::move(ntex_q.front()), ntex_q.pop_front();
        }
        const uint64_t t0 = now_ns();
        if (t0 - looked > 250'000'000) looked = t0, trim_textures();
        if (!j.tex) continue;
        std::unique_ptr<Image> replaced;
        native_texture_load(j, replaced);  // (publishes the texture's new view)
        ntex_ns += now_ns() - t0;
        if (replaced) { std::lock_guard lk(m); bury(std::move(replaced)); }
    }
}

// Past the video memory's limit: images made again without their sharpest mip (a quarter of the memory), those the engine
// has let go first, the longest ago before the others; then, when memory is full, those it still wants. The copies run
// ahead of every list submitted later; the old image goes once the GPU is done with it. A mip trimmed and wanted again
// comes back with the engine's next event for it.
void Renderer::trim_textures() {
    std::lock_guard lk(m);
    heap.poll();
    uint64_t excess = heap.video.excess();
    if (!excess) return;
    struct Candidate { uint64_t order; uint32_t id, gen; Image* img; };
    std::vector<Candidate> found;
    {
        std::shared_lock r(ntex_mu);
        for (uint32_t id = 1; id < ntex_next; ++id) {
            const NativeTexture* e = ntex[id].load(std::memory_order_relaxed);
            if (!e || !e->img || !e->asset.streamed || e->first || e->top == 0xff || e->img->levels < 2) continue;
            if (e->top == 0 && !e->dropped && heap.video.room() < nb::Room::Full) continue;
            // (first the images whose sharpest mip never came: nothing is lost)
            found.push_back({e->top ? 0 : e->dropped ? e->dropped : UINT64_MAX - e->img->mem.size, id, e->gen, e->img.get()});
        }
    }
    std::sort(found.begin(), found.end(), [](const Candidate& a, const Candidate& b) { return a.order < b.order; });
    if (found.size() > 256) found.resize(256);  // (at a look: the memory comes back a few frames on, and is counted then)
    Recorder* const previous = upload_list();
    if (!found.empty() && rc().cur != UINT32_MAX) {
        flush_uploads(), barrier();
        for (const Candidate& c : found) {
            if (!excess) break;
            Image& o = *c.img;
            auto small = make_image(o.format, std::max(1u, o.w >> 1), std::max(1u, o.h >> 1), o.is3d ? std::max(1u, o.d >> 1) : o.d, o.layers, o.levels - 1,
                                    o.cube, o.is3d, false, false);
            if (!small) break;
            before_upload(small.get());
            VkImageCopy r[tiling::kMaxMips]{};
            for (uint32_t k = 0; k < small->levels; ++k) {
                r[k].srcSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, k + 1, 0, o.is3d ? 1u : o.layers};
                r[k].dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, k, 0, o.is3d ? 1u : o.layers};
                r[k].extent = {std::max(1u, small->w >> k), std::max(1u, small->h >> k), o.is3d ? std::max(1u, small->d >> k) : 1u};
            }
            vkCmdCopyImage(rc().cmd, o.image, VK_IMAGE_LAYOUT_GENERAL, small->image, VK_IMAGE_LAYOUT_GENERAL, small->levels, r);
            const uint64_t back = o.mem.size - std::min(o.mem.size, small->mem.size);
            {
                std::unique_lock w(ntex_mu);
                NativeTexture& e = *ntex[c.id].load(std::memory_order_relaxed);
                if (e.gen != c.gen || e.img.get() != c.img) { bury(std::move(small)); continue; }  // (released meanwhile)
                std::swap(e.img, small);
                e.first = 1, e.top = std::max<uint8_t>(e.top, 1), e.dropped = 0;
                native_texture_publish(e);
            }
            bury(std::move(small));
            excess -= std::min(excess, back), ++ntex_trimmed;
        }
        flush_uploads();
    }
    tr = previous;
}

void Renderer::print_texture_stats() {
    size_t live = 0, kept = 0, without = 0, streamed = 0, sharp = 0;
    uint64_t kept_bytes = 0;
    {
        std::shared_lock lk(ntex_mu);
        for (uint32_t id = 1; id < ntex_next; ++id) {
            const NativeTexture* e = ntex[id].load(std::memory_order_relaxed);
            if (!e || !e->img) continue;
            ++live, without += e->first != 0;
            if (e->asset.streamed) ++streamed, sharp += e->top == 0;
            if (e->dropped) ++kept, kept_bytes += e->img->mem.size / 4 * 3;
        }
    }
    const auto n = [](std::atomic<uint64_t>& v) { return (unsigned long long)v.exchange(0); };
    log("native renderer: engine textures: %zu live, %llu events, %llu uploads (%.1f MiB), %llu images created, %llu retired, %llu rejected | "
        "loader %.1f ms, engine-thread copies %.1f ms", live, n(ntex_events), n(ntex_uploads), double(ntex_bytes.exchange(0)) / 1048576.0,
        n(ntex_created), n(ntex_retired), n(ntex_rejected), double(ntex_ns.exchange(0)) / 1e6, double(ntex_snapshot_ns.exchange(0)) / 1e6);
    static constexpr const char* rooms[] = {"room to spare", "tight", "over the limit", "full"};
    log("native renderer: video memory: %.0f of %.0f MiB (%s) | streamed textures: %zu, %zu with their sharpest mip; the engine let %llu go, "
        "%zu kept (%.0f MiB); %llu trimmed, %zu without", double(heap.video.used()) / 1048576.0, double(heap.video.limit()) / 1048576.0,
        rooms[int(heap.video.room())], streamed, sharp, n(ntex_drops), kept, double(kept_bytes) / 1048576.0, n(ntex_trimmed), without);
}

}  // namespace d1::ng
