// Draws that sample what their own pass renders: in place where Vulkan allows it, else from a copy.
#include "renderer.h"

// GCN reads a render target that the same pass renders into from memory, as it was before the
// pass (the color / depth caches are not coherent with texture reads; the engine relies on
// it: decals and lighting sample the G-buffer and depth they draw into). In Vulkan that is a
// feedback loop with undefined results - garbage that changes every frame on real GPUs
// (Intel's compressed depth and color most of all). Such attachments are copied before the
// pass and the draws sample the copy.
// A draw that samples an attachment passes here before it is recorded (read_attachments). One
// it does not write is read in place (Vulkan allows reading an attachment that no command of
// the render pass instance writes; the pass is split when a later draw writes it, or when an
// earlier one did). One it writes too is copied first, and the draw reads the copy.

namespace d1::ng {

// Whether a pixel shader's reads of texture slot `slot` (which samples the colour attachment img) are reads of
// its own pixel: the shader proves it (gcn::Result::own_pixel_mask) and its constants are 1/width and 1/height
// (or 1.0) of the image as the draw binds them, and the slot's view is the image as it is (2D, level 0, float,
// no swizzle), so that the attachment read in place gives exactly what the sample would.
bool Renderer::own_pixel_slot(const Bound& dr, uint32_t slot, Image* img) {
    gcn::TexDim dims[16];
    uint8_t kinds[16] = {};
    for (auto& d : dims) d = gcn::TexDim::Tex2D;
    Shader* sh = nullptr;
    if (dr.ps) {
        std::lock_guard pl(pipe_m);  // (shader() is called with pipe_m held; it lets it go while translating)
        sh = shader(dr, false, dims, kinds);
    }
    if (!sh || !sh->ok) return ++local_read_no[0], false;
    if (!(sh->res.own_pixel_mask >> slot & 1)) return ++local_read_no[1], false;
    const auto& op = sh->res.own_pixel[slot];
    if (op.want) {
        const Bound::Cb& c = dr.cb[1][op.cb & 15];
        if (c.addr < 0x10000 || uint64_t(std::max(op.dword[0], op.dword[1])) * 4 + 4 > c.size) return ++local_read_no[2], false;
        float k[2];
        for (int i = 0; i < 2; ++i) std::memcpy(&k[i], reinterpret_cast<const void*>(c.addr + uint64_t(op.dword[i]) * 4), 4);
        const double size[2] = {double(img->w), double(img->h)};
        for (int i = 0; i < 2; ++i) {
            // 1/size: the sample lands within 1/512 of a texel of its centre at the far edge (the weights the
            // console's filtering resolves), so it reads exactly the texel
            const bool ok = op.want == 2 ? k[i] == 1.0f : std::fabs(double(k[i]) * size[i] - 1.0) * size[i] < 1.0 / 512;
            if (!ok) return ++local_read_no[2], false;
        }
    }
    const uint32_t v = dr.tex_rtv[1][slot], sel = nb::view_select(v);  // (img is a render target: the fill's view)
    if (dr.tex_ref[1][slot] == nb::kNoFill || nb::view_type(v) != 9 || nb::view_base_level(v) != 0 || nb::view_nfmt(v) == 4 ||
        nb::view_nfmt(v) == 5 || img->is3d || img->layers > 1)
        return ++local_read_no[3], false;
    const VkComponentMapping m4 = fmt::swizzle(sel);
    VkComponentSwizzle comp[4] = {m4.r, m4.g, m4.b, m4.a};
    if (img->swap == 1)
        for (auto& c : comp) c = c == VK_COMPONENT_SWIZZLE_R ? VK_COMPONENT_SWIZZLE_B : c == VK_COMPONENT_SWIZZLE_B ? VK_COMPONENT_SWIZZLE_R : c;
    const VkComponentSwizzle id[4] = {VK_COMPONENT_SWIZZLE_R, VK_COMPONENT_SWIZZLE_G, VK_COMPONENT_SWIZZLE_B, VK_COMPONENT_SWIZZLE_A};
    for (int i = 0; i < 4; ++i)
        if (comp[i] != id[i] && comp[i] != VK_COMPONENT_SWIZZLE_IDENTITY) return ++local_read_no[4], false;
    return true;
}

// A draw's samples of the colour attachment img, which it writes: all reads of its own pixel?
bool Renderer::local_read(const ListRecording& L, const Bound& d, const AttachmentRead* reads, uint32_t n, Image* img) {
    if (img->depth) return false;
    if (std::find(L.colors, L.colors + gcn::kMaxLocalReadAttachments, img) == L.colors + gcn::kMaxLocalReadAttachments)
        return ++local_read_no[5], false;
    for (uint32_t k = 0; k < n; ++k) {
        if (reads[k].img != img) continue;
        if (reads[k].stage == 0) return ++local_read_no[6], false;  // (a vertex shader's read)
        if (!own_pixel_slot(d, reads[k].slot, img)) return false;
    }
    return true;
}

// The open render pass instance's set 2: its colour attachments 0-3 as input attachments.
VkDescriptorSet Renderer::input_attachment_set(const ListRecording& L) {
    if (rc().ia_set) return rc().ia_set;
    Sub& sb = subs[rc().cur];
    VkDescriptorSet set = VK_NULL_HANDLE;
    while (!set) {
        if (sb.pool == sb.pools.size()) {
            VkDescriptorPoolSize ps{VK_DESCRIPTOR_TYPE_INPUT_ATTACHMENT, 64 * gcn::kMaxLocalReadAttachments};
            VkDescriptorPoolCreateInfo pci{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
            pci.maxSets = 64, pci.poolSizeCount = 1, pci.pPoolSizes = &ps;
            VkDescriptorPool pool = VK_NULL_HANDLE;
            if (vkCreateDescriptorPool(ctx.device, &pci, nullptr, &pool) != VK_SUCCESS) return VK_NULL_HANDLE;
            sb.pools.push_back(pool);
        }
        VkDescriptorSetAllocateInfo ai{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
        ai.descriptorPool = sb.pools[sb.pool], ai.descriptorSetCount = 1, ai.pSetLayouts = &ia_layout;
        if (vkAllocateDescriptorSets(ctx.device, &ai, &set) != VK_SUCCESS) set = VK_NULL_HANDLE, ++sb.pool;
    }
    VkDescriptorImageInfo ii[gcn::kMaxLocalReadAttachments]{};
    VkWriteDescriptorSet w[gcn::kMaxLocalReadAttachments]{};
    uint32_t nw = 0;
    for (uint32_t j = 0; j < gcn::kMaxLocalReadAttachments; ++j) {
        if (!L.colors[j]) continue;
        ii[nw] = {VK_NULL_HANDLE, images.attachment_view(*L.colors[j], L.slice(j)), rc().sync.layout(L.colors[j])};
        w[nw] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, set, j, 0, 1, VK_DESCRIPTOR_TYPE_INPUT_ATTACHMENT, &ii[nw], nullptr, nullptr};
        ++nw;
    }
    vkUpdateDescriptorSets(ctx.device, nw, w, 0, nullptr);
    return rc().ia_set = set;
}

// How a draw reads the attachments of its own pass that it samples. The open pass goes on where it can; where it
// can't it ends here, and the draw begins it again.
void Renderer::read_attachments(ListRecording& L, const Bound& d, AttachmentRead* reads, uint32_t n) {
    Recorder& R = L.R;
    const uint32_t w = run_writes(d);
    auto writes = [&](Image* img) -> uint8_t {  // the aspects the draw writes (1 colour / depth, 2 stencil)
        if (img == L.depth) return uint8_t(w >> 8 & 3);
        for (int i = 0; i < 8; ++i)
            if (L.colors[i] == img && (w >> i & 1)) return 3;
        return 0;
    };
    auto listed = [](const std::vector<Image*>& v, Image* img) { return std::find(v.begin(), v.end(), img) != v.end(); };
    auto written = [&](Image* img) -> uint8_t {  // the aspects the open instance wrote
        for (auto& x : R.pass_written)
            if (x.first == img) return x.second;
        return 0;
    };
    if (R.in_pass && R.pass_key != L.key()) end_pass();
    // the open instance may write nothing its draws read in place
    bool split = false, copies = false;
    for (auto& [img, a] : R.pass_live) split |= (writes(img) & a) != 0;
    struct InPlace { Image* img; uint8_t aspects; };
    InPlace in_place[9];
    uint32_t n_in_place = 0;
    for (uint32_t k = 0; k < n; ++k) {
        Image* const img = reads[k].img;
        uint32_t f = 0;
        while (f < k && reads[f].img != img) ++f;
        if (f < k) continue;  // (an attachment already decided)
        uint8_t aspects = 0;
        for (uint32_t i = k; i < n; ++i)
            if (reads[i].img == img) aspects |= reads[i].aspect;
        if (const uint8_t wr = writes(img); !wr) {
            // Not written by the draw: read in place, in an instance that writes nothing to it, its store
            // VK_ATTACHMENT_STORE_OP_NONE so that no store can race with the samples (the spec's "sampling from a
            // read-only attachment").
            in_place[n_in_place++] = {img, 3};
            split |= !listed(R.pass_ro, img) || written(img);
        } else if (img == L.depth && img->stencil && aspects == 1 && wr == 2) {
            // Its depth sampled while the draw writes only its stencil: Vulkan keeps the two aspects' attachments
            // apart, so the depth is read in place in an instance that writes none, the stencil written as usual.
            in_place[n_in_place++] = {img, 1};
            split |= !(listed(R.pass_ro_depth, img) || listed(R.pass_ro, img)) || (written(img) & 1);
        } else if (local_read(L, d, reads, n, img)) {
            // Every sample of it is of the pixel being drawn: read as an input attachment (a Vulkan 1.4 local
            // read), no copy and no break in the pass.
            // Targets read so are rendered in the layout for it from now on (Image::rendered).
            img->local_read.store(true, std::memory_order_relaxed);
            split |= R.in_pass && R.sync.layout(img) != img->rendered();
            const uint32_t j = uint32_t(std::find(L.colors, L.colors + 8, img) - L.colors);
            for (uint32_t i = k; i < n; ++i)
                if (reads[i].img == img) reads[i].local = true, reads[i].view = {0, 0, uint8_t(j), 3, false};
            ++local_reads;
        } else {
            copies = true;  // (the draw writes what it samples, GCN's read of memory as it was)
        }
    }
    if (R.in_pass && split) end_pass();
    for (uint32_t k = 0; k < n_in_place; ++k) {
        const auto [img, a] = in_place[k];
        auto it = std::find_if(R.pass_live.begin(), R.pass_live.end(), [&](auto& x) { return x.first == img; });
        if (it != R.pass_live.end()) it->second |= a;
        else R.pass_live.push_back({img, a});
        if (auto& next = a == 3 ? R.ro_next : R.ro_depth_next; !R.in_pass) next.push_back(img);
        ++(a == 3 ? sampled_in_place : sampled_depth_in_place);
    }
    if (copies) snapshot_attachments(L, d, reads, n);
}

// The attachments a draw both samples and writes: it reads a copy of each, as it was when the pass began (one copy
// for every draw of the pass that samples it). A copy that still equals its attachment at this point of the command
// buffer is used again.
void Renderer::snapshot_attachments(ListRecording& L, const Bound& d, AttachmentRead* reads, uint32_t n) {
    ListScope sc(*this, L);
    Recorder& R = L.R;
    auto copied = [&](Image* img) -> Image* {
        for (auto& p : R.snaps)
            if (p.first == img) return p.second;
        return nullptr;
    };
    auto left = [&](const AttachmentRead& x) {  // (not one read in place)
        return !x.local && std::none_of(R.pass_live.begin(), R.pass_live.end(), [&](auto& p) { return p.first == x.img && (p.second & x.aspect); });
    };
    std::vector<std::pair<Image*, uint8_t>> need;  // (attachment, aspects)
    for (uint32_t k = 0; k < n; ++k)
        if (left(reads[k]) && !copied(reads[k].img)) {
            auto it = std::find_if(need.begin(), need.end(), [&](auto& x) { return x.first == reads[k].img; });
            if (it == need.end()) need.push_back({reads[k].img, reads[k].aspect});
            else it->second |= reads[k].aspect;
        }
    std::vector<Image*> copy;
    for (auto& [img, aspects] : need) {
        auto f = std::find_if(R.fresh.begin(), R.fresh.end(), [&](auto& p) { return p.img == img; });
        auto si = snap_img.find(img);
        if (f != R.fresh.end() && si != snap_img.end() && si->second.get() == f->sn && (f->valid & aspects) == aspects)
            R.snaps.push_back({img, f->sn}), ++snap_reused;
        else copy.push_back(img);
    }
    if (!copy.empty()) {
        // (copies are made outside a pass, which begins again: what else its draws read a copy of is copied again if
        // the pass wrote it since)
        std::vector<std::pair<Image*, Image*>> kept;
        for (auto& p : R.snaps)
            if (std::any_of(R.fresh.begin(), R.fresh.end(), [&](auto& f) { return f.img == p.first && f.sn == p.second && f.valid == 3; })) kept.push_back(p);
            else if (std::find(copy.begin(), copy.end(), p.first) == copy.end()) copy.push_back(p.first);
        const auto live = R.pass_live;  // (this draw's, for the pass it begins)
        std::vector<Image*> ro = R.pass_ro, ro_depth = R.pass_ro_depth;
        const bool was_open = R.in_pass;
        end_pass();
        R.pass_live = live;
        if (was_open) R.ro_next = std::move(ro), R.ro_depth_next = std::move(ro_depth);
        R.snaps = std::move(kept);
        flush_uploads();
        for (Image* img : copy) {
            auto& sn = snap_img[img];
            if (!sn || sn->w != img->w || sn->h != img->h || sn->format != img->format) {
                if (sn) bury(std::move(sn));
                {
                    const UpSlot up = to_upload_slot();  // (shared by every list's snapshots of this target)
                    sn = make_image(img->format, img->w, img->h, 1, 1, 1, false, false, img->depth, img->stencil, true);
                }
                if (!sn) { ++snap_failed; continue; }
                sn->base = img->base, sn->swap = img->swap;
            }
            VkImageCopy regions[2]{};  // (a region selects one aspect)
            uint32_t nr = 0;
            for (VkImageAspectFlagBits aspect : {VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_ASPECT_DEPTH_BIT, VK_IMAGE_ASPECT_STENCIL_BIT}) {
                if (aspect == VK_IMAGE_ASPECT_COLOR_BIT ? img->depth : !img->depth || (aspect == VK_IMAGE_ASPECT_STENCIL_BIT && !img->stencil)) continue;
                VkImageCopy& c = regions[nr++];
                c.extent = {img->w, img->h, 1};
                c.srcSubresource = c.dstSubresource = {VkImageAspectFlags(aspect), 0, 0, 1};
            }
            to_copy(img, sn.get());
            vkCmdCopyImage(R.cmd, img->image, R.sync.layout(img), sn->image, R.sync.layout(sn.get()), nr, regions);
            R.snaps.push_back({img, sn.get()});
            wrote_target(img);
            R.fresh.push_back({img, sn.get(), 3});
            ++snap_copies;
        }
        barrier();
    }
    for (uint32_t k = 0; k < n; ++k)
        if (Image* const sn = left(reads[k]) ? copied(reads[k].img) : nullptr)
            reads[k].view = record_view(sn, reads[k].aspect == 2, d.tex_rtv[reads[k].stage][reads[k].slot]);
}

}  // namespace d1::ng
