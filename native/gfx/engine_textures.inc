// Engine textures (resource types 1-3) as native textures: the part of the Vulkan backend that the
// engine's texture resource callbacks and texture builder drive (docs/native-port-plan.md, "Native
// backend", step 1). Member functions of nrender.cpp's Renderer, compiled with it (#include) until the
// backend's infrastructure leaves nrender.cpp; not part of the capture-and-replay translator, kept in
// its own file so it survives the translator's removal (moved here at the owner's request, 2026-12-16).

static bool native_texture_surface(const fmt::TSharp& ts, const fmt::FormatInfo& fi, tiling::Surface& sf) {
    if (!ts.base || !fi.bpp || fi.bpp % 8 || fi.bpp == 96 || ts.width > 16384 || ts.height > 16384) return false;
    const bool is3d = ts.type == 10, cube = ts.type == 11;
    sf.tile_mode = ts.tiling; sf.bpp = fi.bpp; sf.block = fi.block; sf.pow2 = ts.pow2;
    sf.width = ts.width; sf.height = ts.height; sf.pitch = ts.pitch;
    sf.depth = is3d ? ts.depth : 1;
    sf.layers = (ts.type == 12 || ts.type == 13 || cube) ? ts.last_array + 1 : 1;
    if (cube) sf.layers = std::max(6u, sf.layers - sf.layers % 6);
    sf.stored_layers = cube ? ts.depth * 6u : (ts.type == 12 || ts.type == 13) ? ts.depth : 1u;
    sf.levels = std::min(ts.last_level + 1, tiling::kMaxMips);
    tiling::layout(sf);
    return sf.total_size != 0;
}

// The engine object carries its native texture's id where the console build kept the T#'s base
// address: word 0 the id, word 1's base-high byte the mark (0 in every console T#: GPU addresses are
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
// The object's native texture; made (and the object marked) when make is set and it has none. given: the
// description of a texture the engine made itself (no T# exists for it); else an asset, its T# game data.
Renderer::NativeTexture* Renderer::engine_texture_entry(void* obj, uint32_t handle, bool make, uint32_t& id, const fmt::TSharp* given) {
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
    e->made = given ? obj : nullptr;
    if (given) {  // (a texture the engine described at its creation: no T# exists)
        e->desc = *given;
    } else {  // the asset's description (game data: the package's words, which the console build gave the GPU)
        uint32_t words[8];
        std::memcpy(words, tag, 32);
        e->desc = fmt::decode_tsharp(words);
    }
    e->dim = tex_dim(e->desc.type);
    if (!given) {  // (an asset: its object goes on past the description)
        std::memcpy(&e->full_w, tag + 0x28, 2);
        std::memcpy(&e->full_h, tag + 0x2a, 2);
        std::memcpy(&e->full_d, tag + 0x2c, 2);
        e->full_mips = tag[0x31];
        e->streamed = tag[0x34] != 0 && e->full_mips > 1;
    } else {  // (its object is the description alone)
        e->full_w = uint16_t(e->desc.width), e->full_h = uint16_t(e->desc.height), e->full_d = uint16_t(std::max(1u, e->desc.depth));
        e->full_mips = uint8_t(e->desc.last_level + 1), e->streamed = false;
    }
    const uint8_t kind = e->desc.nfmt == 4 ? 1u : e->desc.nfmt == 5 ? 2u : 0u;
    e->view.store(uint64_t((int(e->dim) & 3) | kind << 2) << 32 | uint64_t(kind == 0) << 40 | 1ull << 41,
                  std::memory_order_release);  // (the dummy view until the first upload)
    ++ntex_gen;
    uint32_t w1 = e->desc.dfmt << 20 | e->desc.nfmt << 26;  // (the format, where an asset's description has it)
    if (!given) std::memcpy(&w1, tag + 4, 4);  // (an asset's other bits stay as the package stored them)
    w1 = (w1 & ~0xFFu) | kEngineTextureMark;
    std::memcpy(tag, &id, 4);
    std::memcpy(tag + 4, &w1, 4);
    return e;
}

