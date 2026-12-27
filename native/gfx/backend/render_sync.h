// When the GPU must wait: the order of one command buffer's passes, copies and engine waits, as Vulkan barriers.
// (Images stay in the GENERAL layout: a barrier only orders and makes visible. Texture uploads order themselves.)
//
// - The engine says when what it rendered may be read: its wait for the GPU (gpu_flush_wait, 007e03a0) for
//   everything so far, its flushes of named targets (flush_render_targets, 007df6e0; resolve_depth, 007e08a0).
// - What Vulkan asks beyond that, and the engine does not say, follows from the passes: an image a pass rendered
//   is ordered before the next pass that attaches it and before a copy of it. Passes that share no image are not
//   ordered against each other: they may overlap on the GPU.
//
// Vulkan has no barrier inside a pass. What an engine call asks of the open pass's own attachments is done as the
// pass ends; anything else needs the pass ended first (Ask::now).
#pragma once
#include <cstdint>
#include <vector>

#include "images.h"

namespace d1::nb {

class RenderSync {
public:
    static constexpr int kAttachments = 9;  // eight colour targets and the depth target (null: none)
    // What a call of the engine's needs: nothing, a barrier the open pass's end records, or one now, outside a pass.
    enum class Ask : uint8_t { nothing, at_pass_end, now };

    // Everything before, before everything after; nothing is owed from here on. Every command buffer starts with one.
    void barrier(VkCommandBuffer cmd);

    // A pass begins with these attachments (read_only: bit i, its draws only sample it): order() them first.
    void begin_pass(const Image* const* attachments, uint32_t read_only);
    // It ended: records what the engine asked for meanwhile. True if there was anything.
    bool end_pass(VkCommandBuffer cmd);
    // These images are attached, or copied from or to, next: what ended passes wrote to them comes first. The
    // number that had to be ordered.
    uint32_t order(VkCommandBuffer cmd, const Image* const* images, uint32_t count);

    // Work recorded: draws into the open pass, or (outside) any other.
    void drew() { idle_ = false; }
    void worked_outside() { idle_ = false, outside_ = true; }

    // gpu_flush_wait. now: end the pass, then barrier().
    Ask wait_all();
    // One target the engine flushes, to be read next. now: end the pass, then make_readable() with every such one.
    Ask flush(const Image* target);
    void make_readable(VkCommandBuffer cmd, const Image* const* targets, uint32_t count);

private:
    using List = std::vector<const Image*>;
    bool attached(const Image* x) const;
    void record(VkCommandBuffer cmd, const Image* const* images, uint32_t count, bool to_shaders);

    const Image* attachments_[kAttachments] = {};  // of the open pass
    bool in_pass_ = false;
    bool idle_ = false;       // nothing recorded since the last barrier()
    bool outside_ = true;     // something other than draws into attachments since then
    bool all_due_ = false;    // wait_all() asked for at the open pass's end
    List rendered_;           // since the last barrier(), not yet readable by shaders
    List due_;                // flushed by the engine while attached: readable at the open pass's end
    List unordered_;          // attachments of ended passes, ordered before nothing yet
};

}  // namespace d1::nb
