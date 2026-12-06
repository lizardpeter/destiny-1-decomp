#pragma once
// The native renderer's side of the engine's device layer (engine/gfx/device_context: the enhanced
// cmdlist_begin, cmdlist_begin_inherit, cmdlist_end, cmdlist_end_worker and device_submit_queued in
// enhanced/). The engine's own record ring orders the lists; these attach the renderer's list of the
// context's work to the engine's command-list record.
#include <cstdint>

namespace d1 {
struct NativeSubmission;
// A list starts on the device's context (before the record registers it with the ordering system).
void device_list_begin(uint64_t device);
// A worker list inheriting a render view's saved state: the view's constant buffers, and the pass of
// every other list inheriting that view this frame.
void device_list_inherit(uint64_t device, uint64_t saved);
// The list closes: recorded, and attached to its command-list record for the submit (before the record
// is marked ready).
void device_list_close(uint64_t device, uint64_t record);
// The context's targets were bound (set_render_targets, bind_single_rt, restore_viewport_and_targets):
// the draws after it are a new pass.
void device_list_new_pass(uint64_t device);
// The record's list, taken for submission (its work, labels and end-of-pipe events).
NativeSubmission* native_device_capture_record(uint64_t record);
}  // namespace d1