// A texture the engine makes itself, described at the call: its native texture, the object marked with its id.
// Its contents come from the engine's writes (engine_texture_write); until the first, the dummy view.
// (format: the engine's data format, laid out as the native texture keeps a description: linear, no base)
bool Renderer::engine_texture_create(void* obj, uint32_t handle, uint32_t format, uint32_t width, uint32_t height, uint32_t mips) {
    if (!ntex_on || !obj || !width || !height || !mips || width > 16384 || height > 16384) return false;
    fmt::TSharp desc{};
    desc.dfmt = format & 63, desc.nfmt = (format >> 8) & 15, desc.dst_sel = (format >> 12) & 0xFFF;
    desc.width = width, desc.height = height, desc.depth = 1, desc.pitch = width;
    desc.last_level = mips - 1, desc.type = height == 1 ? 8 : 9, desc.tiling = 8;
    if (fmt::vk_format(desc.dfmt, desc.nfmt) == VK_FORMAT_UNDEFINED || !fmt::data_format(desc.dfmt).bpp) return false;
    std::unique_lock w(ntex_mu);
    uint32_t id = 0;
    NativeTexture* e = engine_texture_entry(obj, handle, true, id, &desc);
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
    {
        std::unique_lock w(ntex_mu);
        j.gen = e->gen;
        switch (ev) {
        case TexEvent::bind:  // every mip the asset describes, at this memory
            e->desc.base = low;
            e->hi_bound = true;
            break;
        case TexEvent::repoint:  // the same bytes moved: nothing to upload
            e->desc.base = low;
            return;
        case TexEvent::mips: {  // the resident chain: the low mips at low, or every mip at high
            if (!low && !high) low = e->desc.base;  // (the top mip released: the low chain stays where it is)
            const auto plan = binding::mip_plan(obj, low, high);
            e->desc.base = plan.base;
            e->desc.width = plan.width, e->desc.height = plan.height, e->desc.depth = std::max(1u, plan.depth);
            e->desc.pitch = 0;  // (laid out for these dimensions, as the engine's constructor does)
            e->desc.last_level = plan.levels ? plan.levels - 1 : 0;
            e->desc.base_level = 0, e->desc.min_lod = 0;
            e->hi_bound = high != 0;
            if (!high && e->top != 0xff && e->top <= 1) {  // (the top mip dropped: mips 1.. stay as they are)
                if (e->top == 0) e->top = 1, ++ntex_drops, native_texture_publish(*e);
                return;
            }
            break;
        }
        }
        j.ts = e->desc;
    }
    const auto fi = fmt::data_format(j.ts.dfmt);
    tiling::Surface sf;
    if (!native_texture_surface(j.ts, fi, sf) || fmt::vk_format(j.ts.dfmt, j.ts.nfmt) == VK_FORMAT_UNDEFINED) {
        ++ntex_rejected;
        return;
    }
    // (the engine's event hands its memory over for the call: the loader's copy is taken here)
    if (sf.total_size > (256ull << 20) || !guest_readable_range(j.ts.base, sf.total_size)) { ++ntex_rejected; return; }
    const auto* bytes = reinterpret_cast<const uint8_t*>(j.ts.base);
    j.tiled.assign(bytes, bytes + sf.total_size);
    ntex_snapshot_ns += now_ns() - t0;
    {
        std::lock_guard lk(ntex_qm);
        ntex_q.push_back(std::move(j));
    }
    ntex_cv.notify_one();
}

