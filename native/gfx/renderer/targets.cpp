// Render targets: made at the engine's fills, their views, copies between them and read-backs.
#include "renderer.h"

namespace d1::ng {

// A colour binding: a record's target by its fill (the reference 0081b130 handed the device, with the slice the
// record renders; a display buffer is record 1's fill, display_record). kNoFill: no target in the slot.
Image* Renderer::color_target(uint32_t ref) {
    if (ref == nb::kNoFill) return nullptr;
    Image* img = image_of_ref(ref);
    const uint32_t code = nb::binding_slice(ref), slice = code ? code - 1 : 0;
    if (!img || slice >= img->d) {
        static int told = 0;
        if (++binds_unrecorded, told++ < 16) log("native renderer: BLOCKER: colour binding (record fill %x, slice %u) has no record image", ref, slice);
        return nullptr;
    }
    ++binds_by_record;
    return img;
}

// The engine put display buffer `index` in record 1 (00818e20, from present_prepare): a fill of record 1
// whose image is the window's own when the frame can go straight there, else that buffer's (made here at its first use: 8_8_8_8 unorm, alt channel order, as the
// engine's display format 0xF2E00A). Its fill reference; kNoFill: no image.
uint32_t Renderer::display_record(uint32_t index, uint32_t w, uint32_t h) {
    Image* img = window_target(index, w, h);
    if (!img) img = reinterpret_cast<Image*>(nb::display_image(index));
    if (const uint64_t base = nb::display_base(index); !img && base) {  // (on the upload list: the present thread records nothing)
        Recorder* const prev = upload_list();
        if (up_rec.cur != UINT32_MAX) img = make_color_target(0, base, fmt::vk_format(10, 0), w, h, 1), flush_uploads();
        tr = prev, nb::set_display_image(index, reinterpret_cast<uintptr_t>(img));
    }
    if (!img) return nb::kNoFill;
    const uint32_t fill = nb::begin_fill(1);
    nb::set_image(1, fill, reinterpret_cast<uintptr_t>(img));
    nb::set_view(1, fill, nb::view_of(0xF2E, 0)), publish_view(1, fill);
    return fill << 8 | 1;
}

// A colour target's image, made at the engine's record fill (or a display buffer's first binding):
// one image per surface (address, format, size), layered when the record renders slices.
Image* Renderer::make_color_target(uint32_t slice_max, uint64_t base, VkFormat f, uint32_t w, uint32_t h, uint32_t swap) {
    // A binding of slice 0 alone (SLICE_MAX 0) of a surface that is layered is that slice of the
    // layered image: the memory is the same, and the engine's record makes it layered up front.
    const bool layered = slice_max > 0 || targets.count(mix(mix(mix(mix(base, f), w), h), true)) != 0;
    const uint64_t key = mix(mix(mix(mix(base, f), w), h), layered);
    auto it = targets.find(key);
    Image* img = it != targets.end() ? it->second.get() : nullptr;
    if (!img || (layered && img->d <= slice_max)) {
        const uint32_t depth = layered ? std::max(slice_max + 1, std::min(w, 64u)) : 1;
        const UpSlot up = to_upload_slot();
        auto n = make_image(f, w, h, depth, 1, 1, false, layered, false, false);
        if (!n) return nullptr;
        {  // new images hold undefined data (garbage on most GPUs): start from zero
            VkClearColorValue zero{};
            VkImageSubresourceRange r{VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
            before_upload(n.get());
            vkCmdClearColorImage(rc().cmd, n->image, VK_IMAGE_LAYOUT_GENERAL, &zero, 1, &r);
        }
        n->base = base, n->swap = swap;
        img = n.get();
        if (auto old = targets.find(key); old != targets.end()) retired.push_back(std::move(old->second));
        targets[key] = std::move(n);
        ++st.targets;
    }
    return img;
}

VkImageView Renderer::attachment_view(Image* img, uint32_t slice) {
    if (!img->is3d) {
        if (!img->attachment && img->att_aspect) {
            VkImageViewCreateInfo vci{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
            vci.image = img->image;
            vci.viewType = VK_IMAGE_VIEW_TYPE_2D;
            vci.format = img->format;
            vci.subresourceRange = {img->att_aspect, 0, 1, 0, 1};
            const uint64_t tv = now_ns();
            vkCreateImageView(ctx.device, &vci, nullptr, &img->attachment);
            st.t_view += now_ns() - tv;
        }
        return img->attachment;
    }
    const uint64_t key = slice;
    auto it = img->slice_attachments.find(key);
    if (it != img->slice_attachments.end()) return it->second;
    VkImageViewCreateInfo vci{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
    vci.image = img->image;
    vci.viewType = VK_IMAGE_VIEW_TYPE_2D;
    vci.format = img->format;
    vci.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, slice, 1};
    VkImageView v = VK_NULL_HANDLE;
    vkCreateImageView(ctx.device, &vci, nullptr, &v);
    img->slice_attachments[key] = v;
    return v;
}

// Gnm DepthRenderTarget: Z_INFO, STENCIL_INFO, Z_READ_BASE, STENCIL_READ_BASE, Z_WRITE_BASE,
// STENCIL_WRITE_BASE, DEPTH_SIZE, DEPTH_SLICE, DEPTH_VIEW, HTILE_DATA_BASE, HTILE_SURFACE,
// DEPTH_INFO, packed size
Image* Renderer::depth_target(uint32_t ref) {
    if (ref == nb::kNoFill) return nullptr;  // (no depth target)
    Image* const rimg = image_of_ref(ref);  // (the device's depth reference: a set's, or a saved state's, P0062)
    if (!rimg) {
        ++binds_unrecorded;
        static int told = 0;
        if (told++ < 16) log("native renderer: BLOCKER: a depth binding (record fill %x) has no record image", ref);
        return nullptr;
    }
    ++binds_by_record;
    return rimg;
}

Image* Renderer::make_depth_target(uint64_t base, VkFormat f, uint32_t w, uint32_t h, bool sfmt) {
    const uint64_t key = mix(mix(mix(base, f), w), h);
    auto it = targets.find(key);
    Image* img;
    if (it != targets.end()) img = it->second.get();
    else {
        const UpSlot up = to_upload_slot();
        auto n = make_image(f, w, h, 1, 1, 1, false, false, true, sfmt);
        if (!n) return nullptr;
        {
            VkClearDepthStencilValue z{0.0f, 0};
            VkImageSubresourceRange r{VkImageAspectFlags(VK_IMAGE_ASPECT_DEPTH_BIT | (sfmt ? VK_IMAGE_ASPECT_STENCIL_BIT : 0)), 0, 1, 0, 1};
            before_upload(n.get());
            vkCmdClearDepthStencilImage(rc().cmd, n->image, VK_IMAGE_LAYOUT_GENERAL, &z, 1, &r);
        }
        n->base = base;
        img = n.get();
        targets[key] = std::move(n);
        ++st.targets;
    }
    return img;
}

// The engine filled a record's target (00819f20): its image, made now in the shared upload slot ahead of every list
// that renders to it or samples it, and named by a new fill (references taken before keep the fill they name).
// The format is the engine's code (a surface format, bits 0-7; a number type, 8-11; channel selects, 12-23).
// Depth targets always carry a stencil (00819f80 makes both planes).
uint32_t Renderer::target_filled(const NativeTargetFill& t) {
    ++rec_fills;
    Image* img = nullptr;
    if (const VkFormat f = fmt::vk_format(t.format & 0xFF, t.format >> 8 & 0xF); t.width && t.height && t.memory && (t.depth || f)) {
        Recorder* const prev = upload_list();
        const uint64_t before = st.targets;
        // (the channel order: X in the select's first bits; a single channel kept in W, 0x800, is A8)
        const uint32_t sel = t.format >> 12 & 0xFFF, swap = sel == 0xF2E ? 1u : sel == 0x977 ? 2u : sel == 0x9F5 || sel == 0x800 ? 3u : 0u;
        if (up_rec.cur != UINT32_MAX)
            img = t.depth ? make_depth_target(t.memory, VK_FORMAT_D32_SFLOAT_S8_UINT, t.width, t.height, true)
                          : make_color_target(t.slices >= 2 ? t.slices - 1u : 0u, t.memory, f, t.width, t.height, swap);
        rec_made += st.targets != before;
        tr = prev;
    }
    if (!img) {
        if (static int told = 0; told++ < 8) log("native renderer: BLOCKER: render target %u (%ux%u, format %x) has no native image", t.id, t.width, t.height, t.format);
        return nb::kNoFill;
    }
    nb::set_image(t.id, nb::begin_fill(t.id), reinterpret_cast<uintptr_t>(img));
    return nb::fill_ref(t.id);
}

// What a record's users sample (0081a330): its target, its depth target's stencil plane, or, for a record with no
// target, its own memory, which the CPU writes (the movie player's planes: target_written). Completes the fill.
uint32_t Renderer::target_view(const NativeTargetFill& t, NativeTargetSource source) {
    if (source == NativeTargetSource::Memory && (++rec_memory, target_filled(t) == nb::kNoFill)) return nb::kNoFill;
    const uint32_t fill = nb::current_fill(t.id);
    const uintptr_t img = nb::image(t.id, fill);
    if (!img) return nb::kNoFill;
    if (source == NativeTargetSource::Stencil) nb::set_image(t.id, fill, img | 2);
    nb::set_view(t.id, fill, t.depth && source == NativeTargetSource::Target ? nb::view_of(0x924, 7) : nb::view_of(t.format >> 12, t.format >> 8));
    publish_view(t.id, fill);
    return nb::fill_ref(t.id);
}

// The engine's CPU wrote a record's memory (dynamic_texture_unlock): its rows, pitch bytes apart, go into the image
// of the record's fill now, in the upload slot that goes before every list submitted from here on.
void Renderer::target_written(uint32_t id, const uint8_t* rows, uint32_t pitch) {
    std::lock_guard lk(m);
    Image* const img = image_of_ref(nb::fill_ref(id));
    const uint32_t row = img && !img->depth && !img->is3d ? img->w * fmt::texel_bytes(img->format) : 0;
    if (!row || pitch < row) {
        if (texture_upload_failures++ < 8) log("native renderer: BLOCKER: a CPU-written texture (record %u, rows of %u bytes) has no image to write", id, pitch);
        return;
    }
    struct Restore { Recorder* p; ~Restore() { tr = p; } } restore{upload_list()};
    if (up_rec.cur == UINT32_MAX) return;
    const uint64_t bytes = uint64_t(row) * img->h;
    Buffer sb;
    uint64_t off = (ring_head - ring_oldest) + bytes > ring.size / 2 ? UINT64_MAX : ring_alloc(bytes, 256);
    const bool own = off == UINT64_MAX;
    if (!own) sb = ring, sb.map = ring.map + off;
    else sb = make_buffer(bytes, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, true), off = 0;
    if (!sb.map) return;
    for (uint32_t y = 0; y < img->h; ++y) std::memcpy(sb.map + uint64_t(y) * row, rows + uint64_t(y) * pitch, row);
    VkBufferImageCopy r{};
    r.bufferOffset = off;
    r.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    r.imageExtent = {img->w, img->h, 1};
    before_upload(img);
    vkCmdCopyBufferToImage(rc().cmd, sb.buf, img->image, VK_IMAGE_LAYOUT_GENERAL, 1, &r);
    if (own) subs[rc().cur].staging.push_back(sb);
    st.bytes_tex += bytes;
    flush_uploads();
    ++source_writes;
}

// The view a render target is sampled through: its stencil, its depth, or its colour in the order the engine
// names (one it binds with red and blue swapped is read back in that order).
// A fill's sampled view, made when the fill gets its view: a draw sampling
// the fill names it (nb::sampled).
void Renderer::publish_view(uint32_t id, uint32_t fill) {
    const uintptr_t im = nb::image(id, fill);
    if (!im) return;
    const ViewHandle vh = record_view(reinterpret_cast<Image*>(im & ~uintptr_t(3)), im & 2, nb::view(id, fill));
    if (vh.id) nb::set_sampled(id, fill, vh.id | uint32_t(vh.dim & 3) << 16 | uint32_t(vh.kind & 3) << 18 | uint32_t(vh.filterable) << 20);
}

ViewHandle Renderer::record_view(Image* img, bool stencil, uint32_t v) {
    const uint32_t sel = nb::view_select(v);
    if (stencil) return view(img, VK_IMAGE_VIEW_TYPE_2D, {}, 0, true, true);
    if (img->depth) return view(img, VK_IMAGE_VIEW_TYPE_2D, {}, 0, true);
    VkComponentMapping comp = fmt::swizzle(sel);
    if (img->swap == 1) {
        auto back = [](VkComponentSwizzle s) {
            return s == VK_COMPONENT_SWIZZLE_R ? VK_COMPONENT_SWIZZLE_B : s == VK_COMPONENT_SWIZZLE_B ? VK_COMPONENT_SWIZZLE_R : s;
        };
        comp = {back(comp.r), back(comp.g), back(comp.b), back(comp.a)};
    }
    return view(img, img->is3d ? VK_IMAGE_VIEW_TYPE_3D : VK_IMAGE_VIEW_TYPE_2D, comp, 0, false);
}

// The engine's copy of a region of one render target into another (compute_copy, 0x7E05C0): a
// blit between the two targets' own images (the engine's copy shader converts between formats and
// does no filtering), recorded in order with the context's draws.
void Renderer::copy_target(uint32_t src_ref, uint32_t dst_ref, const uint32_t* r) {
    Image* src = color_target(src_ref);
    Image* dst = color_target(dst_ref);
    if (!src || !dst || src == dst || src->depth != dst->depth) return;
    const uint32_t whole[6] = {0, 0, std::min(src->w, dst->w), std::min(src->h, dst->h), 0, 0};
    if (!r) r = whole;
    const VkImageAspectFlags aspect = src->depth ? VK_IMAGE_ASPECT_DEPTH_BIT | VK_IMAGE_ASPECT_STENCIL_BIT : VK_IMAGE_ASPECT_COLOR_BIT;
    uint32_t sx = r[0], sy = r[1], w = r[2], h = r[3], dx = r[4], dy = r[5];
    if (uint64_t(dx) + w > dst->w || uint64_t(dy) + h > dst->h) dx = dy = 0;  // (callers with six arguments leave dx, dy unset)
    w = std::min({w, src->w - std::min(sx, src->w), dst->w - std::min(dx, dst->w)});
    h = std::min({h, src->h - std::min(sy, src->h), dst->h - std::min(dy, dst->h)});
    if (!w || !h) return;
    if (rc().in_pass) end_pass();
    barrier();
    const VkFormatFeatureFlags fs = format_props(src->format).optimalTilingFeatures, fd = format_props(dst->format).optimalTilingFeatures;
    if (!src->depth && (fs & VK_FORMAT_FEATURE_BLIT_SRC_BIT) && (fd & VK_FORMAT_FEATURE_BLIT_DST_BIT) &&
        is_int_format(src->format) == is_int_format(dst->format)) {
        VkImageBlit b{};
        b.srcSubresource = b.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        b.srcOffsets[0] = {int32_t(sx), int32_t(sy), 0}, b.srcOffsets[1] = {int32_t(sx + w), int32_t(sy + h), 1};
        b.dstOffsets[0] = {int32_t(dx), int32_t(dy), 0}, b.dstOffsets[1] = {int32_t(dx + w), int32_t(dy + h), 1};
        vkCmdBlitImage(rc().cmd, src->image, VK_IMAGE_LAYOUT_GENERAL, dst->image, VK_IMAGE_LAYOUT_GENERAL, 1, &b, VK_FILTER_NEAREST);
    } else if (src->format == dst->format) {
        VkImageCopy c{};
        c.srcSubresource = c.dstSubresource = {aspect, 0, 0, 1};
        c.srcOffset = {int32_t(sx), int32_t(sy), 0}, c.dstOffset = {int32_t(dx), int32_t(dy), 0}, c.extent = {w, h, 1};
        vkCmdCopyImage(rc().cmd, src->image, VK_IMAGE_LAYOUT_GENERAL, dst->image, VK_IMAGE_LAYOUT_GENERAL, 1, &c);
    } else {
        static int told = 0;
        if (told++ < 8) log("native renderer: target copy from format %d to %d not supported by the device", int(src->format), int(dst->format));
        return;
    }
    barrier();
    wrote_target(dst, 3);
    ++target_copies;
}

// When the submission is done: the targets it copied for the CPU, into the memory the engine reads them from.
void Renderer::write_read_backs(Sub& sb) {
    for (const auto& b : sb.read_backs)
        if (!guest_write_current_mapping(b.memory, uint64_t(b.pitch) * b.rows, b.mapping, [](void* dest, void* opaque) {
                const auto& b = *static_cast<const Sub::ReadBack*>(opaque);
                for (uint32_t y = 0; y < b.rows; ++y) std::memcpy(static_cast<uint8_t*>(dest) + uint64_t(y) * b.pitch, b.from + uint64_t(y) * b.row, b.row);
            }, const_cast<Sub::ReadBack*>(&b)))
            ++expired_gpu_results;
    sb.read_backs.clear();
}

}  // namespace d1::ng
