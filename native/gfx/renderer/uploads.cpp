// The upload ring, texture uploads' barriers, and the full barrier.
#include "renderer.h"

namespace d1::ng {

// The ring is circular in absolute positions: an allocation may reuse space once every
// submission recorded before it reached that space has completed.
uint64_t Renderer::ring_alloc(uint64_t size, uint64_t align) {
    const uint64_t R = ring.size;
    if (size > R / 2 || rc().cur == UINT32_MAX) return UINT64_MAX;
    uint64_t off = ring_head % R;
    uint64_t p = (off + align - 1) & ~(align - 1);
    if (p + size > R) {  // wrap to the start
        ring_head += R - off;
        off = 0, p = 0;
    }
    const uint64_t end = ring_head - off + p + size;
    // (the oldest allocation still in use only moves forward: a slot begun later starts at the head)
    while (end > ring_oldest + R) {
        ring_oldest = oldest_ring();
        if (end <= ring_oldest + R) break;
        if (inflight.empty() && up_rec.cur != UINT32_MAX && tr != &up_rec) {
            Recorder* const p = tr;
            tr = &up_rec;
            submit();
            tr = p;
        }
        if (inflight.empty()) return UINT64_MAX;  // the recordings in progress need more than the ring
        retire_one();
    }
    ring_head = end;
    st.ring_peak = std::max(st.ring_peak, ring_head - ring_oldest);
    return p;
}

uint64_t Renderer::rec_ring(Rec& r, uint64_t size, uint64_t align) {
    uint64_t p = (r.chunk_pos + align - 1) & ~(align - 1);
    if (p + size > r.chunk_end) {
        // A secondary containing a handful of changed constants needs KiB,
        // not a dedicated MiB. Grow only after actually filling a chunk.
        const uint64_t chunk=r.chunk_reserved ? (256ull<<10) : (64ull<<10);
        const uint64_t want = std::max(chunk, size + align);
        // The ring's state (head, oldest, the submissions it waits on) belongs to the renderer's lock, as
        // for every other caller of ring_alloc (the loader's uploads, the engine-thread lists' set-up, the
        // submitting thread). A list's draws run without it, so it is taken here for the chunk.
        uint64_t c;
        {
            std::lock_guard lk(m);
            c = ring_alloc(want, 256);
        }
        if (c == UINT64_MAX) return UINT64_MAX;
        r.chunk_pos = c, r.chunk_end = c + want;
        r.chunk_reserved+=want;
        p = (r.chunk_pos + align - 1) & ~(align - 1);
    }
    r.chunk_pos = p + size;
    r.chunk_payload+=size;
    return p;
}

void Renderer::barrier() {
    rc().sync.barrier(rc().cmd);
    rc().pending_uploads.clear(); // the full dependency also covers transfer writes
}

// Native image upload dependencies are batched by image. A steady-state
// preparation pass with no uploads emits no extra GPU barrier. Keep the
// broader pass/submission barriers until the remaining shader and readback
// hazards have been reconstructed.
void Renderer::before_upload(Image* img) {
    auto& pending = rc().pending_uploads;
    if (std::find(pending.begin(), pending.end(), img) != pending.end())
        flush_uploads(); // same image written again: order the two transfers
    to_copy(nullptr, img);  // (an image a pass of this command buffer rendered: that first)
    pending.push_back(img);
}

void Renderer::flush_uploads() {
    auto& pending = rc().pending_uploads;
    if (pending.empty()) return;
    std::vector<VkImageMemoryBarrier2> barriers;
    barriers.reserve(pending.size());
    for (Image* img : pending) {
        VkImageMemoryBarrier2 b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2};
        b.srcStageMask = VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT;
        b.srcAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
        b.dstStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
        b.dstAccessMask = VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT;
        b.oldLayout = rc().sync.layout(img), b.newLayout = img->rest;
        rc().sync.uploaded(img);
        b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        b.image = img->image;
        const VkImageAspectFlags aspects = img->depth ?
            VkImageAspectFlags(VK_IMAGE_ASPECT_DEPTH_BIT | (img->stencil ? VK_IMAGE_ASPECT_STENCIL_BIT : 0)) :
            VK_IMAGE_ASPECT_COLOR_BIT;
        b.subresourceRange = {aspects, 0, VK_REMAINING_MIP_LEVELS, 0, VK_REMAINING_ARRAY_LAYERS};
        barriers.push_back(b);
    }
    VkDependencyInfo di{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
    di.imageMemoryBarrierCount = uint32_t(barriers.size());
    di.pImageMemoryBarriers = barriers.data();
    vkCmdPipelineBarrier2(rc().cmd, &di);
    pending.clear();
}

}  // namespace d1::ng