// The engine's texture builder composed mips first_level.. of the texture (linear 4x4 blocks, each mip
// after the other, as engine_texture_build_layout lays them out): they go into the native image as
// they are. No tiling; from now on the texture's contents come only from its builds.
void Renderer::engine_texture_built(void* obj, uint32_t handle, const uint8_t* blocks, uint32_t first_level, uint32_t levels) {
    if (!ntex_on || !obj || !levels) return;
    ++ntex_events;
    uint32_t id = 0;
    NativeTextureJob j;
    {
        std::unique_lock w(ntex_mu);
        NativeTexture* e = engine_texture_entry(obj, handle, false, id);
        if (!e) return;
        j.tex = id, j.gen = e->gen, j.ts = e->desc, j.first_level = first_level, j.levels = levels;
    }
    const auto fi = fmt::data_format(j.ts.dfmt);
    if (!fi.block || !fi.bpp) { ++ntex_rejected; return; }
    uint64_t bytes = 0;
    for (uint32_t k = 0; k < levels; ++k)
        bytes += engine_texture_build_mip_bytes(fi.bpp / 8, ntex[id].load()->full_w, ntex[id].load()->full_h, first_level + k);
    j.linear.assign(blocks, blocks + bytes);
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
        const auto fi = fmt::data_format(e->desc.dfmt);
        if (fi.block || !fi.bpp) { ++ntex_rejected; return; }
        const uint64_t pitch = uint64_t(e->full_w) * (fi.bpp / 8);
        e->written.resize(pitch * e->full_h);
        for (uint32_t y = 0; y < rows && y < e->full_h; ++y)
            std::memcpy(e->written.data() + y * pitch, src + uint64_t(y) * stride, std::min<uint64_t>(row_bytes, pitch));
        j.tex = id, j.gen = e->gen, j.ts = e->desc, j.first_level = 0, j.levels = 1, j.linear = e->written;
    }
    {
        std::lock_guard lk(ntex_qm);
        ntex_q.push_back(std::move(j));
    }
    ntex_cv.notify_one();
}

// The texture's view for draws, from its image and resident mips (ntex_mu held exclusively).
void Renderer::native_texture_publish(NativeTexture& e) {
    const uint8_t kind = e.desc.nfmt == 4 ? 1u : e.desc.nfmt == 5 ? 2u : 0u;
    uint64_t packed = uint64_t((int(e.dim) & 3) | kind << 2) << 32 | uint64_t(kind == 0) << 40 | 1ull << 41;
    if (e.img && e.top != 0xff) {
        Image* img = e.img.get();
        const VkComponentMapping comp{swz(e.desc.dst_sel & 7), swz(e.desc.dst_sel >> 3 & 7), swz(e.desc.dst_sel >> 6 & 7),
                                      swz(e.desc.dst_sel >> 9 & 7)};
        const uint32_t first = std::min<uint32_t>(e.top, img->levels - 1);
        const ViewHandle vh = view(img, view_type(e.dim), comp, first, false);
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
    uint16_t full_w0, full_h0, full_d0;
    uint8_t full_mips;
    bool streamed;
    {
        std::shared_lock r(ntex_mu);
        if (!e || e->gen != j.gen) return;  // (the id went to another texture)
        full_w0 = e->full_w, full_h0 = e->full_h, full_d0 = e->full_d, full_mips = e->full_mips, streamed = e->streamed;
    }
    const bool built = j.levels != 0;  // (a build's mips, linear already; else what the engine's memory holds, tiled)
    fmt::TSharp ts = j.ts;
    const auto fi = fmt::data_format(ts.dfmt);
    const VkFormat f = fmt::vk_format(ts.dfmt, ts.nfmt);
    tiling::Surface sf;
    if (built) {
        ts.width = std::max(1u, uint32_t(full_w0) >> j.first_level), ts.height = std::max(1u, uint32_t(full_h0) >> j.first_level);
        ts.depth = 1, ts.type = 9, sf.levels = j.levels, sf.depth = sf.layers = 1, streamed = false;
    } else if (!native_texture_surface(ts, fi, sf) || j.tiled.size() != sf.total_size) { ++ntex_rejected; return; }
    const bool is3d = ts.type == 10, cube = ts.type == 11;
    const bool full = !streamed || (ts.width == full_w0 && ts.height == full_h0);
    const uint32_t dst0 = built ? j.first_level : full ? 0 : 1;
    const uint32_t full_w = streamed || built ? full_w0 : ts.width;
    const uint32_t full_h = streamed || built ? full_h0 : ts.height;
    const uint32_t full_d = is3d ? (streamed ? std::max<uint32_t>(1, full_d0) : ts.depth) : 1;
    const uint32_t levels = streamed || built ? std::max<uint32_t>(1, full_mips) : sf.levels;
    if (!full_w || !full_h || !levels || levels > tiling::kMaxMips || dst0 >= levels) { ++ntex_rejected; return; }
    const uint32_t n = std::min(sf.levels, levels - dst0);  // (the builder composes five mips; a texture may have fewer)

    // Every level the descriptor describes, linear, at the descriptor's own dimensions.
    const uint32_t bytes = fi.bpp / 8, block = fi.block ? 4 : 1;
    auto elems = [block](uint32_t v) { return (v + block - 1) / block; };
    std::vector<uint64_t> soff(sf.levels), ssize(sf.levels);
    uint64_t stotal = 0;
    for (uint32_t lv = 0; lv < sf.levels; ++lv) {
        const uint32_t slices = is3d ? std::max(1u, sf.depth >> lv) : sf.layers;
        ssize[lv] = uint64_t(elems(std::max(1u, ts.width >> lv))) * elems(std::max(1u, ts.height >> lv)) * bytes * slices;
        soff[lv] = stotal;
        stotal += (ssize[lv] + 15) & ~15ull;
    }
    static thread_local std::vector<uint8_t> linear;
    linear.resize(stotal);
    if (built) {
        uint64_t from = 0;
        for (uint32_t lv = 0; lv < sf.levels && from + ssize[lv] <= j.linear.size(); from += ssize[lv], ++lv)
            std::memcpy(linear.data() + soff[lv], j.linear.data() + from, ssize[lv]);
    } else {
    const uint32_t missing = first_missing_mip(ts, fi, sf, is3d, j.tiled.data());
    for (uint32_t lv = 0; lv < std::min(missing, sf.levels); ++lv)
        tiling::detile(sf, lv, j.tiled.data(), linear.data() + soff[lv]);
    if (missing < sf.levels) fill_missing_mips(missing, linear.data(), soff, ssize, ts, fi, sf, is3d);
    }

    // Destination levels dst0..dst0+n-1 of the full image. A compressed low descriptor is
    // rounded up to whole blocks, so a source level can be wider than its destination.
    std::vector<uint64_t> doff(n);
    uint64_t dtotal = 0;
    for (uint32_t k = 0; k < n; ++k) {
        const uint32_t dl = dst0 + k;
        const uint32_t sw = elems(std::max(1u, ts.width >> k)), sh = elems(std::max(1u, ts.height >> k));
        const uint32_t dw = elems(std::max(1u, full_w >> dl)), dh = elems(std::max(1u, full_h >> dl));
        const uint32_t ss = is3d ? std::max(1u, sf.depth >> k) : sf.layers;
        const uint32_t ds = is3d ? std::max(1u, full_d >> dl) : sf.layers;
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
        const Image* cur = e->img.get();
        if (cur && cur->format == f && cur->w == full_w && cur->h == full_h && cur->d == full_d && cur->layers == sf.layers &&
            cur->levels == levels && cur->cube == cube && cur->is3d == is3d)
            target = e->img.get();
    }
    std::unique_ptr<Image> fresh;
    if (!target) {
        fresh = make_image(f, full_w, full_h, full_d, sf.layers, levels, cube, is3d, false, false);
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
        const uint32_t sw = elems(std::max(1u, ts.width >> k)), sh = elems(std::max(1u, ts.height >> k));
        const uint32_t dw = elems(std::max(1u, full_w >> dl)), dh = elems(std::max(1u, full_h >> dl));
        const uint32_t slices = is3d ? std::max(1u, full_d >> dl) : sf.layers;
        const uint8_t* src = linear.data() + soff[k];
        uint8_t* dst = sb.map + doff[k];
        if (sw == dw && sh == dh) std::memcpy(dst, src, uint64_t(dw) * dh * bytes * slices);
        else for (uint32_t z = 0; z < slices; ++z)
            for (uint32_t y = 0; y < dh; ++y)
                std::memcpy(dst + (uint64_t(z) * dh + y) * dw * bytes, src + (uint64_t(z) * sh + y) * sw * bytes,
                            uint64_t(dw) * bytes);
        VkBufferImageCopy& r = regions[k];
        r.bufferOffset = base_off + doff[k];
        r.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, dl, 0, is3d ? 1u : sf.layers};
        r.imageExtent = {std::max(1u, full_w >> dl), std::max(1u, full_h >> dl), is3d ? std::max(1u, full_d >> dl) : 1u};
    }
    before_upload(target);
    vkCmdCopyBufferToImage(rc().cmd, sb.buf, target->image, VK_IMAGE_LAYOUT_GENERAL, n, regions.data());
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
        e->top = uint8_t(dst0);
        native_texture_publish(*e);
    }
    if (old) ++ntex_retired;
    ++ntex_uploads;
    ntex_bytes += dtotal;
}

